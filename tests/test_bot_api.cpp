// Every action the UI pages can call (Engine::invoke) - against the fake Discord. Includes the friendly-error
// paths.
#include <set>
#include "botrig.h"
using namespace vg;
using namespace rig;

static Json call(Rig& r, const std::string& n, const Json& p = Json::object()) {
    return r.E().invoke(n, p);
}

static std::string fail(Rig& r, const std::string& n, const Json& p, char* kind = nullptr) {
    return errOf([&] { r.E().invoke(n, p); }, kind);
}

static Json G(std::initializer_list<std::pair<const char*, Json>> kv) {
    Json o = jobj(kv);
    o["gid"] = "1";
    return o;
}

TEST(botapi_names_and_unknown_action) {
    Rig r;
    auto names = botApiNames();
    CHECK(names.size() >= 68);
    std::set<std::string> s(names.begin(), names.end());
    CHECK_EQ(s.size(), names.size());
    for (const char* n : {"status",     "start",        "stop",        "guilds",      "guildInfo",
                          "feed",       "act",          "purge",       "lockdown",    "raid",
                          "cases",      "casesCsv",     "modcfg",      "setModcfg",   "automod",
                          "setAutomod", "automodTest",  "buttons",     "postButtons", "registerCommands",
                          "chatSend",   "chatEmbed",    "channelList", "chanCreate",  "memberList",
                          "banList",    "actions",      "dbStats",     "dbBackup",    "profile",
                          "profileSet", "setBotStatus", "rich",        "setRich",     "bots",
                          "botAdd",     "botUse",       "modules"})
        CHECK(s.count(n));
    char k = ' ';
    CHECK_EQ(fail(r, "definitelyNot", Json::object(), &k), "Unknown action.");
    CHECK_EQ(k, 'U');
    // a page that sends rubbish still gets an answer
    CHECK(call(r, "status", Json())["gateway"].isStr());
    CHECK(call(r, "status", Json("junk"))["gateway"].isStr());
    char k2 = ' ';
    CHECK(contains(fail(r, "guildInfo", jobj({{"gid", "abc"}}), &k2), "Pick a server first"));
    CHECK_EQ(k2, 'U');
    CHECK(contains(fail(r, "guildInfo", Json::object()), "Pick a server first"));
}

TEST(botapi_status_guilds_and_info) {
    Rig r;
    Json st = call(r, "status");
    CHECK(!st["running"].asBool());
    CHECK_EQ(st["gateway"].asStr(), "offline");
    CHECK_EQ(st["guilds"].size(), (size_t)0);
    call(r, "pageNow", jobj({{"page", "Cases"}}));
    CHECK_EQ(r.E().page(), "Cases");
    Json gl = call(r, "guilds");
    CHECK_EQ(gl.size(), (size_t)1);
    CHECK_EQ(gl.at(0)["id"].asStr(), "1");
    CHECK_EQ(gl.at(0)["name"].asStr(), "Test Server");
    // only text channels
    Json info = call(r, "guildInfo", jobj({{"gid", "1"}}));
    CHECK_EQ(info["name"].asStr(), "Test Server");
    CHECK_EQ(info["text"].size(), (size_t)2);
    CHECK_EQ(info["text"].at(0)["name"].asStr(), "general");
    // highest first, no @everyone
    CHECK_EQ(info["roles"].at(0)["name"].asStr(), "Boss");
    size_t n = info["roles"].size();
    CHECK_EQ(n, (size_t)5);
    for (const Json& x : info["roles"].arr())
        CHECK(x["name"].asStr() != "@everyone");
    CHECK(!info["automod"].asBool());
    CHECK(!info["raid"]["on"].asBool());
    // a server the bot isn't in
    char k = ' ';
    CHECK(!fail(r, "guildInfo", jobj({{"gid", "777"}}), &k).empty());
    CHECK_EQ(k, 'A');
    Rig noTok;
    noTok.cfg.secretSet("bot_token", "");
    CHECK_EQ(call(noTok, "guilds").size(), (size_t)0);
    char k2 = ' ';
    CHECK(contains(fail(noTok, "guildInfo", jobj({{"gid", "1"}}), &k2), "bot token"));
    CHECK_EQ(k2, 'U');
}

TEST(botapi_feed_and_delete_message) {
    Rig r;
    r.ready();
    Engine& e = r.E();
    Json m1 = r.post("21", "hello world");
    Json m2 = r.post("22", "cat pictures");
    Json b = r.post("900", "i am a bot");
    Json m4 = r.msg("21", "in modlog", "101");
    for (const Json& m : {m1, m2, b, m4})
        e.dispatch("MESSAGE_CREATE", m);
    Json f = call(r, "feed", jobj({{"gid", "1"}}));
    CHECK_EQ(f["rows"].size(), (size_t)4);
    CHECK_EQ(f["total"].asInt(), 4LL);
    CHECK(f["archive"].asBool());
    CHECK_EQ(call(r, "feed", jobj({{"gid", "1"}, {"channelId", "101"}}))["rows"].size(), (size_t)1);
    CHECK_EQ(call(r, "feed", jobj({{"gid", "1"}, {"q", "CAT"}}))["rows"].size(), (size_t)1);
    CHECK_EQ(call(r, "feed", jobj({{"gid", "1"}, {"hideBots", true}}))["rows"].size(), (size_t)3);
    CHECK_EQ(call(r, "feed", jobj({{"gid", "1"}, {"limit", 2}}))["rows"].size(), (size_t)2);
    CHECK_EQ(call(r, "feed", jobj({{"gid", "2"}}))["rows"].size(), (size_t)0);
    CHECK(
        contains(fail(r, "feed", jobj({{"gid", "1"}, {"channelId", "abc"}})), "channel doesn't look right"));
    Json del = call(r, "deleteMessage", jobj({{"gid", "1"}, {"channelId", "100"}, {"messageId", m1["id"]}}));
    CHECK(del["ok"].asBool());
    CHECK(e.store.getMessage(m1["id"].asStr())["deleted"].asBool());
    CHECK_EQ(r.historySize("100"), (size_t)2);
    CHECK(contains(e.store.recentActions(5, "1").back()["text"].asStr(), "DELETE message"));
    // already gone
    CHECK(!fail(r, "deleteMessage", jobj({{"gid", "1"}, {"channelId", "100"}, {"messageId", m1["id"]}}))
               .empty());
    CHECK_EQ(call(r, "memberMessages", jobj({{"gid", "1"}, {"uid", "21"}})).size(), (size_t)2);
    CHECK(contains(fail(r, "memberMessages", jobj({{"gid", "1"}, {"uid", "x"}})), "user ID"));
}

TEST(botapi_act_every_kind) {
    Rig r;
    Engine& e = r.E();
    Json A = G({{"kind", "warn"}, {"uid", "21"}, {"reason", "spam"}});
    Json w = call(r, "act", A);
    CHECK(contains(w["text"].asStr(), "Warned alice"));
    CHECK_EQ(e.store.getCase("1", 1)["source"].asStr(), "panel");
    CHECK_EQ(e.store.getCase("1", 1)["moderator"].asStr(), "Panel");
    CHECK(!r.dmsTo("21").empty());
    // by name, DM switched off
    Json noDm = G({{"kind", "warn"}, {"user", "alice"}, {"reason", "again"}, {"dm", false}});
    size_t dms = r.dmsTo("21").size();
    call(r, "act", noDm);
    CHECK_EQ(r.dmsTo("21").size(), dms);
    CHECK(contains(
        call(r, "act", G({{"kind", "timeout"}, {"user", "<@22>"}, {"duration", "10m"}}))["text"].asStr(),
        "for 10m"));
    // a bare number means minutes
    CHECK(contains(call(r, "act", G({{"kind", "timeout"}, {"uid", "22"}, {"duration", "5"}}))["text"].asStr(),
                   "5m"));
    CHECK(contains(fail(r, "act", G({{"kind", "timeout"}, {"uid", "22"}, {"duration", "29d"}})),
                   "at most 28 days"));
    CHECK(
        contains(fail(r, "act", G({{"kind", "timeout"}, {"uid", "22"}, {"duration", "soon"}})), "like 10m"));
    CHECK(contains(call(r, "act", G({{"kind", "untimeout"}, {"uid", "22"}}))["text"].asStr(),
                   "Removed the timeout"));
    CHECK(contains(call(r, "act", G({{"kind", "nick"}, {"uid", "22"}, {"nick", "Robert"}}))["text"].asStr(),
                   "Robert"));
    CHECK_EQ(r.member("22")["nick"].asStr(), "Robert");
    CHECK(contains(call(r, "act", G({{"kind", "nick"}, {"uid", "22"}, {"nick", ""}}))["text"].asStr(),
                   "Reset"));
    CHECK(contains(call(r, "act", G({{"kind", "role"}, {"uid", "22"}, {"role", "Mod"}}))["text"].asStr(),
                   "Gave"));
    CHECK(contains(
        call(r, "act", G({{"kind", "role"}, {"uid", "22"}, {"role", "Mod"}, {"add", false}}))["text"].asStr(),
        "Took"));
    CHECK(contains(
        call(r, "act", G({{"kind", "note"}, {"uid", "22"}, {"note", "careful with this one"}}))["text"]
            .asStr(),
        "Note saved"));
    CHECK_EQ(e.store.listNotes("1", "22").size(), (size_t)1);
    call(r, "deleteNote", jobj({{"id", e.store.listNotes("1", "22")[0]["id"]}}));
    CHECK_EQ(e.store.listNotes("1", "22").size(), (size_t)0);
    CHECK(contains(call(r, "act", G({{"kind", "clearwarns"}, {"uid", "21"}}))["text"].asStr(), "Forgave 2"));
    CHECK(contains(call(r, "act", G({{"kind", "kick"}, {"uid", "22"}, {"reason", "bye"}}))["text"].asStr(),
                   "Kicked"));
    CHECK(r.member("22").isNull());
    CHECK(contains(call(r, "act", G({{"kind", "ban"}, {"uid", "21"}, {"deleteDays", 99}}))["text"].asStr(),
                   "Banned"));
    CHECK(r.banned("21"));
    CHECK(contains(call(r, "act", G({{"kind", "unban"}, {"uid", "21"}}))["text"].asStr(), "Unbanned"));
    CHECK(!r.banned("21"));
    r.d.addMember("1", "30", "carol", {"70"});
    e.ensureGuild("1", true);
    CHECK(contains(
        call(r, "act", G({{"kind", "tempban"}, {"uid", "30"}, {"duration", "2d"}}))["text"].asStr(), "2d"));
    CHECK(r.banned("30"));
    CHECK(contains(fail(r, "act", G({{"kind", "tempban"}, {"uid", "21"}, {"duration", ""}})), "like 12h"));
    r.d.addMember("1", "31", "dave", {"70"});
    e.ensureGuild("1", true);
    CHECK(contains(call(r, "act", G({{"kind", "softban"}, {"uid", "31"}}))["text"].asStr(), "Softbanned"));
    char k = ' ';
    CHECK_EQ(fail(r, "act", G({{"kind", "explode"}, {"uid", "21"}}), &k), "Unknown action.");
    CHECK_EQ(k, 'U');
    CHECK(contains(fail(r, "act", G({{"kind", "warn"}})), "Type or paste the person"));
    CHECK(contains(fail(r, "act", G({{"kind", "warn"}, {"user", "nobody-by-that-name"}})), "couldn't find"));
    // the owner and higher members are safe
    CHECK(contains(fail(r, "act", G({{"kind", "kick"}, {"uid", "23"}})), "My role must be higher"));
    CHECK(contains(fail(r, "act", G({{"kind", "ban"}, {"uid", "10"}})), "owner"));
    Json info = call(r, "lookup", G({{"user", "@Owner"}}));
    CHECK_EQ(info["id"].asStr(), "10");
    CHECK_EQ(info["name"].asStr(), "owner");
    CHECK(info["in_server"].asBool());
}

TEST(botapi_purge_lock_slowmode_raid_templates) {
    Rig r;
    Engine& e = r.E();
    for (int i = 0; i < 4; i++) {
        r.post("21", "human " + std::to_string(i));
    }
    r.post("900", "bot says hi");
    r.post("22", "visit https://example.com now");
    Json p = call(r, "purge", G({{"channelId", "100"}, {"limit", 10}, {"mode", "bots only"}}));
    CHECK_EQ(p["deleted"].asInt(), 1LL);
    CHECK_EQ(r.historySize("100"), (size_t)5);
    p = call(r, "purge", G({{"channelId", "100"}, {"limit", 10}, {"mode", "with links"}}));
    CHECK_EQ(p["deleted"].asInt(), 1LL);
    p = call(r, "purge",
             G({{"channelId", "100"}, {"limit", 10}, {"mode", "from a user"}, {"userId", "alice"}}));
    CHECK_EQ(p["deleted"].asInt(), 4LL);
    CHECK_EQ(r.historySize("100"), (size_t)0);
    CHECK(contains(fail(r, "purge", G({{"channelId", "100"}, {"mode", "from a user"}})),
                   "user ID whose messages"));
    CHECK(contains(fail(r, "purge", G({{"channelId", "100"}, {"mode", "containing text"}})),
                   "text to look for"));
    CHECK(contains(fail(r, "purge", G({{"channelId", "100"}, {"mode", "weird"}})), "Unknown purge mode"));
    CHECK(contains(fail(r, "purge", G({{"channelId", "999"}})), "Pick a text channel"));
    CHECK(contains(call(r, "lockChannel", G({{"channelId", "100"}, {"lock", true}}))["text"].asStr(),
                   "Locked"));
    CHECK(contains(call(r, "lockChannel", G({{"channelId", "100"}, {"lock", false}}))["text"].asStr(),
                   "Unlocked"));
    CHECK(contains(call(r, "slowmode", G({{"channelId", "100"}, {"seconds", 30}}))["text"].asStr(), "30s"));
    CHECK(call(r, "slowmode", G({{"channelId", "100"}, {"seconds", 999999}}))["ok"].asBool());
    CHECK_EQ(r.d.guilds["1"].channels[0]["rate_limit_per_user"].asInt(), 21600LL);
    CHECK(contains(call(r, "lockdown", G({{"lock", true}}))["text"].asStr(), "Locked 2"));
    CHECK(contains(call(r, "lockdown", G({{"lock", false}}))["text"].asStr(), "Unlocked 2"));
    CHECK(contains(call(r, "slowmodeAll", G({{"seconds", 5}}))["text"].asStr(), "5s"));
    Json on = call(r, "raid", G({{"on", true}, {"minutes", 3}, {"lock", true}}));
    CHECK(e.raid.active("1"));
    CHECK(call(r, "raidState", jobj({{"gid", "1"}}))["on"].asBool());
    CHECK(on.isObj());
    call(r, "raid", G({{"on", false}}));
    CHECK(!e.raid.active("1"));
    CHECK(!call(r, "raidState", jobj({{"gid", "1"}}))["on"].asBool());
    Json t = call(r, "templates", jobj({{"gid", "1"}}));
    CHECK_EQ(t.size(), (size_t)8);
    CHECK_EQ(t.at(0).asStr(), "Spam");
    Json saved =
        call(r, "setTemplates", jobj({{"gid", "1"}, {"list", jarr({"  First reason ", "", "Second"})}}));
    CHECK_EQ(saved.size(), (size_t)2);
    CHECK_EQ(call(r, "templates", jobj({{"gid", "1"}})).at(0).asStr(), "First reason");
    // empty = defaults again
    call(r, "setTemplates", jobj({{"gid", "1"}, {"list", Json::array()}}));
    CHECK_EQ(call(r, "templates", jobj({{"gid", "1"}})).size(), (size_t)8);
}

TEST(botapi_cases) {
    Rig r;
    Engine& e = r.E();
    call(r, "act", G({{"kind", "warn"}, {"uid", "21"}, {"reason", "first, with \"quotes\""}}));
    call(r, "act", G({{"kind", "warn"}, {"uid", "22"}, {"reason", "second"}}));
    call(r, "act", G({{"kind", "timeout"}, {"uid", "21"}, {"duration", "1h"}}));
    // newest first
    Json all = call(r, "cases", jobj({{"gid", "1"}}));
    CHECK_EQ(all["rows"].size(), (size_t)3);
    CHECK_EQ(all["total"].asInt(), 3LL);
    CHECK_EQ(all["rows"].at(0)["case_no"].asInt(), 3LL);
    CHECK_EQ(call(r, "cases", jobj({{"gid", "1"}, {"userId", "21"}}))["rows"].size(), (size_t)2);
    CHECK_EQ(call(r, "cases", jobj({{"gid", "1"}, {"action", "timeout"}}))["rows"].size(), (size_t)1);
    CHECK_EQ(call(r, "cases", jobj({{"gid", "1"}, {"search", "second"}}))["rows"].size(), (size_t)1);
    CHECK_EQ(call(r, "cases", jobj({{"gid", "1"}, {"limit", 1}}))["rows"].size(), (size_t)1);
    CHECK_EQ(call(r, "caseGet", jobj({{"gid", "1"}, {"no", 2}}))["user_name"].asStr(), "bob");
    char k = ' ';
    CHECK(contains(fail(r, "caseGet", jobj({{"gid", "1"}, {"no", 77}}), &k), "does not exist"));
    CHECK_EQ(k, 'U');
    CHECK_EQ(call(r, "caseToggle", jobj({{"gid", "1"}, {"no", 1}}))["active"].asInt(), 0LL);
    CHECK_EQ(call(r, "caseToggle", jobj({{"gid", "1"}, {"no", 1}}))["active"].asInt(), 1LL);
    Json cr = call(r, "caseReason", jobj({{"gid", "1"}, {"no", 2}, {"reason", "edited reason"}}));
    CHECK_EQ(cr["reason"].asStr(), "edited reason");
    CHECK_EQ(e.store.getCase("1", 2)["reason"].asStr(), "edited reason");
    call(r, "caseReason", jobj({{"gid", "1"}, {"no", 3}, {"reason", "=HYPERLINK(\"http://evil\")"}}));
    Json csv = call(r, "casesCsv", jobj({{"gid", "1"}}));
    std::string c = csv["csv"].asStr();
    CHECK_EQ(csv["count"].asInt(), 3LL);
    CHECK(startsWith(c,
                     "\xEF\xBB\xBF"
                     "case,time,action,user_id,user,moderator,reason,expires,status,source\r\n"));
    // spreadsheet formulas are defused size_t lines = 0; for (char ch : c) { if (ch == '\n') { lines++; } }
    // CHECK_EQ(lines, (size_t)4);
    CHECK(contains(c, "\"first, with \"\"quotes\"\"\""));
    CHECK(contains(c, "\"alice\",\"Panel\","));
    CHECK(contains(c, "\"'=HYPERLINK("));
    CHECK(!contains(c, ",\"=HYPERLINK"));
    // oldest first in the file
    CHECK(c.find("\r\n\"1\",") < c.find("\r\n\"2\","));
}

TEST(botapi_setup_automod_and_buttons) {
    Rig r;
    Engine& e = r.E();
    Json mc = call(r, "modcfg", jobj({{"gid", "1"}}));
    CHECK(mc["cfg"].isObj());
    CHECK(mc["defaults"].isObj());
    CHECK(mc["raid"].isObj());
    Json cfg = mc["cfg"];
    cfg["modlog_channel"] = "101";
    cfg["welcome"]["channel"] = "100";
    cfg["welcome"]["message"] = "Welcome {mention} to {server}! You are #{count}.";
    cfg["welcome"]["enabled"] = true;
    Json saved = call(r, "setModcfg", jobj({{"gid", "1"}, {"cfg", cfg}}));
    CHECK_EQ(saved["modlog_channel"].asStr(), "101");
    CHECK_EQ(call(r, "modcfg", jobj({{"gid", "1"}}))["cfg"]["modlog_channel"].asStr(), "101");
    Json badc = cfg;
    badc["modlog_channel"] = "55555";
    CHECK(
        contains(fail(r, "setModcfg", jobj({{"gid", "1"}, {"cfg", badc}})), "mod-log channel was not found"));
    Json badw = cfg;
    badw["welcome"]["channel"] = "55555";
    CHECK(
        contains(fail(r, "setModcfg", jobj({{"gid", "1"}, {"cfg", badw}})), "welcome channel was not found"));
    CHECK(call(r, "testWelcome", jobj({{"gid", "1"}}))["ok"].asBool());
    auto sent = r.sentTo("100");
    CHECK_EQ(sent.size(), (size_t)1);
    CHECK(contains(sent[0]["content"].asStr(), "<@900>"));
    CHECK(contains(sent[0]["content"].asStr(), "Test Server"));
    Rig fresh;
    CHECK(contains(fail(fresh, "testWelcome", jobj({{"gid", "1"}})), "Pick a welcome channel"));
    Json am = call(r, "automod", jobj({{"gid", "1"}}));
    CHECK(!am["settings"]["enabled"].asBool());
    CHECK(am["defaults"].isObj());
    Json s = am["settings"];
    s["enabled"] = true;
    s["badwords"] = "darn";
    Json sv = call(r, "setAutomod", jobj({{"gid", "1"}, {"settings", s}}));
    CHECK(sv["enabled"].asBool());
    CHECK(call(r, "automod", jobj({{"gid", "1"}}))["settings"]["enabled"].asBool());
    CHECK(call(r, "guildInfo", jobj({{"gid", "1"}}))["automod"].asBool());
    Json t1 = call(r, "automodTest", jobj({{"gid", "1"}, {"settings", s}, {"text", "oh darn it"}}));
    CHECK(!t1["hit"].asStr().empty());
    CHECK(contains(t1["text"].asStr(), "Would be caught"));
    Json t2 = call(r, "automodTest", jobj({{"gid", "1"}, {"settings", s}, {"text", "all good"}}));
    CHECK_EQ(t2["hit"].asStr(), "");
    CHECK(contains(t2["text"].asStr(), "would pass"));
    CHECK_EQ(call(r, "buttons", jobj({{"gid", "1"}}))["roles"].asStr(), "");
    call(r, "setButtons", jobj({{"gid", "1"}, {"roles", "Helper, Trainee"}}));
    CHECK_EQ(call(r, "buttons", jobj({{"gid", "1"}}))["roles"].asStr(), "Helper, Trainee");
    Json pb = call(r, "postButtons", jobj({{"gid", "1"}, {"channelId", "101"}}));
    CHECK(pb["ok"].asBool());
    CHECK(!pb["message_id"].asStr().empty());
    auto ps = r.sentTo("101");
    CHECK_EQ(ps.size(), (size_t)1);
    CHECK_EQ(ps[0]["components"].size(), (size_t)3);
    // saving the roles didn't lose the posted message
    Json b2 = call(r, "buttons", jobj({{"gid", "1"}}));
    CHECK_EQ(b2["channel"].asStr(), "101");
    CHECK_EQ(b2["message"].asStr(), pb["message_id"].asStr());
    CHECK_EQ(b2["roles"].asStr(), "Helper, Trainee");
    CHECK(
        contains(fail(r, "postButtons", jobj({{"gid", "1"}, {"channelId", "102"}})), "Pick a text channel"));
    CHECK(e.store.recentActions(10, "1").size() >= 3);
}

TEST(botapi_slash_command_actions) {
    Rig r;
    Engine& e = r.E();
    Json list = call(r, "commandList");
    CHECK_EQ(list.size(), (size_t)65);
    bool warn = false;
    for (const Json& c : list.arr())
        if (c["name"].asStr() == "warn") {
            warn = true;
            CHECK_EQ(c["options"].at(0).asStr(), "member");
            CHECK(!c["description"].asStr().empty());
        }
    CHECK(warn);
    Json res = call(r, "registerCommands");
    CHECK(res["ok"].asBool());
    CHECK_EQ(res["count"].asInt(), 65LL);
    CHECK_EQ(r.d.commandsRegistered.size(), (size_t)67);
    CHECK_EQ(e.cache.appId(), "111222333444555666");
    // pressing the button always sends
    CHECK(call(r, "registerCommands")["ok"].asBool());
    CHECK_EQ(r.d.count("PUT /applications/111222333444555666/commands"), 2);
    r.d.failContains = "PUT /applications";
    CHECK(contains(fail(r, "registerCommands", Json::object()), "didn't accept"));
    r.d.failContains.clear();
}

TEST(botapi_chat) {
    // #modlog hidden from @everyone ... but the bot is admin
    Rig r;
    Engine& e = r.E();
    r.d.guilds["1"].channels[1]["permission_overwrites"] =
        jarr({jobj({{"id", "1"}, {"type", 0}, {"allow", "0"}, {"deny", "1024"}})});
    Json cc = call(r, "chatChannels", jobj({{"gid", "1"}}));
    CHECK_EQ(cc.size(), (size_t)2);
    CHECK_EQ(cc.at(0)["name"].asStr(), "general");
    Json m1 = r.post("21", "first");
    Json m2 = r.post("22", "second");
    Json h = call(r, "chatHistory", G({{"channelId", "100"}, {"limit", 10}}));
    CHECK_EQ(h["channel"]["name"].asStr(), "general");
    CHECK_EQ(h["rows"].size(), (size_t)2);
    CHECK_EQ(h["rows"].at(0)["content"].asStr(), "first");
    CHECK_EQ(h["rows"].at(1)["content"].asStr(), "second");
    CHECK_EQ(h["rows"].at(0)["guild_id"].asStr(), "1");
    CHECK_EQ(call(r, "chatHistory", G({{"channelId", "100"}, {"limit", 1}}))["rows"].size(), (size_t)1);
    CHECK(contains(fail(r, "chatHistory", G({{"channelId", "102"}})), "Pick a text channel"));
    Json sd = call(r, "chatSend", G({{"channelId", "100"}, {"text", "hello @everyone"}}));
    CHECK(sd["ok"].asBool());
    auto sent = r.sentTo("100");
    CHECK_EQ(sent.back()["allowed_mentions"]["parse"].size(), (size_t)2);
    call(r, "chatSend", G({{"channelId", "100"}, {"text", "important"}, {"pingEveryone", true}}));
    CHECK_EQ(r.sentTo("100").back()["allowed_mentions"]["parse"].size(), (size_t)3);
    CHECK(contains(fail(r, "chatSend", G({{"channelId", "100"}, {"text", "   "}})), "Type a message first"));
    CHECK(contains(fail(r, "chatSend", G({{"channelId", "102"}, {"text", "hi"}})), "Pick a text channel"));
    CHECK(call(r, "chatEmbed",
               G({{"channelId", "100"},
                  {"title", "Rules"},
                  {"description", "Be kind."},
                  {"color", "#FF0000"}}))["ok"]
              .asBool());
    Json emb = r.sentTo("100").back()["embeds"].at(0);
    CHECK_EQ(emb["title"].asStr(), "Rules");
    CHECK_EQ(emb["color"].asInt(), 0xFF0000LL);
    call(r, "chatEmbed", G({{"channelId", "100"}, {"title", "Plain"}, {"color", "zzz"}}));
    CHECK_EQ(r.sentTo("100").back()["embeds"].at(0)["color"].asInt(), 0x8C3CFFLL);
    CHECK(r.sentTo("100").back()["embeds"].at(0)["description"].isNull());
    CHECK(contains(fail(r, "chatEmbed", G({{"channelId", "100"}})), "title or some text"));
    CHECK(e.store.recentActions(10, "1").size() >= 3);
}

TEST(botapi_channels) {
    Rig r;
    Json cl = call(r, "channelList", jobj({{"gid", "1"}}));
    CHECK_EQ(cl.size(), (size_t)4);
    bool cat = false;
    for (const Json& c : cl.arr())
        if (c["type"].asInt() == 4)
            cat = true;
    CHECK(cat);
    call(r, "lockChannel", G({{"channelId", "100"}, {"lock", true}}));
    Json locked = call(r, "channelList", jobj({{"gid", "1"}}));
    for (const Json& c : locked.arr()) {
        CHECK_EQ(c["locked"].asBool(), c["id"].asStr() == "100");
    }
    Json c1 =
        call(r, "chanCreate", G({{"kind", "text"}, {"name", "  My New   Channel "}, {"parentId", "103"}}));
    CHECK(c1["ok"].asBool());
    CHECK(contains(c1["text"].asStr(), "my-new-channel"));
    CHECK(r.E().cache.channel("1", c1["id"].asStr()).isObj());
    Json c2 = call(r, "chanCreate", G({{"kind", "voice"}, {"name", "Hang Out"}}));
    CHECK(contains(c2["text"].asStr(), "hang out"));
    Json c3 = call(r, "chanCreate", G({{"kind", "category"}, {"name", "Archive"}}));
    CHECK(contains(c3["text"].asStr(), "ARCHIVE"));
    CHECK(contains(fail(r, "chanCreate", G({{"kind", "forum"}, {"name", "x"}})),
                   "Pick text, voice or category"));
    CHECK(contains(fail(r, "chanCreate", G({{"kind", "text"}, {"name", "   "}})), "Type a name"));
    CHECK(contains(call(r, "chanRename", G({{"channelId", c1["id"]}, {"name", "renamed"}}))["text"].asStr(),
                   "renamed"));
    CHECK_EQ(r.E().cache.channel("1", c1["id"].asStr())["name"].asStr(), "renamed");
    CHECK(contains(fail(r, "chanRename", G({{"channelId", c1["id"]}, {"name", ""}})), "Type the new name"));
    CHECK(contains(call(r, "chanDelete", G({{"channelId", c1["id"]}}))["text"].asStr(), "renamed"));
    CHECK(r.E().cache.channel("1", c1["id"].asStr()).isNull());
    CHECK(!fail(r, "chanDelete", G({{"channelId", c1["id"]}})).empty());
    r.d.guilds["1"].botMayManageChannels = false;
    CHECK(contains(fail(r, "chanCreate", G({{"kind", "text"}, {"name", "nope"}})), "Missing permissions"));
}

TEST(botapi_members_bans_and_logs) {
    // sorted by name
    Rig r;
    Json ml = call(r, "memberList", jobj({{"gid", "1"}}));
    CHECK_EQ(ml["total"].asInt(), 6LL);
    CHECK_EQ(ml["rows"].size(), (size_t)6);
    CHECK_EQ(ml["rows"].at(0)["name"].asStr(), "alice");
    Json row;
    for (const Json& x : ml["rows"].arr())
        if (x["id"].asStr() == "22")
            row = x;
    CHECK_EQ(row["display"].asStr(), "Bobby");
    CHECK_EQ(row["roles"].at(0).asStr(), "Member");
    CHECK_EQ(row["timeout"].asStr(), "");
    CHECK_EQ(call(r, "memberList", jobj({{"gid", "1"}, {"q", "bobb"}}))["rows"].size(), (size_t)1);
    CHECK_EQ(call(r, "memberList", jobj({{"gid", "1"}, {"q", "23"}}))["rows"].size(), (size_t)1);
    CHECK_EQ(call(r, "memberList", jobj({{"gid", "1"}, {"limit", 2}}))["rows"].size(), (size_t)2);
    call(r, "act", G({{"kind", "timeout"}, {"uid", "21"}, {"duration", "1h"}}));
    Json after = call(r, "memberList", jobj({{"gid", "1"}, {"q", "alice"}}));
    CHECK(!after["rows"].at(0)["timeout"].asStr().empty());
    r.d.memberReadStatus = 403;
    char k = ' ';
    CHECK(contains(fail(r, "memberList", jobj({{"gid", "1"}}), &k), "Server Members Intent"));
    CHECK_EQ(k, 'U');
    r.d.memberReadStatus = 200;
    CHECK_EQ(call(r, "banList", jobj({{"gid", "1"}})).size(), (size_t)0);
    call(r, "act", G({{"kind", "ban"}, {"uid", "21"}, {"reason", "bad"}}));
    Json bl = call(r, "banList", jobj({{"gid", "1"}}));
    CHECK_EQ(bl.size(), (size_t)1);
    CHECK_EQ(bl.at(0)["id"].asStr(), "21");
    CHECK(contains(bl.at(0)["reason"].asStr(), "bad"));
    Json acts = call(r, "actions", jobj({{"limit", 50}}));
    CHECK(acts["rows"].size() >= 2);
    CHECK_EQ(call(r, "actions", jobj({{"gid", "2"}}))["rows"].size(), (size_t)0);
    call(r, "clearActions");
    CHECK_EQ(call(r, "actions", Json::object())["rows"].size(), (size_t)0);
}

TEST(botapi_database) {
    Rig r;
    r.ready();
    Engine& e = r.E();
    e.dispatch("MESSAGE_CREATE", r.msg("21", "one"));
    e.dispatch("MESSAGE_CREATE", r.msg("22", "two"));
    call(r, "act", G({{"kind", "warn"}, {"uid", "21"}}));
    Json st = call(r, "dbStats", jobj({{"gid", "1"}}));
    CHECK_EQ(st["messages"].asInt(), 2LL);
    CHECK_EQ(st["here"].asInt(), 2LL);
    CHECK_EQ(st["cases"].asInt(), 1LL);
    CHECK(st["archive"].asBool());
    CHECK(st["size"].asInt() >= 0);
    CHECK(!st["file"].asStr().empty());
    // archive off: nothing new is saved
    CHECK(!call(r, "dbArchive", jobj({{"on", false}})).asBool());
    e.dispatch("MESSAGE_CREATE", r.msg("21", "three"));
    CHECK_EQ(call(r, "dbStats", Json::object())["messages"].asInt(), 2LL);
    CHECK(call(r, "dbArchive", jobj({{"on", true}})).asBool());
    CHECK(!call(r, "feed", jobj({{"gid", "1"}}))["rows"].isNull());
    CHECK_EQ(call(r, "dbDeleteOld", jobj({{"days", 30}}))["deleted"].asInt(), 0LL);
    Json old = r.msg("21", "ancient");
    old["timestamp"] = "2020-01-01T00:00:00Z";
    e.dispatch("MESSAGE_CREATE", old);
    CHECK_EQ(call(r, "dbDeleteOld", jobj({{"days", 30}}))["deleted"].asInt(), 1LL);
    CHECK(call(r, "dbVacuum").asBool());
    Json bk = call(r, "dbBackup");
    CHECK(!bk["path"].asStr().empty());
    CHECK(startsWith(bk["path"].asStr(), pathJoin(r.td.path, "backups")));
    CHECK_EQ(call(r, "dbClearServer", jobj({{"gid", "1"}}))["deleted"].asInt(), 2LL);
    CHECK_EQ(call(r, "dbStats", Json::object())["messages"].asInt(), 0LL);
    CHECK(contains(fail(r, "dbClearServer", Json::object()), "Pick a server"));
}

TEST(botapi_profile_and_bot_status) {
    Rig r;
    Json p = call(r, "profile");
    CHECK_EQ(p["id"].asStr(), "900");
    CHECK_EQ(p["name"].asStr(), "RestoreBot");
    CHECK_EQ(p["guilds"].asInt(), 1LL);
    CHECK_EQ(p["app_id"].asStr(), "111222333444555666");
    CHECK_EQ(p["status"].asStr(), "offline");
    CHECK(contains(call(r, "profileSet", jobj({{"username", "Guardian"}}))["text"].asStr(), "name"));
    CHECK_EQ(r.d.botProfile["username"].asStr(), "Guardian");
    CHECK(contains(call(r, "profileSet", jobj({{"description", "I keep watch."}}))["text"].asStr(),
                   "about me"));
    CHECK_EQ(r.d.appProfile["description"].asStr(), "I keep watch.");
    CHECK(contains(fail(r, "profileSet", jobj({{"username", "x"}})), "2 to 32"));
    CHECK(contains(fail(r, "profileSet", jobj({{"username", std::string(40, 'n')}})), "2 to 32"));
    CHECK(contains(
        call(r, "profileSet", jobj({{"avatar", "data:image/png;base64,iVBORw0KGgo="}}))["text"].asStr(),
        "picture"));
    CHECK(r.d.botProfile["avatar"].isStr());
    for (const char* bad :
         {"data:text/html;base64,PGI+", "data:image/png;base64,", "data:image/png;base64,@@@",
          "http://evil/x.png", "data:image/png;base64,abc\" onload=\"x"})
        CHECK(contains(fail(r, "profileSet", jobj({{"avatar", bad}})), "PNG, JPG or GIF"));
    CHECK(contains(call(r, "profileSet", Json::object())["text"].asStr(), "Nothing to change"));
    Json bs = call(r, "botStatus");
    CHECK_EQ(bs["cfg"]["status"].asStr(), "online");
    CHECK(bs["state"].isObj());
    Json set =
        call(r, "setBotStatus", jobj({{"status", "idle"}, {"type", "watching"}, {"text", "the server"}}));
    CHECK(set["ok"].asBool());
    CHECK(!set["live"].asBool());
    CHECK(contains(set["text"].asStr(), "applied when the bot goes online"));
    CHECK_EQ(set["cfg"]["status"].asStr(), "idle");
    CHECK_EQ(r.E().statusPayload()["activities"].at(0)["name"].asStr(), "the server");
    Json junk = call(r, "setBotStatus", jobj({{"status", "weird"}, {"type", "weird"}, {"text", "x"}}));
    CHECK_EQ(junk["cfg"]["status"].asStr(), "online");
    CHECK_EQ(junk["cfg"]["type"].asStr(), "none");
}

TEST(botapi_profile_pictures_banner_and_tags) {
    Rig r;
    // no picture of its own: Discord's standard one
    r.d.files["https://cdn.discordapp.com/embed/avatars/0.png"] = "standard";
    Json p = call(r, "profile");
    CHECK_EQ(p["avatar"].asStr(), "");
    CHECK_EQ(p["avatar_image"].asStr(), base64Encode("standard"));
    CHECK_EQ(p["banner_image"].asStr(), "");
    CHECK_EQ(p["tags"].size(), (size_t)0);
    r.d.botProfile["avatar"] = "aaa";
    r.d.botProfile["banner"] = "bbb";
    r.d.files["https://cdn.discordapp.com/avatars/900/aaa.png?size=256"] = "face";
    r.d.files["https://cdn.discordapp.com/banners/900/bbb.png?size=1024"] = "wide";
    p = call(r, "profile");
    CHECK_EQ(p["avatar_image"].asStr(), base64Encode("face"));
    CHECK_EQ(p["banner_image"].asStr(), base64Encode("wide"));

    const char* png = "data:image/png;base64,iVBORw0KGgo=";
    CHECK(contains(call(r, "profileSet", jobj({{"banner", png}}))["text"].asStr(), "banner"));
    CHECK_EQ(r.d.botProfile["banner"].asStr(), png);
    CHECK_EQ(r.d.botProfile["avatar"].asStr(), "aaa");
    // null takes it off
    CHECK(contains(call(r, "profileSet", jobj({{"banner", Json()}}))["text"].asStr(), "banner"));
    CHECK(r.d.botProfile["banner"].isNull());
    CHECK(contains(fail(r, "profileSet", jobj({{"banner", "http://evil/x.png"}})), "PNG, JPG or GIF"));

    call(r, "profileSet", jobj({{"tags", jarr({" fun ", "", "security"})}}));
    CHECK_EQ(r.d.appProfile["tags"].size(), (size_t)2);
    CHECK_EQ(r.d.appProfile["tags"].at(0).asStr(), "fun");
    CHECK(contains(fail(r, "profileSet", jobj({{"tags", jarr({"a", "b", "c", "d", "e", "f"})}})), "5 tags"));
    // one mistake: nothing at all is sent
    CHECK(
        contains(fail(r, "profileSet", jobj({{"tags", jarr({"this one is far too long"})}, {"avatar", png}})),
                 "20 characters"));
    CHECK_EQ(r.d.botProfile["avatar"].asStr(), "aaa");
}

TEST(botapi_profile_in_one_server) {
    Rig r;
    r.d.addMember("1", "900", "RestoreBot", {});
    Json p = call(r, "profileServer", jobj({{"gid", "1"}}));
    CHECK_EQ(p["nick"].asStr(), "");
    CHECK_EQ(p["avatar_image"].asStr(), "");
    const char* png = "data:image/png;base64,iVBORw0KGgo=";
    CHECK(contains(
        call(r, "profileServerSet", jobj({{"gid", "1"}, {"nick", " Guard "}, {"avatar", png}}))["text"]
            .asStr(),
        "picture, nickname"));
    Json& me = r.d.guilds["1"].members["900"];
    CHECK_EQ(me["nick"].asStr(), "Guard");
    CHECK_EQ(me["avatar"].asStr(), png);
    me["avatar"] = "ccc";
    r.d.files["https://cdn.discordapp.com/guilds/1/users/900/avatars/ccc.png?size=256"] = "here";
    p = call(r, "profileServer", jobj({{"gid", "1"}}));
    CHECK_EQ(p["nick"].asStr(), "Guard");
    CHECK_EQ(p["avatar_image"].asStr(), base64Encode("here"));
    call(r, "profileServerSet", jobj({{"gid", "1"}, {"nick", ""}, {"avatar", Json()}}));
    CHECK(me["nick"].isNull());
    CHECK(me["avatar"].isNull());
    CHECK(contains(fail(r, "profileServerSet", jobj({{"gid", "1"}, {"nick", std::string(33, 'n')}})),
                   "32 characters"));
    CHECK(contains(call(r, "profileServerSet", jobj({{"gid", "1"}}))["text"].asStr(), "Nothing to change"));
}

TEST(botapi_rich_presence) {
    Rig r;
    Json st = call(r, "rich");
    CHECK(!st["cfg"]["enabled"].asBool());
    CHECK(st["problems"].size() >= 1);
    CHECK_EQ(st["presets"].size(), (size_t)5);
    CHECK_EQ(st["types"].size(), (size_t)4);
    CHECK(st["variables"].size() >= 8);
    CHECK_EQ(st["state"]["status"].asStr(), "off");
    Json cfg = st["cfg"];
    cfg["client_id"] = "123456789012345678";
    cfg["interval"] = 3;
    Json sv = call(r, "setRich", jobj({{"cfg", cfg}}));
    CHECK_EQ(sv["cfg"]["interval"].asInt(), 15LL);
    CHECK_EQ(sv["problems"].size(), (size_t)0);
    CHECK_EQ(call(r, "rich")["cfg"]["client_id"].asStr(), "123456789012345678");
    Json bad = cfg;
    bad["client_id"] = "nope";
    CHECK(call(r, "setRich", jobj({{"cfg", bad}}))["problems"].size() >= 1);
    r.ready();
    Json pv = call(r, "richPreview", jobj({{"cfg", cfg}, {"frame", 0}}));
    CHECK_EQ(pv["payload"]["details"].asStr(), "Managing Test Server");
    CHECK(contains(pv["payload"]["state"].asStr(), "RestoreBot"));
    CHECK(call(r, "richPreview", jobj({{"cfg", cfg}, {"frame", 1}}))["payload"]["details"].asStr().size() >
          3);
    // keeps the Application ID
    call(r, "setRich", jobj({{"cfg", cfg}}));
    Json ps = call(r, "richPreset", jobj({{"name", "Private"}}));
    CHECK(ps["privacy"].asBool());
    CHECK_EQ(ps["client_id"].asStr(), "123456789012345678");
    CHECK_EQ(ps["frames"].size(), (size_t)1);
    CHECK(contains(fail(r, "richPreset", jobj({{"name", "nope"}})), "Unknown preset"));
    r.E().presence.stop();
}

TEST(botapi_bots_list_add_use_remove) {
    Rig r;
    Engine& e = r.E();
    CHECK_EQ(call(r, "bots")["bots"].size(), (size_t)0);
    CHECK(contains(fail(r, "botAdd", jobj({{"token", "short"}})), "does not look like a bot token"));
    char k = ' ';
    CHECK(contains(fail(r, "botAdd", jobj({{"token", std::string(60, 'w')}}), &k), "token is wrong"));
    CHECK_EQ(k, 'U');
    Json a = call(r, "botAdd", jobj({{"token", r.d.botToken}, {"name", "Main bot"}}));
    CHECK(a["ok"].asBool());
    CHECK_EQ(a["bots"].size(), (size_t)1);
    CHECK_EQ(a["bots"].at(0)["name"].asStr(), "Main bot");
    CHECK_EQ(a["bots"].at(0)["bot_user"].asStr(), "RestoreBot");
    CHECK(a["bots"].at(0)["active"].asBool());
    // never written in the clear
    std::string raw;
    CHECK(readFile(pathJoin(r.td.path, "bots.json"), raw));
    CHECK(raw.find(r.d.botToken) == std::string::npos);
    CHECK(contains(fail(r, "botAdd", jobj({{"token", r.d.botToken}})), "already in your list"));
    std::string id = a["bots"].at(0)["id"].asStr();
    CHECK_EQ(call(r, "botRename", jobj({{"id", id}, {"name", "Renamed"}}))["bots"].at(0)["name"].asStr(),
             "Renamed");
    CHECK(contains(fail(r, "botRename", jobj({{"id", "zzz"}, {"name", "x"}})), "Bot not found"));
    // a second bot with a different token
    std::string t2 = "SECOND_" + std::string(50, 'q');
    r.d.accessTokens.clear();
    CHECK(contains(fail(r, "botUse", jobj({{"id", "nope"}})), "Bot not found"));
    Json use = call(r, "botUse", jobj({{"id", id}}));
    CHECK(use["ok"].asBool());
    CHECK(use.isObj());
    CHECK(e.gatewayWanted());
    CHECK(waitFor([&] { return r.d.count("WS ") >= 1; }));
    e.stop();
    Json rm = call(r, "botRemove", jobj({{"id", id}}));
    CHECK_EQ(rm["bots"].size(), (size_t)0);
    CHECK_EQ(call(r, "bots")["bots"].size(), (size_t)0);
    (void)t2;
}

TEST(botapi_modules_overview) {
    Rig r;
    Json m = call(r, "modules", Json::object());
    CHECK(!m["online"].asBool());
    CHECK_EQ(m["list"].size(), (size_t)32);
    std::map<std::string, Json> by;
    for (const Json& x : m["list"].arr())
        by[x["id"].asStr()] = x;
    for (const char* id :
         {"moderation",  "modtools",  "cases",     "antiraid", "automod",   "slash",    "modbuttons",
          "database",    "presence",  "music",     "eventlog", "antinuke",  "tickets",  "reports",
          "suggestions", "verify",    "selfroles", "rolekeep", "autoreply", "tags",     "schedule",
          "sticky",      "autoclean", "names",     "watch",    "bulk",      "insights", "staff"}) {
        CHECK(by.count(id));
    }
    CHECK(!by["music"]["on"].asBool());
    CHECK(by["modtools"]["on"].asBool());
    CHECK(!by["slash"]["on"].asBool());
    CHECK(by["database"]["on"].asBool());
    r.ready();
    Json s = call(r, "automod", jobj({{"gid", "1"}}))["settings"];
    s["enabled"] = true;
    call(r, "setAutomod", jobj({{"gid", "1"}, {"settings", s}}));
    call(r, "registerCommands");
    Json m2 = call(r, "modules", jobj({{"gid", "1"}}));
    by.clear();
    for (const Json& x : m2["list"].arr())
        by[x["id"].asStr()] = x;
    CHECK(by["automod"]["on"].asBool());
    CHECK(contains(by["automod"]["note"].asStr(), "needs the bot online"));
    CHECK(by["slash"]["on"].asBool());
    CHECK_EQ(by["slash"]["note"].asStr(), "registered");
    CHECK(contains(fail(r, "modules", jobj({{"gid", "xx"}})), "Pick a server"));
}

TEST(api_many_roles_at_once) {
    Rig r;
    r.ready();
    Json p =
        jobj({{"gid", "1"}, {"channelId", "100"}, {"text", "hi"}, {"roles", jarr({"50", "70", "1", "404"})}});
    call(r, "chatSend", p);
    // @everyone and roles that are gone are left out
    CHECK_EQ(r.sentTo("100").back()["content"].asStr(), "<@&50> <@&70>\nhi");
    call(r, "chatEmbed", jobj({{"gid", "1"}, {"channelId", "100"}, {"title", "t"}, {"roles", jarr({"70"})}}));
    CHECK_EQ(r.sentTo("100").back()["content"].asStr(), "<@&70>");
    Json rows = call(r, "chatHistory", jobj({{"gid", "1"}, {"channelId", "100"}}))["rows"];
    CHECK_EQ(rows.at(0)["content"].asStr(), "@Mod @Member\nhi");
    // giving: Boss is above the bot, the others still arrive
    Json a =
        jobj({{"gid", "1"}, {"uid", "22"}, {"kind", "role"}, {"roles", jarr({"50", "80"})}, {"add", true}});
    std::string said = call(r, "act", a)["text"].asStr();
    CHECK(contains(said, "Gave Mod"));
    CHECK(contains(said, "Boss"));
    CHECK_EQ(r.member("22")["roles"].size(), (size_t)2);
    // joining gives every role on the list; Auto Moderation skips by id
    r.setModcfg(jobj({{"autorole", jobj({{"enabled", true}, {"role", "70, 50"}})}}));
    r.d.addMember("1", "31", "fresh");
    Json m = r.member("31");
    m["guild_id"] = "1";
    r.E().dispatch("GUILD_MEMBER_ADD", m);
    CHECK_EQ(r.member("31")["roles"].size(), (size_t)2);
    r.setAutomod(jobj({{"badwords", "darn"}, {"exempt_roles", "80, 70"}}));
    Json bad = r.post("21", "darn");
    size_t before = r.historySize("100");
    r.E().dispatch("MESSAGE_CREATE", bad);
    CHECK_EQ(r.historySize("100"), before);
}
