// ctlrig.h - a whole Vanguard (controller + fake Discord + fake GitHub) for the controller tests
#pragma once
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include "ownerrig.h"
#include "../src/app/controller_impl.h"

namespace crig {
using namespace vg;

/// one network that answers Discord's addresses from the fake Discord and everything else (api.github.com,
/// raw.githubusercontent.com, github.com) from the fake GitHub
struct RouterNet : Net {
    fake::Discord* d;
    fake::GitHub* g;

    RouterNet(fake::Discord* dd, fake::GitHub* gg) : d(dd), g(gg) {}

    HttpResponse http(const HttpRequest& r) override {
        return r.url.find("discord.com") != std::string::npos ? d->http(r) : g->http(r);
    }

    std::unique_ptr<WebSocket> openSocket(const std::string& u, std::string& e) override {
        return d->openSocket(u, e);
    }

    std::unique_ptr<UdpSocket> openUdp(const std::string& host, int port, std::string& e) override {
        return d->openUdp(host, port, e);
    }

    std::unique_ptr<HttpStream> openStream(const std::string& u, const Headers& h, std::string& e) override {
        return d->openStream(u, h, e);
    }
};

/// a source server (id 1, "Old Server") with categories, channels, roles and members, and an empty target (id
/// 2, "New Server")
inline void buildSource(fake::Discord& d) {
    d.addGuild("1", "Old Server", "50");
    d.addRole("1", "11", "Admin", 3, "8");
    d.addRole("1", "12", "Mod", 2, "1024");
    d.addRole("1", "13", "Member", 1, "0");
    d.addChannel("1", "100", "INFO", 4, "", 0);
    d.addChannel("1", "101", "VOICE", 4, "", 1);
    d.addChannel("1", "110", "news", 5, "100", 0);
    d.addChannel("1", "111", "rules", 0, "100", 1);
    d.addChannel("1", "120", "General", 2, "101", 0);
    d.addChannel("1", "130", "lobby", 0, "", 2);
    d.addMember("1", "201", "alice", {"11", "13"}, false, "Ali");
    d.addMember("1", "202", "bob", {"12"});
    d.addMember("1", "203", "carol", {"13"});
    d.addMember("1", "204", "botty", {}, true);
    d.addMember("1", "205", "dave", {});
    // dave (205) never verified
    for (const char* u : {"201", "202", "203"})
        d.addLogin(u, std::string("acc") + u, std::string("ref") + u);
    d.mkUser("206", "erin");
}

inline void buildTarget(fake::Discord& d) {
    d.addGuild("2", "New Server", "50");
    d.addMember("2", "900", "RestoreBot", {}, true);
}

inline int freePort() {
    int s = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = 0;
    int port = 0;
    if (::bind(s, (sockaddr*)&a, sizeof a) == 0) {
        socklen_t l = sizeof a;
        ::getsockname(s, (sockaddr*)&a, &l);
        port = ntohs(a.sin_port);
    }
    ::close(s);
    return port < 1024 ? 18765 : port;
}

inline std::string httpGet(int port, const std::string& target) {
    int s = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)port);
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    if (::connect(s, (sockaddr*)&a, sizeof a) != 0) {
        ::close(s);
        return "CONNECT FAILED";
    }
    std::string req = "GET " + target + " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
    ::send(s, req.data(), req.size(), 0);
    std::string out;
    char buf[2048];
    ssize_t n;
    while ((n = ::recv(s, buf, sizeof buf, 0)) > 0)
        out.append(buf, (size_t)n);
    ::close(s);
    return out;
}

struct Rig {
    TempDir td;
    fake::Discord d;
    fake::GitHub g;
    RouterNet net;
    Config cfg;
    Platform plat;
    ControllerOptions opt;
    std::vector<std::string> openedUrls, openedPaths, restarts;
    bool restartOk = true;
    std::unique_ptr<Controller> c;

    explicit Rig(bool seedDiscord = true, bool boot_ = true) : net(&d, &g), cfg(td.file("config.json")) {
        if (seedDiscord) {
            buildSource(d);
            buildTarget(d);
        }
        plat.exeDir = td.file("app");
        makeDirs(plat.exeDir);
        plat.exePath = pathJoin(plat.exeDir, "Vanguard.exe");
        writeFile(plat.exePath, orig::fakeExe("12.2.3"));
        plat.openUrl = [this](const std::string& u) {
            openedUrls.push_back(u);
            return true;
        };
        plat.openPath = [this](const std::string& p) {
            openedPaths.push_back(p);
            return true;
        };
        plat.restart = [this](const std::string& p) {
            restarts.push_back(p);
            return restartOk;
        };
        opt.threads = false;
        opt.engine.threads = false;
        opt.publicKeyHex = orig::kPub;
        opt.machineId = "VM-AAAAAAAAAAAA";
        opt.legacyActivations = td.file("legacy/activations.json");
        if (boot_) {
            boot();
            if (seedDiscord)
                seedLogins();
        }
    }

    /// alice, bob and carol have verified (dave has not): their logins are in the app's store, and Discord
    /// knows the same tokens
    void seedLogins() {
        for (const char* u : {"201", "202", "203"})
            im().store.put(u, std::string("acc") + u, std::string("ref") + u, 604800,
                           std::string("user") + u);
    }

    std::string home() const { return td.file("data"); }

    void boot() {
        c.reset();
        c.reset(new Controller(&net, &cfg, home(), plat, opt));
        im().api.sleeper = [](double) {
        };
        c->engine().api.sleeper = [](double) {
        };
    }

    Controller::Impl& im() { return *c->impl(); }

    Json call(const std::string& name, const Json& p = Json::object()) { return c->call(name, p); }

    Json st() { return c->state(); }

    void connect() {
        cfg.secretSet("bot_token", d.botToken);
        call("app.connect");
        c->settle();
    }

    /// connects, picks the old server as source and the new one as target, and waits for both to load
    void ready() {
        connect();
        call("app.setSource", jobj({{"key", "guild:1"}}));
        call("app.setTarget", jobj({{"gid", "2"}}));
        c->settle();
    }

    void noDelay() { call("app.setCfg", jobj({{"key", "options.delay_seconds"}, {"value", 0.3}})); }

    void writeOwnerFile(const std::string& seed = orig::kSeed) {
        owner::OwnerConfig oc = orig::cfgFor(g, seed);
        std::string err;
        owner::saveConfig(home(), oc, &err);
    }

    std::string lastLog() {
        auto l = c->logLines();
        return l.empty() ? std::string() : l.back().text;
    }

    bool logHas(const std::string& what) {
        for (const auto& l : c->logLines(1000)) {
            if (l.text.find(what) != std::string::npos)
                return true;
        }
        return false;
    }
};

}  // namespace crig
