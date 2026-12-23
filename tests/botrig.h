// botrig.h - a ready-made server + bot for the bot tests: fake Discord, config, engine, helpers.
#pragma once
#include <chrono>
#include "t.h"
#include "testutil.h"
#include "../src/core/bot.h"

namespace rig {
using namespace vg;

/// a Discord snowflake for a message that is `ageSec` old
inline std::string snow(double ageSec = 0) {
    static unsigned long long counter = 0;
    unsigned long long ms = (unsigned long long)((nowSec() - ageSec) * 1000.0) - 1420070400000ULL;
    return std::to_string((ms << 22) | (++counter & 0x3FFFFF));
}

template <class F>
inline bool waitFor(F f, int ms = 4000) {
    auto t0 = std::chrono::steady_clock::now();
    while (
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count() <
        ms) {
        if (f())
            return true;
        sleepMs(5);
    }
    return f();
}

// perms: 1024 view, 2048 send, 8192 manage messages, 2=kick 4=ban, 1<<40 moderate, 8 admin
constexpr const char* kEveryone = "1071698660929";

struct Rig {
    TempDir td;
    fake::Discord d;
    Config cfg;
    std::unique_ptr<Engine> e;

    // what the licence says; a test can take it away
    std::atomic<bool> premium{true};

    explicit Rig(bool threads = false, bool seed = true, AudioOpener audio = nullptr)
        : cfg(td.file("config.json")) {
        if (seed)
            standardGuild();
        cfg.secretSet("bot_token", d.botToken);
        EngineOptions o;
        o.threads = threads;
        o.tickMs = 30;
        o.backoffMs = {10, 20, 30};
        o.gatewayRecvMs = 10;
        o.openAudio = audio;
        o.premium = [this] {
            return premium.load();
        };
        e.reset(new Engine(&d, &cfg, td.path, o));
        e->api.sleeper = [](double) {
        };
    }

    Engine& E() { return *e; }

    /// guild "1": owner 10, bot 900 (admin role 60, position 10), mod 11 (role 50, pos 5), alice 21 / bob 22
    /// (role 70, pos 1), high 23 (role 80, pos 20)
    void standardGuild() {
        d.addGuild("1", "Test Server", "10");
        d.addRole("1", "50", "Mod", 5,
                  std::to_string(P::MODERATE_MEMBERS | P::KICK_MEMBERS | P::BAN_MEMBERS | P::MANAGE_MESSAGES |
                                 P::MANAGE_NICKNAMES | P::VIEW_CHANNEL | P::SEND_MESSAGES));
        d.addRole("1", "60", "Vanguard", 10, "8");
        d.addRole("1", "70", "Member", 1, "0");
        d.addRole("1", "80", "Boss", 20, "0");
        d.addRole("1", "90", "Managed", 2, "0");
        d.guilds["1"].roles.back()["managed"] = true;
        d.addChannel("1", "100", "general", 0, "", 1);
        d.addChannel("1", "101", "modlog", 0, "", 2);
        d.addChannel("1", "102", "Voice", 2, "", 3);
        d.addChannel("1", "103", "Info", 4, "", 0);
        d.addMember("1", "10", "owner");
        d.addMember("1", "900", "RestoreBot", {"60"}, true);
        d.addMember("1", "11", "modguy", {"50"});
        d.addMember("1", "21", "alice", {"70"});
        d.addMember("1", "22", "bob", {"70"}, false, "Bobby");
        d.addMember("1", "23", "boss", {"80"});
    }

    void ready() { e->ensureGuild("1"); }

    Act act(const std::string& uid, const std::string& reason = "") {
        Act a;
        a.gid = "1";
        a.uid = uid;
        a.reason = reason;
        return a;
    }

    void setModcfg(const Json& patch) {
        Json c = mod::getCfg(patch);
        e->store.setGs("1", "modcfg", c);
    }

    void setAutomod(const Json& patch) {
        Json s = automodDefaults();
        for (auto& k : patch.keys())
            s[k] = patch[k];
        s["enabled"] = true;
        e->store.setGs("1", "automod", automodNormalize(s));
    }

    Json member(const std::string& uid) {
        std::lock_guard<std::recursive_mutex> l(d.mu);
        auto it = d.guilds["1"].members.find(uid);
        return it == d.guilds["1"].members.end() ? Json() : it->second;
    }

    bool banned(const std::string& uid) {
        std::lock_guard<std::recursive_mutex> l(d.mu);
        return d.guilds["1"].bans.count(uid) > 0;
    }

    /// messages the bot sent into a channel
    std::vector<Json> sentTo(const std::string& cid) {
        std::lock_guard<std::recursive_mutex> l(d.mu);
        std::vector<Json> v;
        for (auto& m : d.sent)
            if (m["channel_id"].asStr() == cid)
                v.push_back(m);
        return v;
    }

    std::vector<std::string> dmsTo(const std::string& uid) {
        std::lock_guard<std::recursive_mutex> l(d.mu);
        std::vector<std::string> v;
        for (auto& x : d.dms)
            if (x.first == uid)
                v.push_back(x.second);
        return v;
    }

    /// a MESSAGE_CREATE payload from a member of guild 1
    Json msg(const std::string& uid, const std::string& content, const std::string& cid = "100",
             const std::string& id = "") {
        Json m = member(uid);
        Json mm = jobj({{"roles", m["roles"]}, {"joined_at", "2024-01-02T03:04:05.000000+00:00"}});
        return jobj({{"id", id.empty() ? snow() : id},
                     {"guild_id", "1"},
                     {"channel_id", cid},
                     {"author", m["user"]},
                     {"member", mm},
                     {"content", content},
                     {"timestamp", isoUtc()},
                     {"mentions", Json::array()},
                     {"mention_roles", Json::array()},
                     {"attachments", Json::array()},
                     {"embeds", Json::array()}});
    }

    /// like msg() but also puts the message into the fake's history so it can be deleted
    Json post(const std::string& uid, const std::string& content, const std::string& cid = "100") {
        Json m = msg(uid, content, cid);
        std::lock_guard<std::recursive_mutex> l(d.mu);
        d.messages[cid].push_back(m);
        return m;
    }

    size_t historySize(const std::string& cid) {
        std::lock_guard<std::recursive_mutex> l(d.mu);
        return d.messages[cid].size();
    }

    Json lastReply() {
        std::lock_guard<std::recursive_mutex> l(d.mu);
        return d.replies.empty() ? Json() : d.replies.back();
    }
};

/// an in-memory "Discord app" for Rich Presence tests
struct FakeIpcState {
    int connects = 0, closes = 0;
    bool failConnect = false, badId = false, failSet = false, saidNo = false, aliveVal = true;
    std::string connectedId, errText;
    std::vector<Json> sent;
    std::mutex mu;

    size_t sentCount() {
        std::lock_guard<std::mutex> l(mu);
        return sent.size();
    }

    Json lastSent() {
        std::lock_guard<std::mutex> l(mu);
        return sent.empty() ? Json() : sent.back();
    }
};

struct FakeIpc : IpcClient {
    FakeIpcState* s;

    explicit FakeIpc(FakeIpcState* st) : s(st) {}

    bool connect(const std::string& id, std::string& err, bool& bad) override {
        std::lock_guard<std::mutex> l(s->mu);
        s->connects++;
        if (s->failConnect) {
            err = s->errText;
            bad = s->badId;
            return false;
        }
        s->connectedId = id;
        s->aliveVal = true;
        return true;
    }

    bool setActivity(const Json& a, std::string& err, bool& no) override {
        std::lock_guard<std::mutex> l(s->mu);
        if (s->failSet) {
            err = s->errText;
            no = s->saidNo;
            return false;
        }
        s->sent.push_back(a);
        return true;
    }

    void close() override {
        std::lock_guard<std::mutex> l(s->mu);
        s->closes++;
    }

    bool alive() override {
        std::lock_guard<std::mutex> l(s->mu);
        return s->aliveVal;
    }
};

inline PresenceManager::Factory factoryFor(FakeIpcState& s) {
    return [&s] {
        return std::unique_ptr<IpcClient>(new FakeIpc(&s));
    };
}

/// what a call throws ("" when it doesn't); kind: 'U' UserError, 'A' ApiError, 'O' something else, ' '
/// nothing
template <class F>
inline std::string errOf(F f, char* kind = nullptr) {
    char k = ' ';
    try {
        f();
        return "";
    } catch (const UserError& ex) {
        k = 'U';
        if (kind)
            *kind = k;
        return ex.what();
    } catch (const ApiError& ex) {
        k = 'A';
        if (kind)
            *kind = k;
        return ex.what();
    } catch (const std::exception& ex) {
        k = 'O';
        if (kind)
            *kind = k;
        return ex.what();
    }
}

inline bool hasText(const Json& v, const std::string& needle) {
    return contains(v.dump(), needle);
}
}  // namespace rig
