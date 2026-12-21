#include "t.h"
#include "testutil.h"
#include "../src/core/gateway.h"
#include <atomic>
#include <chrono>
using namespace vg;

template <class F>
static bool waitFor(F f, int ms = 3000) {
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

struct GwRig {
    fake::Discord d;
    TestApi t;
    std::mutex mu;
    std::vector<std::string> states, types, logs;
    int fatal = 0, intentsCb = 0;
    std::string fatalMsg;
    std::vector<Json> data;
    std::unique_ptr<Gateway> gw;

    GwRig() : t(d) {
        GatewayHandlers h;
        h.onState = [this](const std::string& s, const std::string&) {
            std::lock_guard<std::mutex> l(mu);
            states.push_back(s);
        };
        h.onDispatch = [this](const std::string& ty, const Json& dd) {
            std::lock_guard<std::mutex> l(mu);
            types.push_back(ty);
            data.push_back(dd);
        };
        h.onFatal = [this](int c, const std::string& m) {
            std::lock_guard<std::mutex> l(mu);
            fatal = c;
            fatalMsg = m;
        };
        h.onIntents = [this]() {
            std::lock_guard<std::mutex> l(mu);
            intentsCb++;
        };
        h.onLog = [this](const std::string& s) {
            std::lock_guard<std::mutex> l(mu);
            logs.push_back(s);
        };
        Gateway::Options o;
        o.net = &d;
        o.rest = &t.api;
        o.token = d.botToken;
        o.intents = intents::GUILDS | intents::GUILD_MESSAGES;
        o.recvMs = 10;
        o.backoffMs = {10, 20, 30};
        o.presence = jobj({{"status", "idle"}, {"activities", Json::array()}});
        gw.reset(new Gateway(o, h));
    }

    static std::string hello(int interval = 1000) {
        return "{\"op\":10,\"d\":{\"heartbeat_interval\":" + std::to_string(interval) + "}}";
    }

    static std::string ready(int s) {
        return "{\"op\":0,\"s\":" + std::to_string(s) +
               ",\"t\":\"READY\",\"d\":{\"session_id\":\"sess1\",\"resume_gateway_url\":\"wss://resume.fake\",\"user\":{\"id\":\"900\",\"username\":\"RestoreBot\"},\"application\":{\"id\":\"111\"}}}";
    }

    static std::string dispatch(int s, const std::string& t, const std::string& body) {
        return "{\"op\":0,\"s\":" + std::to_string(s) + ",\"t\":\"" + t + "\",\"d\":" + body + "}";
    }

    bool sentOp(int op, int from = 0) {
        std::lock_guard<std::recursive_mutex> l(d.mu);
        for (size_t i = (size_t)from; i < d.gwIn.size(); i++)
            if (Json::parse(d.gwIn[i])["op"].asInt() == op)
                return true;
        return false;
    }

    Json lastOp(int op) {
        std::lock_guard<std::recursive_mutex> l(d.mu);
        Json r;
        for (auto& s : d.gwIn) {
            Json j = Json::parse(s);
            if (j["op"].asInt() == op)
                r = j;
        }
        return r;
    }

    int countOp(int op) {
        std::lock_guard<std::recursive_mutex> l(d.mu);
        int n = 0;
        for (auto& s : d.gwIn)
            if (Json::parse(s)["op"].asInt() == op)
                n++;
        return n;
    }

    bool has(const std::string& s) {
        std::lock_guard<std::mutex> l(mu);
        for (auto& x : states)
            if (x == s)
                return true;
        return false;
    }
};

TEST(gateway_identify_ready_and_dispatch) {
    GwRig r;
    r.d.deliver(GwRig::hello());
    r.gw->start();
    CHECK(waitFor([&] { return r.countOp(2) == 1; }));
    Json id = r.lastOp(2);
    CHECK_EQ(id["d"]["token"].asStr(), r.d.botToken);
    CHECK_EQ(id["d"]["intents"].asInt(), (long long)(intents::GUILDS | intents::GUILD_MESSAGES));
    CHECK_EQ(id["d"]["presence"]["status"].asStr(), "idle");
    r.d.deliver(GwRig::ready(1));
    r.d.deliver(GwRig::dispatch(2, "MESSAGE_CREATE", "{\"id\":\"5\",\"content\":\"hi\"}"));
    CHECK(waitFor([&] {
        std::lock_guard<std::mutex> l(r.mu);
        return r.types.size() == 2;
    }));
    CHECK_EQ(r.gw->state(), "online");
    CHECK(r.has("connecting"));
    CHECK(r.has("online"));
    {
        std::lock_guard<std::mutex> l(r.mu);
        CHECK_EQ(r.types[1], "MESSAGE_CREATE");
        CHECK_EQ(r.data[1]["content"].asStr(), "hi");
    }
    r.gw->stop();
    CHECK_EQ(r.gw->state(), "offline");
    CHECK(!r.gw->wantOpen());
}

TEST(gateway_asks_discord_for_the_url) {
    GwRig r;
    r.gw.reset();
    GatewayHandlers h;
    Gateway::Options o;
    o.net = &r.d;
    o.rest = &r.t.api;
    o.token = r.d.botToken;
    o.recvMs = 10;
    r.gw.reset(new Gateway(o, h));
    r.d.deliver(GwRig::hello());
    r.gw->start();
    CHECK(waitFor([&] { return r.countOp(2) == 1; }));
    CHECK(r.d.saw("GET /gateway/bot"));
    CHECK(r.d.saw("WS wss://gateway.fake/?v=10&encoding=json"));
    r.gw->stop();
}

TEST(gateway_heartbeat_and_ack_then_missing_ack_reconnects) {
    GwRig r;
    r.d.deliver(GwRig::hello(1000));
    r.gw->start();
    // first beat within one interval
    CHECK(waitFor([&] { return r.countOp(1) >= 1; }, 1800));
    r.d.deliver("{\"op\":11}");
    CHECK(waitFor([&] { return r.gw->latencyMs() >= 0 && r.countOp(1) >= 2; }, 2500));
    // now never ack again: the next beat notices and reconnects
    CHECK(waitFor(
        [&] {
            std::lock_guard<std::mutex> l(r.mu);
            for (auto& s : r.logs)
                if (contains(s, "stopped answering"))
                    return true;
            return false;
        },
        3500));
    r.gw->stop();
}

TEST(gateway_reconnect_request_resumes) {
    GwRig r;
    r.d.deliver(GwRig::hello());
    r.gw->start();
    CHECK(waitFor([&] { return r.countOp(2) == 1; }));
    r.d.deliver(GwRig::ready(1));
    r.d.deliver(GwRig::dispatch(2, "GUILD_CREATE", "{\"id\":\"1\"}"));
    CHECK(waitFor([&] {
        std::lock_guard<std::mutex> l(r.mu);
        return r.types.size() == 2;
    }));
    r.d.deliver("{\"op\":7}");
    CHECK(waitFor([&] { return r.d.count("WS ") == 2; }));
    r.d.deliver(GwRig::hello());
    CHECK(waitFor([&] { return r.countOp(6) == 1; }));
    Json rs = r.lastOp(6);
    CHECK_EQ(rs["d"]["session_id"].asStr(), "sess1");
    CHECK_EQ(rs["d"]["seq"].asInt(), 2);
    CHECK_EQ(r.d.count("WS wss://resume.fake"), 1);
    r.d.deliver("{\"op\":0,\"s\":3,\"t\":\"RESUMED\",\"d\":{}}");
    CHECK(waitFor([&] { return r.gw->state() == "online"; }));
    r.gw->stop();
}

TEST(gateway_invalid_session_logs_in_again) {
    GwRig r;
    r.d.deliver(GwRig::hello());
    r.gw->start();
    CHECK(waitFor([&] { return r.countOp(2) == 1; }));
    r.d.deliver(GwRig::ready(1));
    CHECK(waitFor([&] { return r.gw->state() == "online"; }));
    r.d.deliver("{\"op\":9,\"d\":false}");
    // identifies again (not resume)
    CHECK(waitFor([&] { return r.countOp(2) == 2; }));
    CHECK_EQ(r.countOp(6), 0);
    r.d.deliver("{\"op\":9,\"d\":true}");
    r.d.deliver(GwRig::ready(5));
    r.gw->stop();
}

TEST(gateway_fatal_and_intents_close_codes) {
    {
        GwRig r;
        r.d.deliver(GwRig::hello());
        r.d.deliver("CLOSE:4004");
        r.gw->start();
        CHECK(waitFor([&] {
            std::lock_guard<std::mutex> l(r.mu);
            return r.fatal == 4004;
        }));
        CHECK(contains(r.fatalMsg, "token"));
        CHECK(waitFor([&] { return !r.gw->wantOpen(); }));
        r.gw->stop();
        CHECK_EQ(r.gw->state(), "offline");
    }
    {
        GwRig r;
        r.d.deliver("CLOSE:4014");
        r.gw->start();
        CHECK(waitFor([&] {
            std::lock_guard<std::mutex> l(r.mu);
            return r.intentsCb == 1;
        }));
        CHECK(waitFor([&] { return !r.gw->wantOpen(); }));
        r.gw->stop();
    }
    {
        GwRig r;
        r.d.deliver("CLOSE:4000");
        // an ordinary drop: tries again
        r.gw->start();
        CHECK(waitFor([&] { return r.d.count("WS ") >= 2; }));
        r.gw->stop();
    }
}

TEST(gateway_bad_token_and_refused_connection) {
    {
        GwRig r;
        r.t.api.token = "wrong";
        r.gw.reset();
        GatewayHandlers h;
        std::atomic<int> fatal{0};
        h.onFatal = [&](int c, const std::string&) {
            fatal = c;
        };
        Gateway::Options o;
        o.net = &r.d;
        o.rest = &r.t.api;
        o.token = "wrong";
        o.recvMs = 10;
        r.gw.reset(new Gateway(o, h));
        r.gw->start();
        CHECK(waitFor([&] { return fatal == 4004; }));
        r.gw->stop();
    }
    {
        GwRig r;
        r.gw.reset();
        GatewayHandlers h;
        Gateway::Options o;
        o.net = &r.d;
        o.rest = &r.t.api;
        o.urlOverride = "wss://refuse.me";
        o.backoffMs = {5, 5};
        o.recvMs = 10;
        r.gw.reset(new Gateway(o, h));
        r.gw->start();
        CHECK(waitFor([&] { return r.d.count("WS ") >= 3; }));
        CHECK_EQ(r.gw->state() == "reconnecting" || r.gw->state() == "connecting", true);
        r.gw->stop();
    }
}

TEST(gateway_presence_update) {
    GwRig r;
    r.d.deliver(GwRig::hello());
    r.gw->start();
    CHECK(waitFor([&] { return r.countOp(2) == 1; }));
    CHECK(r.gw->setPresence(jobj({{"status", "dnd"}})));
    CHECK(waitFor([&] { return r.countOp(3) == 1; }));
    Json p = r.lastOp(3);
    CHECK_EQ(p["d"]["status"].asStr(), "dnd");
    CHECK(p["d"]["afk"].isBool());
    r.gw->stop();
    CHECK(!r.gw->setPresence(jobj({{"status", "idle"}})));
}
