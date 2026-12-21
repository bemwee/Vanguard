// Rich Presence: settings, payload text, the rotating manager (fake Discord app) and the real socket client
// (fake Discord app on a unix socket).
#include <atomic>
#include <cstring>
#include <thread>
#include "botrig.h"
#ifndef _WIN32
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif
using namespace vg;
using namespace rig;

static const char* CID = "123456789012345678";
typedef std::vector<std::pair<std::string, std::string>> Vars;

TEST(presence_defaults_and_cleanup) {
    Json d = presence::defaults();
    CHECK(!d["enabled"].asBool());
    CHECK_EQ(d["frames"].size(), (size_t)2);
    CHECK_EQ(d["buttons"].size(), (size_t)2);
    Json c = presence::getCfg(jobj({{"interval", 1},
                                    {"activity_type", "dancing"},
                                    {"timestamp", "later"},
                                    {"client_id", "  123456789012345678 "}}));
    CHECK_EQ(c["interval"].asInt(), 15LL);
    CHECK_EQ(c["activity_type"].asStr(), "playing");
    CHECK_EQ(c["timestamp"].asStr(), "bot");
    CHECK_EQ(c["client_id"].asStr(), CID);
    CHECK_EQ(presence::getCfg(jobj({{"interval", 99999}}))["interval"].asInt(), 600LL);
    CHECK_EQ(presence::getCfg(jobj({{"interval", "45"}}))["interval"].asInt(), 45LL);
    Json many = Json::array();
    for (int i = 0; i < 12; i++)
        many.push(jobj({{"details", "d" + std::to_string(i)}, {"state", "s"}}));
    CHECK_EQ(presence::getCfg(jobj({{"frames", many}}))["frames"].size(), (size_t)8);
    // an empty list falls back to the defaults
    CHECK_EQ(presence::getCfg(jobj({{"frames", Json::array()}}))["frames"].size(), (size_t)2);
    CHECK_EQ(presence::getCfg(
                 jobj({{"buttons", jarr({jobj({{"label", "a"}, {"url", "https://x.io"}})})}}))["buttons"]
                 .size(),
             (size_t)2);
    CHECK_EQ(presence::getCfg(Json("garbage"))["interval"].asInt(), 20LL);
    CHECK_EQ(presence::activityType("playing"), 0LL);
    CHECK_EQ(presence::activityType("listening"), 2LL);
    CHECK_EQ(presence::activityType("watching"), 3LL);
    CHECK_EQ(presence::activityType("competing"), 5LL);
    CHECK_EQ(presence::activityType("x"), -1LL);
    CHECK(presence::validClientId(CID));
    CHECK(presence::validClientId(" 123456789012345678 "));
    CHECK(!presence::validClientId("abc"));
    CHECK(!presence::validClientId("1234"));
    CHECK(!presence::validClientId("12345678901234567890123"));
    CHECK_EQ(presence::fmtUptime(5), "5s");
    CHECK_EQ(presence::fmtUptime(125), "2m");
    CHECK_EQ(presence::fmtUptime(3700), "1h 1m");
    CHECK_EQ(presence::fmtUptime(90000), "1d 1h");
    CHECK_EQ(presence::fmtUptime(-3), "0s");
}

TEST(presence_problems_and_presets) {
    CHECK_EQ(presence::problems(Json()).size(), (size_t)1);
    CHECK(contains(presence::problems(Json())[0], "Application ID"));
    CHECK(contains(presence::problems(jobj({{"client_id", "12ab"}}))[0], "17-19 digits"));
    CHECK_EQ(presence::problems(jobj({{"client_id", CID}})).size(), (size_t)0);
    auto p = presence::problems(
        jobj({{"client_id", CID},
              {"buttons", jarr({jobj({{"label", "Join"}, {"url", "not a link"}}),
                                jobj({{"label", "Ok"}, {"url", "https://example.com"}})})}}));
    CHECK_EQ(p.size(), (size_t)1);
    CHECK(contains(p[0], "Button 1"));
    CHECK_EQ(presence::presetNames().size(), (size_t)5);
    for (const std::string& n : presence::presetNames()) {
        Json pr = presence::preset(n);
        CHECK(pr.isObj());
        Json cfg = pr;
        cfg["client_id"] = CID;
        CHECK_EQ(presence::problems(cfg).size(), (size_t)0);
        Json out = presence::buildPayload(cfg, {{"bot", "V"}, {"server", "S"}}, 0, 100, 200);
        CHECK(out["details"].isStr());
    }
    CHECK(presence::preset("nope").isNull());
    for (auto& v : presence::kVariables)
        CHECK(v.first.size() > 2 && v.first[0] == '{');
}

TEST(presence_payload_text_and_limits) {
    Json cfg = presence::getCfg(
        jobj({{"frames",
               jarr({jobj({{"details", "Managing {server}"}, {"state", "{members} members \xC2\xB7 {bot}"}}),
                     jobj({{"details", "B"}, {"state", ""}})})},
              {"timestamp", "bot"}}));
    Vars v = {{"server", "Test Server"}, {"members", "7"}, {"bot", "Vanguard"}};
    Json p = presence::buildPayload(cfg, v, 0, 100, 200);
    CHECK_EQ(p["details"].asStr(), "Managing Test Server");
    CHECK_EQ(p["state"].asStr(), "7 members \xC2\xB7 Vanguard");
    CHECK_EQ(p["timestamps"]["start"].asInt(), 200LL);
    CHECK_EQ(p["type"].asInt(), 0LL);
    Json q = presence::buildPayload(cfg, v, 3, 100, 200);
    // frame 3 % 2 = 1: "B" is one character, Discord wants 2+, so it is left out
    CHECK(q["details"].isNull());
    CHECK(q["state"].isNull());
    Json app = cfg;
    app["timestamp"] = "app";
    CHECK_EQ(presence::buildPayload(app, v, 0, 100, 200)["timestamps"]["start"].asInt(), 100LL);
    Json none = cfg;
    none["timestamp"] = "none";
    CHECK(presence::buildPayload(none, v, 0, 100, 200)["timestamps"].isNull());
    // bot not online yet: no timer
    CHECK(presence::buildPayload(cfg, v, 0, 100, 0)["timestamps"].isNull());
    Json priv = cfg;
    priv["privacy"] = true;
    Json pp = presence::buildPayload(priv, v, 0, 100, 200);
    CHECK_EQ(pp["details"].asStr(), "Managing a server");
    CHECK(contains(pp["state"].asStr(), "many members"));
    Json longc = presence::getCfg(
        jobj({{"frames",
               jarr({jobj({{"details", std::string(300, 'x')}, {"state", "  spaced   out \n text "}})})}}));
    Json lp = presence::buildPayload(longc, v, 0, 0, 0);
    CHECK(lp["details"].asStr().size() < 140);
    CHECK(endsWith(lp["details"].asStr(), "\xE2\x80\xA6"));
    CHECK_EQ(lp["state"].asStr(), "spaced out text");
    Json uni = presence::getCfg(
        jobj({{"frames", jarr({jobj({{"details", std::string(200, 'x')}, {"state", ""}})})}}));
    std::string u = presence::buildPayload(uni, v, 0, 0, 0)["details"].asStr();
    CHECK_EQ(u.size(), (size_t)127 + 3);
    Json art = cfg;
    art["large_image"] = "mp:external/abc";
    art["large_text"] = "Vanguard {server}";
    art["small_image"] = "https://img.example/x.png";
    art["small_text"] = "";
    Json ap = presence::buildPayload(art, v, 0, 0, 0);
    CHECK_EQ(ap["assets"]["large_image"].asStr(), "mp:external/abc");
    CHECK_EQ(ap["assets"]["large_text"].asStr(), "Vanguard Test Server");
    CHECK_EQ(ap["assets"]["small_image"].asStr(), "https://img.example/x.png");
    CHECK(ap["assets"]["small_text"].isNull());
    Json noart = presence::buildPayload(cfg, v, 0, 0, 0);
    CHECK(noart["assets"].isNull());
    Json bt = cfg;
    bt["buttons"] = jarr({jobj({{"label", "Docs"}, {"url", "https://example.com/docs"}}),
                          jobj({{"label", "Bad"}, {"url", "javascript:alert(1)"}})});
    Json bp = presence::buildPayload(bt, v, 0, 0, 0);
    CHECK_EQ(bp["buttons"].size(), (size_t)1);
    CHECK_EQ(bp["buttons"].at(0)["label"].asStr(), "Docs");
    Json wt = cfg;
    wt["activity_type"] = "watching";
    CHECK_EQ(presence::buildPayload(wt, v, 0, 0, 0)["type"].asInt(), 3LL);
    Json tm = presence::getCfg(
        jobj({{"frames", jarr({jobj({{"details", "It is {time} on {date}"}, {"state", ""}})})}}));
    std::string td = presence::buildPayload(tm, {}, 0, 0, 0)["details"].asStr();
    CHECK(td.size() >= 20);
    CHECK(td.find('{') == std::string::npos);
}

TEST(presence_ipc_frame_layout) {
    std::string f = presence::ipcFrame(1, jobj({{"a", 1}}));
    CHECK_EQ(f.size(), (size_t)(8 + 7));
    CHECK_EQ((int)(unsigned char)f[0], 1);
    CHECK_EQ((int)(unsigned char)f[1], 0);
    CHECK_EQ((int)(unsigned char)f[4], 7);
    CHECK_EQ(f.substr(8), "{\"a\":1}");
    std::string h = presence::ipcFrame(0, jobj({{"v", 1}, {"client_id", CID}}));
    CHECK_EQ((int)(unsigned char)h[0], 0);
    CHECK_EQ((size_t)(unsigned char)h[4], h.size() - 8);
}

// The manager against an in-memory Discord app
static Json cfgOn(const std::string& id = CID) {
    Json c = presence::defaults();
    c["enabled"] = true;
    c["client_id"] = id;
    c["interval"] = 20;
    c["timestamp"] = "none";
    c["frames"] = jarr({jobj({{"details", "Managing {server}"}, {"state", ""}}),
                        jobj({{"details", "Online for {uptime}"}, {"state", ""}})});
    return c;
}

TEST(presence_manager_connects_rotates_and_dedupes) {
    FakeIpcState s;
    PresenceManager m(factoryFor(s));
    CHECK_EQ(m.status(), "off");
    m.configure(cfgOn());
    m.setVars({{"server", "Alpha"}, {"uptime", "3m"}}, 0);
    double t = 1000;
    m.tick(t);
    CHECK_EQ(s.connects, 1);
    CHECK_EQ(s.connectedId, CID);
    CHECK_EQ(m.status(), "connected");
    CHECK_EQ(s.sent.size(), (size_t)1);
    CHECK_EQ(s.sent[0]["details"].asStr(), "Managing Alpha");
    CHECK_EQ(m.updates(), 1LL);
    m.tick(t + 1);
    m.tick(t + 5);
    CHECK_EQ(s.sent.size(), (size_t)1);
    // same text: nothing new is sent
    CHECK_EQ(m.status(), "connected");
    m.tick(t + 21);
    CHECK_EQ(s.sent.size(), (size_t)2);
    // next line after the interval
    CHECK_EQ(s.sent[1]["details"].asStr(), "Online for 3m");
    m.tick(t + 42);
    CHECK_EQ(s.sent.size(), (size_t)3);
    // and back around
    CHECK_EQ(s.sent[2]["details"].asStr(), "Managing Alpha");
    m.setVars({{"server", "Beta"}, {"uptime", "3m"}}, 0);
    m.tick(t + 43);
    // Discord only takes a few updates, so wait a few seconds
    CHECK_EQ(s.sent.size(), (size_t)3);
    m.tick(t + 47);
    CHECK_EQ(s.sent.size(), (size_t)4);
    CHECK_EQ(s.sent[3]["details"].asStr(), "Managing Beta");
    CHECK_EQ(m.last()["details"].asStr(), "Managing Beta");
    CHECK_EQ(s.connects, 1);
    Json oneLine = cfgOn();
    oneLine["rotate"] = false;
    m.configure(oneLine);
    m.tick(t + 60);
    CHECK_EQ(s.sent.back()["details"].asStr(), "Managing Beta");
    m.tick(t + 90);
    // never moves on
    CHECK_EQ(s.sent.back()["details"].asStr(), "Managing Beta");
    size_t before = s.sent.size();
    m.configure(oneLine);
    m.tick(t + 100);
    // saving the settings again re-sends right away
    CHECK_EQ(s.sent.size(), before + 1);
}

TEST(presence_manager_off_and_bad_ids) {
    FakeIpcState s;
    PresenceManager m(factoryFor(s));
    m.configure(cfgOn(""));
    m.tick(1000);
    CHECK_EQ(m.status(), "no_id");
    CHECK_EQ(s.connects, 0);
    m.configure(cfgOn("abc"));
    m.tick(1001);
    CHECK_EQ(m.status(), "bad_id");
    CHECK(contains(m.detail(), "17-19"));
    CHECK_EQ(s.connects, 0);
    m.configure(cfgOn());
    m.tick(1002);
    CHECK_EQ(m.status(), "connected");
    Json off = cfgOn();
    off["enabled"] = false;
    m.configure(off);
    m.tick(1003);
    CHECK_EQ(m.status(), "off");
    CHECK_EQ(s.closes, 1);
    // the card is cleared first
    CHECK(s.sent.back().isNull());
    m.tick(1004);
    // and nothing reconnects
    CHECK_EQ(s.connects, 1);
    s.failConnect = true;
    s.badId = true;
    s.errText = "Invalid Client ID";
    m.configure(cfgOn());
    m.tick(1010);
    CHECK_EQ(m.status(), "bad_id");
    CHECK_EQ(m.detail(), "Invalid Client ID");
}

TEST(presence_manager_retries_and_recovers) {
    FakeIpcState s;
    PresenceManager m(factoryFor(s));
    s.failConnect = true;
    m.configure(cfgOn());
    m.tick(1000);
    CHECK_EQ(s.connects, 1);
    CHECK_EQ(m.status(), "waiting");
    CHECK(contains(m.detail(), "Open Discord"));
    m.tick(1005);
    // waits 10 s between tries
    CHECK_EQ(s.connects, 1);
    s.failConnect = false;
    m.tick(1011);
    CHECK_EQ(s.connects, 2);
    CHECK_EQ(m.status(), "connected");
    CHECK_EQ(s.sent.size(), (size_t)1);
    // Discord closes (restarted): reconnect after a few seconds, resend the card
    s.aliveVal = false;
    m.tick(1020);
    CHECK_EQ(m.status(), "waiting");
    CHECK_EQ(s.closes, 1);
    CHECK_EQ(s.connects, 2);
    m.tick(1021);
    CHECK_EQ(s.connects, 2);
    m.tick(1024);
    CHECK_EQ(s.connects, 3);
    CHECK_EQ(m.status(), "connected");
    CHECK_EQ(s.sent.size(), (size_t)2);
    // a failed send (broken pipe) also reconnects
    s.failSet = true;
    s.errText = "Discord closed the connection";
    Json c2 = cfgOn();
    c2["frames"] = jarr({jobj({{"details", "Something new"}, {"state", ""}})});
    m.configure(c2);
    m.tick(1040);
    CHECK_EQ(m.status(), "waiting");
    CHECK_EQ(s.closes, 2);
    s.failSet = false;
    m.tick(1044);
    CHECK_EQ(m.status(), "connected");
    CHECK_EQ(s.sent.back()["details"].asStr(), "Something new");
    // Discord answering "no" (bad data) is an error but the connection stays
    s.failSet = true;
    s.saidNo = true;
    s.errText = "bad activity";
    Json c3 = cfgOn();
    c3["frames"] = jarr({jobj({{"details", "Third text"}, {"state", ""}})});
    m.configure(c3);
    int closesBefore = s.closes;
    m.tick(1060);
    CHECK_EQ(m.status(), "error");
    CHECK_EQ(m.detail(), "bad activity");
    CHECK_EQ(s.closes, closesBefore);
    // a different Application ID reconnects with the new one
    s.failSet = false;
    s.saidNo = false;
    m.configure(cfgOn("987654321098765432"));
    m.tick(1070);
    CHECK_EQ(s.connectedId, "987654321098765432");
    CHECK_EQ(m.status(), "connected");
}

TEST(presence_manager_thread_starts_and_stops) {
    FakeIpcState s;
    PresenceManager m(factoryFor(s));
    m.configure(cfgOn());
    m.setVars({{"server", "Alpha"}}, 0);
    m.start();
    m.start();
    CHECK(rig::waitFor([&] { return m.status() == "connected"; }, 4000));
    CHECK(m.updates() >= 1);
    m.stop();
    CHECK_EQ(m.status(), "off");
    CHECK(s.closes >= 1);
    // stopping twice is fine
    m.stop();
}

// The real client against a fake Discord app on a unix socket
#ifndef _WIN32
struct FakeDiscordApp {
    enum Mode { Normal = 0, RejectId, Silent, ActivityError };

    std::string path;
    int lfd = -1;
    std::thread th;
    std::atomic<bool> run{true};
    std::atomic<int> mode{0};
    std::atomic<bool> dropNow{false}, pingNow{false};
    std::mutex mu;
    std::vector<std::pair<int, Json>> got;
    std::atomic<int> accepted{0};

    explicit FakeDiscordApp(const std::string& dir) {
        path = pathJoin(dir, "discord-ipc-0");
        lfd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un a;
        std::memset(&a, 0, sizeof a);
        a.sun_family = AF_UNIX;
        std::memcpy(a.sun_path, path.c_str(), path.size());
        ::unlink(path.c_str());
        ::bind(lfd, (sockaddr*)&a, sizeof a);
        ::listen(lfd, 4);
        th = std::thread([this] { loop(); });
    }

    ~FakeDiscordApp() {
        run = false;
        if (th.joinable())
            th.join();
        ::close(lfd);
        ::unlink(path.c_str());
    }

    std::vector<std::pair<int, Json>> frames() {
        std::lock_guard<std::mutex> l(mu);
        return got;
    }

    int count(int op) {
        int n = 0;
        for (auto& f : frames())
            if (f.first == op)
                n++;
        return n;
    }

    static void sendFrame(int fd, int op, const Json& j) {
        std::string f = presence::ipcFrame(op, j);
        size_t off = 0;
        while (off < f.size()) {
            ssize_t n = ::send(fd, f.data() + off, f.size() - off, MSG_NOSIGNAL);
            if (n <= 0)
                return;
            off += (size_t)n;
        }
    }

    void loop() {
        while (run) {
            pollfd p{lfd, POLLIN, 0};
            if (::poll(&p, 1, 30) <= 0)
                continue;
            int fd = ::accept(lfd, nullptr, nullptr);
            if (fd < 0)
                continue;
            accepted++;
            serve(fd);
            ::close(fd);
        }
    }

    void serve(int fd) {
        std::string buf;
        while (run) {
            if (dropNow.exchange(false))
                return;
            if (pingNow.exchange(false))
                sendFrame(fd, 3, jobj({{"nonce", "ping1"}}));
            pollfd p{fd, POLLIN, 0};
            int r = ::poll(&p, 1, 30);
            if (r <= 0) {
                continue;
            }
            char tmp[4096];
            ssize_t n = ::recv(fd, tmp, sizeof tmp, 0);
            if (n <= 0) {
                return;
            }
            buf.append(tmp, (size_t)n);
            while (buf.size() >= 8) {
                uint32_t op = 0, len = 0;
                for (int i = 0; i < 4; i++) {
                    op |= (uint32_t)(unsigned char)buf[i] << (8 * i);
                    len |= (uint32_t)(unsigned char)buf[4 + i] << (8 * i);
                }
                if (buf.size() < 8 + len) {
                    break;
                }
                Json body = Json::parse(buf.substr(8, len));
                buf.erase(0, 8 + len);
                {
                    std::lock_guard<std::mutex> l(mu);
                    got.emplace_back((int)op, body);
                }
                if (op == 0) {
                    if (mode == RejectId) {
                        sendFrame(fd, 2, jobj({{"code", 4000}, {"message", "Invalid Client ID"}}));
                        return;
                    }
                    if (mode == Silent) {
                        continue;
                    }
                    // pings may arrive at any time, even mid-handshake
                    sendFrame(fd, 3, jobj({{"nonce", "hello"}}));
                    sendFrame(fd, 1,
                              jobj({{"cmd", "DISPATCH"}, {"evt", "READY"}, {"data", jobj({{"v", 1}})}}));
                } else if (op == 1 && body["cmd"].asStr() == "SET_ACTIVITY") {
                    if (mode == ActivityError)
                        sendFrame(fd, 1,
                                  jobj({{"cmd", "SET_ACTIVITY"},
                                        {"evt", "ERROR"},
                                        {"data", jobj({{"code", 4000}, {"message", "Invalid activity"}})},
                                        {"nonce", body["nonce"]}}));
                    else
                        sendFrame(fd, 1,
                                  jobj({{"cmd", "SET_ACTIVITY"},
                                        {"data", body["args"]["activity"]},
                                        {"nonce", body["nonce"]}}));
                } else if (op == 2)
                    return;
            }
        }
    }
};

TEST(ipc_real_client_handshake_and_activity) {
    TempDir td;
    FakeDiscordApp app(td.path);
    auto c = makeIpcClientIn(td.path);
    std::string err;
    bool bad = false;
    CHECK(c->connect(CID, err, bad));
    CHECK(!bad);
    CHECK(c->alive());
    auto fr = app.frames();
    CHECK(fr.size() >= 1);
    CHECK_EQ(fr[0].first, 0);
    CHECK_EQ(fr[0].second["client_id"].asStr(), CID);
    CHECK_EQ(fr[0].second["v"].asInt(), 1LL);
    // it answered the handshake ping with a pong
    CHECK(rig::waitFor([&] { return app.count(4) >= 1; }, 2000));
    bool no = false;
    Json act = jobj({{"details", "Hello there"}, {"type", 0}});
    CHECK(c->setActivity(act, err, no));
    CHECK(!no);
    bool found = false;
    for (auto& f : app.frames())
        if (f.first == 1 && f.second["cmd"].asStr() == "SET_ACTIVITY") {
            found = true;
            CHECK_EQ(f.second["args"]["activity"]["details"].asStr(), "Hello there");
            CHECK(f.second["args"]["pid"].asInt() > 0);
            CHECK(f.second["nonce"].isStr());
        }
    CHECK(found);
    // clearing the card
    CHECK(c->setActivity(Json(), err, no));
    app.pingNow = true;
    CHECK(rig::waitFor(
        [&] {
            c->alive();
            return app.count(4) >= 2;
        },
        2000));
    c->close();
    CHECK(!c->alive());
    CHECK(!c->setActivity(act, err, no));
    CHECK_EQ(err, "not connected");
}

TEST(ipc_real_client_errors) {
    TempDir td;
    std::string err;
    bool bad = false;
    {
        auto c = makeIpcClientIn(td.path);
        CHECK(!c->connect(CID, err, bad));
        CHECK(contains(err, "Open Discord"));
        CHECK(!bad);
        // nobody listening
    }
    FakeDiscordApp app(td.path);
    app.mode = FakeDiscordApp::RejectId;
    {
        auto c = makeIpcClientIn(td.path);
        CHECK(!c->connect(CID, err, bad));
        CHECK(bad);
        CHECK_EQ(err, "Invalid Client ID");
        CHECK(!c->alive());
    }
    app.mode = FakeDiscordApp::ActivityError;
    {
        auto c = makeIpcClientIn(td.path);
        CHECK(c->connect(CID, err, bad));
        bool no = false;
        CHECK(!c->setActivity(jobj({{"details", "x"}}), err, no));
        CHECK(no);
        CHECK_EQ(err, "Invalid activity");
        CHECK(c->alive());
    }
    app.mode = FakeDiscordApp::Normal;
    {
        auto c = makeIpcClientIn(td.path);
        CHECK(c->connect(CID, err, bad));
        CHECK(c->alive());
        app.dropNow = true;
        CHECK(rig::waitFor([&] { return !c->alive(); }, 2000));
        bool no = false;
        CHECK(!c->setActivity(jobj({{"details", "x"}}), err, no));
        CHECK(!no);
        // Discord quit
    }
}

TEST(presence_manager_over_real_socket) {
    TempDir td;
    FakeDiscordApp app(td.path);
    std::string dir = td.path;
    PresenceManager m([dir] { return makeIpcClientIn(dir); });
    m.configure(cfgOn());
    m.setVars({{"server", "Alpha"}, {"uptime", "1m"}}, 0);
    double t = 1000;
    m.tick(t);
    CHECK_EQ(m.status(), "connected");
    CHECK_EQ(m.updates(), 1LL);
    CHECK(rig::waitFor([&] { return app.count(1) >= 1; }, 2000));
    m.tick(t + 1);
    CHECK_EQ(m.updates(), 1LL);
    app.dropNow = true;
    CHECK(rig::waitFor(
        [&] {
            m.tick(t += 1);
            return m.status() == "waiting";
        },
        3000));
    CHECK(rig::waitFor(
        [&] {
            m.tick(t += 1);
            return m.status() == "connected";
        },
        4000));
    // Discord restarted: it reconnected and sent the card again
    CHECK_EQ(m.updates(), 2LL);
    app.mode = FakeDiscordApp::Silent;
    Json off = cfgOn();
    off["enabled"] = false;
    m.configure(off);
    m.tick(t += 1);
    CHECK_EQ(m.status(), "off");
}
#endif
