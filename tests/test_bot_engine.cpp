// The running engine against the fake Discord gateway: connect, READY / GUILD_CREATE, messages, slash
// commands, intents fallback, status, presence, shutdown.
#include "botrig.h"
using namespace vg;
using namespace rig;

static int g_seq = 0;

static std::string hello() {
    return "{\"op\":10,\"d\":{\"heartbeat_interval\":40000}}";
}

static std::string ev(const std::string& t, const Json& d) {
    return "{\"op\":0,\"s\":" + std::to_string(++g_seq) + ",\"t\":\"" + t + "\",\"d\":" + d.dump() + "}";
}

static Json readyPayload() {
    return jobj({{"session_id", "sess1"},
                 {"resume_gateway_url", "wss://resume.fake"},
                 {"user", jobj({{"id", "900"}, {"username", "RestoreBot"}})},
                 {"application", jobj({{"id", "111222333444555666"}})}});
}

static Json guildPayload(Rig& r, const std::string& gid = "1") {
    std::lock_guard<std::recursive_mutex> l(r.d.mu);
    auto& g = r.d.guilds[gid];
    Json p = jobj({{"id", gid},
                   {"name", g.name},
                   {"owner_id", g.owner},
                   {"member_count", (long long)g.members.size()}});
    p["channels"] = Json::array();
    for (auto& c : g.channels)
        p["channels"].push(c);
    p["roles"] = Json::array();
    for (auto& c : g.roles)
        p["roles"].push(c);
    p["members"] = Json::array();
    for (auto& kv : g.members)
        p["members"].push(kv.second);
    return p;
}

static int gwCount(Rig& r, int op) {
    std::lock_guard<std::recursive_mutex> l(r.d.mu);
    int n = 0;
    for (auto& s : r.d.gwIn)
        if (Json::parse(s)["op"].asInt() == op)
            n++;
    return n;
}

static Json gwLast(Rig& r, int op) {
    std::lock_guard<std::recursive_mutex> l(r.d.mu);
    Json x;
    for (auto& s : r.d.gwIn) {
        Json j = Json::parse(s);
        if (j["op"].asInt() == op)
            x = j;
    }
    return x;
}

static void deliver(Rig& r, const std::string& m) {
    r.d.deliver(m);
}

static Json interaction(Rig& r, const std::string& uid, const std::string& name,
                        const std::vector<std::pair<std::string, Json>>& opts = {}) {
    Json m = r.member(uid);
    Json o = Json::array();
    for (auto& kv : opts)
        o.push(jobj({{"name", kv.first}, {"value", kv.second}}));
    Json mem = jobj({{"user", m["user"]}, {"roles", m["roles"]}});
    mem["permissions"] = std::to_string(r.E().cache.perms("1", mem, "100"));
    return jobj({{"id", "ix" + std::to_string(++g_seq)},
                 {"token", "tk" + std::to_string(g_seq)},
                 {"application_id", "111222333444555666"},
                 {"type", 2},
                 {"guild_id", "1"},
                 {"channel_id", "100"},
                 {"member", mem},
                 {"data", jobj({{"name", name}, {"options", o}})}});
}

/// start the engine against the fake gateway and wait until READY + the server are in
static void goOnline(Rig& r) {
    deliver(r, hello());
    r.E().start();
    CHECK(waitFor([&] { return gwCount(r, 2) >= 1; }));
    deliver(r, ev("READY", readyPayload()));
    deliver(r, ev("GUILD_CREATE", guildPayload(r)));
    CHECK(waitFor([&] { return r.E().gatewayState() == "online" && r.E().cache.hasGuild("1"); }));
}

TEST(engine_gateway_end_to_end) {
    Rig r(true);
    Engine& e = r.E();
    deliver(r, hello());
    Json st = e.start();
    CHECK(st["running"].asBool());
    CHECK(waitFor([&] { return gwCount(r, 2) >= 1; }));
    Json id = gwLast(r, 2);
    CHECK_EQ(id["d"]["intents"].asInt(), (long long)e.intents());
    CHECK((id["d"]["intents"].asInt() & intents::MESSAGE_CONTENT) != 0);
    CHECK_EQ(id["d"]["token"].asStr(), r.d.botToken);
    CHECK_EQ(id["d"]["presence"]["status"].asStr(), "online");
    deliver(r, ev("READY", readyPayload()));
    deliver(r, ev("GUILD_CREATE", guildPayload(r)));
    CHECK(waitFor([&] { return e.cache.hasGuild("1") && e.gatewayState() == "online"; }));
    CHECK_EQ(e.cache.appId(), "111222333444555666");
    CHECK(waitFor([&] {
        std::lock_guard<std::recursive_mutex> l(r.d.mu);
        return r.d.commandsRegistered.size() == 47;
        // slash commands registered once the server shows up
    }));
    CHECK(waitFor([&] { return startsWith(e.getG("slash_sig").asStr(), "111222333444555666:"); }));
    CHECK_EQ(r.d.count("PUT /applications/111222333444555666/commands"), 1);
    Json s = e.state();
    CHECK_EQ(s["gateway"].asStr(), "online");
    CHECK_EQ(s["bot"]["name"].asStr(), "RestoreBot");
    CHECK_EQ(s["guilds"].size(), (size_t)1);
    CHECK(s["online_since"].asNum() > 0);
    CHECK_EQ(s["error"].asStr(), "");
    // a message is saved, published to the UI and checked by auto-mod
    r.setAutomod(jobj({{"badwords", "darn"}, {"spam_on", false}, {"dupes_on", false}}));
    Json ok = r.post("21", "hello everyone");
    deliver(r, ev("MESSAGE_CREATE", ok));
    CHECK(waitFor([&] { return e.msgCount == 1; }));
    e.waitIdle();
    CHECK(e.store.getMessage(ok["id"].asStr()).isObj());
    CHECK_EQ(e.store.getMessage(ok["id"].asStr())["channel"].asStr(), "general");
    CHECK_EQ(r.historySize("100"), (size_t)1);
    bool sawMsg = false;
    for (auto& x : e.drainEvents(0))
        if (x.name == "message" && x.data["content"].asStr() == "hello everyone")
            sawMsg = true;
    CHECK(sawMsg);
    Json bad = r.post("21", "you darn thing");
    deliver(r, ev("MESSAGE_CREATE", bad));
    CHECK(waitFor([&] { return r.historySize("100") == 1; }));
    // removed by auto-mod
    e.waitIdle();
    // edit + delete
    Json edited = ok;
    edited["content"] = "hello edited";
    deliver(r, ev("MESSAGE_UPDATE", edited));
    CHECK(waitFor([&] { return e.store.getMessage(ok["id"].asStr())["content"].asStr() == "hello edited"; }));
    deliver(r, ev("MESSAGE_DELETE", jobj({{"id", ok["id"]}, {"channel_id", "100"}, {"guild_id", "1"}})));
    CHECK(waitFor([&] { return e.store.getMessage(ok["id"].asStr())["deleted"].asBool(); }));
    // a slash command comes through the gateway and is answered on its own thread
    Json ix = interaction(r, "11", "warn", {{"member", "21"}, {"reason", "via gateway"}});
    deliver(r, ev("INTERACTION_CREATE", ix));
    CHECK(waitFor([&] {
        std::lock_guard<std::recursive_mutex> l(r.d.mu);
        return !r.d.replies.empty();
    }));
    e.waitIdle();
    CHECK(waitFor([&] { return contains(r.lastReply()["body"]["content"].asStr(), "Warned alice"); }));
    CHECK_EQ(e.store.caseCount("1"), (size_t)1);
    // someone joins, someone leaves
    deliver(r, ev("GUILD_MEMBER_ADD", jobj({{"guild_id", "1"},
                                            {"user", r.d.mkUser("40", "newbie")},
                                            {"roles", Json::array()},
                                            {"joined_at", isoUtc()}})));
    CHECK(waitFor([&] { return e.cache.member("1", "40").isObj(); }));
    deliver(r, ev("GUILD_MEMBER_REMOVE", jobj({{"guild_id", "1"}, {"user", r.d.mkUser("40", "newbie")}})));
    CHECK(waitFor([&] { return e.cache.member("1", "40").isNull(); }));
    // another server appears and is dropped again
    r.d.addGuild("2", "Second", "10");
    r.d.addChannel("2", "200", "chat");
    deliver(r, ev("GUILD_CREATE", guildPayload(r, "2")));
    CHECK(waitFor([&] { return e.state()["guilds"].size() == 2; }));
    deliver(r, ev("GUILD_DELETE", jobj({{"id", "2"}})));
    CHECK(waitFor([&] { return e.state()["guilds"].size() == 1; }));
    // same commands: not registered again
    CHECK_EQ(r.d.count("PUT /applications/111222333444555666/commands"), 1);
    // stop
    Json off = e.stop();
    CHECK(!off["running"].asBool());
    CHECK_EQ(off["gateway"].asStr(), "offline");
    CHECK(!e.cache.hasGuild("1"));
    CHECK_EQ(off["online_since"].asNum(), 0.0);
}

TEST(engine_intents_fallback_then_reconnect) {
    Rig r(true);
    Engine& e = r.E();
    deliver(r, hello());
    e.start();
    CHECK(waitFor([&] { return gwCount(r, 2) == 1; }));
    CHECK(!e.reduced);
    long long full = gwLast(r, 2)["d"]["intents"].asInt();
    CHECK((full & intents::PRIVILEGED) != 0);
    // Discord: the two privileged switches are off
    deliver(r, "CLOSE:4014");
    CHECK(waitFor([&] { return e.reduced.load(); }));
    CHECK(waitFor([&] { return r.d.count("WS ") == 2; }, 6000));
    bool warned = false;
    for (auto& l : e.logLines())
        if (l.level == "warn" && contains(l.text, "Privileged Gateway Intents"))
            warned = true;
    CHECK(warned);
    deliver(r, hello());
    CHECK(waitFor([&] { return gwCount(r, 2) == 2; }, 6000));
    long long reduced = gwLast(r, 2)["d"]["intents"].asInt();
    CHECK((reduced & intents::PRIVILEGED) == 0);
    CHECK_EQ(reduced, (long long)e.intents());
    CHECK((reduced & intents::GUILDS) != 0);
    // the short "intents" note is not left on screen
    CHECK_EQ(e.error(), "");
    deliver(r, ev("READY", readyPayload()));
    CHECK(waitFor([&] { return e.gatewayState() == "online"; }));
    CHECK(e.state()["reduced"].asBool());
    // refused again with the reduced set: that is an error the person must see
    deliver(r, "CLOSE:4014");
    CHECK(waitFor([&] { return !e.error().empty(); }));
    CHECK(contains(e.error(), "intents"));
    CHECK(!e.gatewayWanted());
    // pressing Start again tries the full set again
    deliver(r, hello());
    e.start();
    CHECK(!e.reduced);
    CHECK(waitFor([&] { return gwCount(r, 2) == 3; }));
    CHECK((gwLast(r, 2)["d"]["intents"].asInt() & intents::PRIVILEGED) != 0);
}

TEST(engine_fatal_close_codes_and_start_errors) {
    {
        Rig r(true);
        Engine& e = r.E();
        deliver(r, hello());
        e.start();
        CHECK(waitFor([&] { return gwCount(r, 2) == 1; }));
        deliver(r, "CLOSE:4004");
        CHECK(waitFor([&] { return !e.error().empty(); }));
        CHECK(contains(lower(e.error()), "token"));
        CHECK(!e.gatewayWanted());
        CHECK_EQ(e.state()["gateway"].asStr(), "offline");
    }
    {
        Rig r(true);
        Engine& e = r.E();
        r.cfg.secretSet("bot_token", "");
        char k = ' ';
        std::string m = errOf([&] { e.start(); }, &k);
        CHECK_EQ(k, 'U');
        CHECK(contains(m, "bot token"));
        CHECK(!e.gatewayWanted());
    }
    {
        Rig r(true);
        Engine& e = r.E();
        r.cfg.secretSet("bot_token", "WRONG_TOKEN_" + std::string(30, 'z'));
        char k = ' ';
        errOf([&] { e.start(); }, &k);
        CHECK_EQ(k, 'A');
        CHECK(!e.gatewayWanted());
    }
    {
        Rig r(true);
        Engine& e = r.E();
        deliver(r, hello());
        e.start();
        Json again = e.start();
        CHECK(again["running"].asBool());
        CHECK(waitFor([&] { return gwCount(r, 2) >= 1; }));
        CHECK_EQ(r.d.count("WS "), 1);
        // starting twice does nothing new
    }
}

TEST(engine_reconnects_and_resumes_after_a_drop) {
    Rig r(true);
    Engine& e = r.E();
    goOnline(r);
    deliver(r, "CLOSE:1006");
    CHECK(waitFor([&] { return r.d.count("WS ") == 2; }, 5000));
    deliver(r, hello());
    CHECK(waitFor([&] { return gwCount(r, 6) == 1; }, 5000));
    CHECK_EQ(gwLast(r, 6)["d"]["session_id"].asStr(), "sess1");
    CHECK_EQ(r.d.count("WS wss://resume.fake"), 1);
    deliver(r, "{\"op\":0,\"s\":" + std::to_string(++g_seq) + ",\"t\":\"RESUMED\",\"d\":{}}");
    CHECK(waitFor([&] { return e.gatewayState() == "online"; }));
    // nothing was lost
    CHECK(e.cache.hasGuild("1"));
}

TEST(engine_asks_for_the_member_list_when_a_module_needs_it) {
    Rig r(true);
    Engine& e = r.E();
    e.modules.save("1", "rolekeep", jobj({{"enabled", true}}));
    goOnline(r);
    CHECK(waitFor([&] { return gwCount(r, 8) == 1; }));
    CHECK_EQ(gwLast(r, 8)["d"]["guild_id"].asStr(), "1");
    deliver(r, ev("GUILD_MEMBERS_CHUNK", jobj({{"guild_id", "1"}, {"members", jarr({r.member("22")})}})));
    CHECK(waitFor([&] { return e.cache.member("1", "22").isObj(); }));
}

TEST(engine_register_commands_signature) {
    Rig r;
    Engine& e = r.E();
    e.ensureToken();
    CHECK(!e.registerCommands());
    // no application id yet
    CHECK_EQ(r.d.count("PUT /applications"), 0);
    e.cache.setAppId("111222333444555666");
    CHECK(e.registerCommands());
    CHECK_EQ(r.d.count("PUT /applications/111222333444555666/commands"), 1);
    CHECK_EQ(r.d.commandsRegistered.size(), (size_t)47);
    CHECK(e.registerCommands());
    // same list: nothing sent
    CHECK_EQ(r.d.count("PUT /applications/"), 1);
    CHECK(e.registerCommands(true));
    CHECK_EQ(r.d.count("PUT /applications/"), 2);
    e.cache.setAppId("999888777666555444");
    CHECK(e.registerCommands());
    // another bot = another signature
    CHECK_EQ(r.d.count("PUT /applications/999888777666555444/commands"), 1);
    e.setG("slash_sig", "");
    r.d.failContains = "PUT /applications";
    CHECK(!e.registerCommands());
    r.d.failContains.clear();
    CHECK_EQ(e.getG("slash_sig").asStr(), "");
    bool warned = false;
    for (auto& l : e.logLines())
        if (contains(l.text, "Couldn't register"))
            warned = true;
    CHECK(warned);
    CHECK(e.registerCommands());
    // the next try works
    CHECK(!e.getG("slash_sig").asStr().empty());
}

TEST(engine_status_payload_and_live_update) {
    Rig r(true);
    Engine& e = r.E();
    CHECK_EQ(e.statusPayload()["status"].asStr(), "online");
    CHECK_EQ(e.statusPayload()["activities"].size(), (size_t)0);
    e.setG("status", jobj({{"status", "dnd"}, {"type", "playing"}, {"text", "with fire"}}));
    Json p = e.statusPayload();
    CHECK_EQ(p["status"].asStr(), "dnd");
    CHECK_EQ(p["activities"].at(0)["name"].asStr(), "with fire");
    CHECK_EQ(p["activities"].at(0)["type"].asInt(), 0LL);
    e.setG("status", jobj({{"status", "bogus"}, {"type", "bogus"}, {"text", "x"}}));
    CHECK_EQ(e.statusPayload()["status"].asStr(), "online");
    CHECK_EQ(e.statusPayload()["activities"].size(), (size_t)0);
    e.setG("status", jobj({{"type", "custom"}, {"text", "Be nice"}}));
    CHECK_EQ(e.statusPayload()["activities"].at(0)["type"].asInt(), 4LL);
    CHECK_EQ(e.statusPayload()["activities"].at(0)["state"].asStr(), "Be nice");
    e.setG("status", jobj({{"type", "streaming"}, {"text", "live"}, {"url", "https://twitch.tv/x"}}));
    CHECK_EQ(e.statusPayload()["activities"].at(0)["url"].asStr(), "https://twitch.tv/x");
    e.setG("status", jobj({{"type", "streaming"}, {"text", "live"}, {"url", "javascript:1"}}));
    CHECK(e.statusPayload()["activities"].at(0)["url"].isNull());
    e.setG("status", jobj({{"type", "watching"}, {"text", std::string(300, 'a')}}));
    CHECK_EQ(e.statusPayload()["activities"].at(0)["name"].asStr().size(), (size_t)128);
    CHECK_EQ(e.statusPayload()["activities"].at(0)["type"].asInt(), 3LL);
    e.setG("status", jobj({{"type", "competing"}, {"text", "chess"}, {"status", "idle"}}));
    CHECK_EQ(e.statusPayload()["activities"].at(0)["type"].asInt(), 5LL);
    deliver(r, hello());
    e.start();
    CHECK(waitFor([&] { return gwCount(r, 2) == 1; }));
    CHECK_EQ(gwLast(r, 2)["d"]["presence"]["status"].asStr(), "idle");
    CHECK_EQ(gwLast(r, 2)["d"]["presence"]["activities"].at(0)["name"].asStr(), "chess");
    deliver(r, ev("READY", readyPayload()));
    CHECK(waitFor([&] { return e.gatewayState() == "online"; }));
    e.setG("status", jobj({{"type", "playing"}, {"text", "later"}, {"status", "online"}}));
    e.applyStatus();
    CHECK(waitFor([&] { return gwCount(r, 3) >= 1; }));
    // changed while running: sent at once
    CHECK_EQ(gwLast(r, 3)["d"]["activities"].at(0)["name"].asStr(), "later");
}

TEST(engine_presence_gets_live_variables) {
    FakeIpcState s;
    EngineOptions o;
    Rig r(true);
    r.e.reset();
    EngineOptions opt;
    opt.threads = true;
    opt.tickMs = 30;
    opt.backoffMs = {10, 20, 30};
    opt.gatewayRecvMs = 10;
    opt.presenceFactory = factoryFor(s);
    r.e.reset(new Engine(&r.d, &r.cfg, r.td.path, opt));
    r.e->api.sleeper = [](double) {
    };
    Engine& e = *r.e;
    Json rich = presence::defaults();
    rich["enabled"] = true;
    rich["client_id"] = "123456789012345678";
    rich["timestamp"] = "bot";
    rich["frames"] =
        jarr({jobj({{"details", "Managing {server}"}, {"state", "{members} members \xC2\xB7 {bot}"}})});
    e.setG("rich", rich);
    goOnline(r);
    CHECK(waitFor(
        [&] { return s.sentCount() >= 1 && contains(s.lastSent()["details"].asStr(), "Test Server"); },
        6000));
    Json a = s.lastSent();
    CHECK_EQ(a["details"].asStr(), "Managing Test Server");
    CHECK(contains(a["state"].asStr(), "RestoreBot"));
    CHECK(a["timestamps"]["start"].asInt() > 0);
    CHECK_EQ(e.presenceState()["status"].asStr(), "connected");
    auto vars = e.presenceVars();
    std::map<std::string, std::string> vm(vars.begin(), vars.end());
    CHECK_EQ(vm["server"], "Test Server");
    CHECK_EQ(vm["servers"], "1");
    CHECK_EQ(vm["bot"], "RestoreBot");
    CHECK_EQ(vm["version"], "12");
    CHECK(vm.count("uptime") && vm.count("ping") && vm.count("messages") && vm.count("page"));
    e.setPage("Moderation");
    CHECK_EQ(e.page(), "Moderation");
}

TEST(engine_logs_events_and_serialize) {
    Rig r;
    Engine& e = r.E();
    std::vector<std::string> heard;
    e.onLog = [&](const std::string& lv, const std::string& t) {
        heard.push_back(lv + ":" + t);
    };
    e.log("info", "one");
    e.log("warn", "two");
    e.log("error", "three");
    CHECK_EQ(heard.size(), (size_t)3);
    CHECK_EQ(heard[1], "warn:two");
    auto ls = e.logLines();
    CHECK_EQ(ls.size(), (size_t)3);
    CHECK_EQ(ls[0].text, "one");
    CHECK(ls[2].seq > ls[0].seq);
    CHECK_EQ(e.logLines(ls[1].seq).size(), (size_t)1);
    auto last2 = e.logLines(0, 2);
    CHECK_EQ(last2.size(), (size_t)2);
    CHECK_EQ(last2[1].text, "three");
    e.onLog = [](const std::string&, const std::string&) {
        throw std::runtime_error("listener bug");
    };
    e.log("info", "still fine");
    auto all = e.logLines();
    // a broken listener can't break the bot
    CHECK_EQ(all.back().text, "still fine");
    for (int i = 0; i < 2100; i++) {
        e.log("info", "x" + std::to_string(i));
    }
    CHECK_EQ(e.logLines(0, 99999).size(), (size_t)2000);
    e.emit("a", jobj({{"n", 1}}));
    e.emit("b", jobj({{"n", 2}}));
    auto evs = e.drainEvents(0);
    CHECK_EQ(evs.size(), (size_t)2);
    CHECK_EQ(evs[0].name, "a");
    CHECK_EQ(e.drainEvents(evs[0].seq).size(), (size_t)1);
    CHECK_EQ(e.drainEvents(0, 1).size(), (size_t)1);
    CHECK_EQ(e.drainEvents(evs[1].seq).size(), (size_t)0);
    r.ready();
    Json act = e.logAction("tester", "1", "did a thing");
    CHECK_EQ(act["guild"].asStr(), "Test Server");
    bool saw = false;
    for (auto& x : e.drainEvents(0))
        if (x.name == "action" && x.data["text"].asStr() == "did a thing")
            saw = true;
    CHECK(saw);
    Json m = jobj(
        {{"id", "5"},
         {"guild_id", "1"},
         {"channel_id", "100"},
         {"author", jobj({{"id", "21"}, {"username", "alice"}, {"global_name", "Alice G"}})},
         {"member", jobj({{"nick", ""}})},
         {"content", "look https://tenor.com/view/x-1 and https://example.com/page"},
         {"timestamp", "2024-05-05T10:00:00Z"},
         {"attachments", jarr({jobj({{"url", "https://cdn/a.png"}, {"content_type", "image/png"}}),
                               jobj({{"url", "https://cdn/b.mp4"}, {"content_type", "video/mp4"}}),
                               jobj({{"url", "https://cdn/c.zip"}, {"content_type", "application/zip"}})})},
         {"sticker_items", jarr({jobj({{"id", "77"}, {"name", "wave"}})})},
         {"embeds", jarr({jobj({{"url", "https://giphy.com/g"}, {"type", "gifv"}}),
                          jobj({{"url", "https://site/x"}, {"type", "link"}})})}});
    Json row = e.serialize(m);
    CHECK_EQ(row["channel"].asStr(), "general");
    CHECK_EQ(row["author_display"].asStr(), "Alice G");
    CHECK(!row["is_bot"].asBool());
    CHECK_EQ(row["ts"].asStr(), "2024-05-05T10:00:00Z");
    std::string kinds;
    for (const Json& x : row["media"].arr())
        kinds += x.at(0).asStr() + ",";
    // attachments, sticker, embeds, then a gif
    CHECK_EQ(kinds, "IMAGE,VIDEO,FILE,STICKER,GIF,EMBED,GIF,");
    // link in the text
    m["member"]["nick"] = "Ally";
    CHECK_EQ(e.serialize(m)["author_display"].asStr(), "Ally");
    Json bare = jobj({{"id", "6"}, {"author", jobj({{"id", "1"}, {"username", "u"}, {"bot", true}})}});
    Json rb = e.serialize(bare);
    CHECK(rb["is_bot"].asBool());
    CHECK_EQ(rb["author_display"].asStr(), "u");
    CHECK(rb["ts"].isStr());
}

TEST(engine_ticker_thread_ends_raid_mode_by_itself) {
    Rig r(true);
    Engine& e = r.E();
    goOnline(r);
    e.raid.start("1", 5, "test");
    CHECK(e.raid.active("1"));
    e.raid.setUntil("1", nowSec() + 0.2);
    CHECK(waitFor([&] { return !e.raid.active("1"); }, 6000));
    CHECK(e.state()["raids"].size() == 0);
}

TEST(engine_shuts_down_cleanly_while_busy) {
    for (int round = 0; round < 3; round++) {
        Rig r(true);
        goOnline(r);
        for (int i = 0; i < 20; i++)
            deliver(r, ev("MESSAGE_CREATE", r.msg("21", "spam " + std::to_string(i))));
        for (int i = 0; i < 5; i++)
            deliver(r, ev("INTERACTION_CREATE", interaction(r, "11", "stats")));
        sleepMs(15 * round);
        // the Rig goes away with work still queued - no crash, no hang, no sanitizer report
    }
    CHECK(true);
}
