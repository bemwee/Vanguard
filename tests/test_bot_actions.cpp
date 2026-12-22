// The moderator: warn, timeout, kick, ban, tempban, softban, unban, nick, role, notes, purge, lock, lockdown,
// slowmode, userinfo.
#include "botrig.h"
using namespace vg;
using namespace rig;

TEST(engine_ensure_token_and_guild) {
    Rig r(false, true);
    Engine& e = r.E();
    r.cfg.secretSet("bot_token", "");
    CHECK(contains(errOf([&] { e.ensureToken(); }), "Paste your bot token"));
    r.cfg.secretSet("bot_token", r.d.botToken);
    e.ensureToken();
    CHECK_EQ(e.cache.me()["username"].asStr(), "RestoreBot");
    CHECK_EQ(r.d.count("GET /users/@me"), 1);
    // cached
    e.ensureToken();
    CHECK_EQ(r.d.count("GET /users/@me"), 1);
    CHECK(!e.cache.hasGuild("1"));
    e.ensureGuild("1");
    CHECK(e.cache.hasGuild("1"));
    CHECK_EQ(e.cache.guildName("1"), "Test Server");
    CHECK_EQ(e.cache.channels("1").size(), (size_t)4);
    // the bot's own member was fetched
    CHECK(e.cache.member("1", "900").isObj());
    auto exact = [&](const std::string& line) {
        int n = 0;
        for (auto& l : r.d.log)
            if (l == line)
                n++;
        return n;
    };
    // fresh enough: no second fetch
    int calls = exact("GET /guilds/1");
    e.ensureGuild("1");
    CHECK_EQ(exact("GET /guilds/1"), calls);
    // refresh forces it
    e.ensureGuild("1", true);
    CHECK_EQ(exact("GET /guilds/1"), calls + 1);
    char k = ' ';
    std::string m = errOf([&] { e.ensureGuild("999"); }, &k);
    CHECK_EQ(k, 'A');
    CHECK(contains(m, "Unknown") || contains(m, "not") || !m.empty());
    r.cfg.secretSet("bot_token", "x" + r.d.botToken);
    std::string bad = errOf([&] { e.ensureToken(); }, &k);
    CHECK(k == 'A' || k == 'U');
    CHECK(!bad.empty());
}

TEST(mod_warn_records_case_dm_and_modlog) {
    Rig r;
    r.setModcfg(jobj({{"modlog_channel", "101"}}));
    r.ready();
    Moderator& M = r.E().mod;
    Json out = M.warn(r.act("21", "spamming"));
    CHECK(out["ok"].asBool());
    CHECK_EQ(out["case_no"].asInt(), 1LL);
    CHECK(out["dm"].asBool());
    CHECK(contains(out["text"].asStr(), "Warned alice"));
    CHECK(contains(out["text"].asStr(), "DM sent"));
    auto dms = r.dmsTo("21");
    CHECK_EQ(dms.size(), (size_t)1);
    CHECK(contains(dms[0], "Test Server"));
    CHECK(contains(dms[0], "spamming"));
    Json c = r.E().store.getCase("1", 1);
    CHECK_EQ(c["action"].asStr(), "warn");
    CHECK_EQ(c["user_name"].asStr(), "alice");
    CHECK_EQ(c["moderator"].asStr(), "Panel");
    CHECK_EQ(c["reason"].asStr(), "spamming");
    auto log = r.sentTo("101");
    CHECK_EQ(log.size(), (size_t)1);
    CHECK_EQ(log[0]["embeds"].at(0)["title"].asStr(), "Case #1 \xC2\xB7 WARN");
    CHECK_EQ(r.E().store.recentActions().size(), (size_t)1);
    CHECK(contains(r.E().store.recentActions()[0]["text"].asStr(), "WARN alice"));
    // DM off for this one / DM closed
    Act a = r.act("21", "x");
    a.dm = 0;
    Json o2 = M.warn(a);
    CHECK(!o2["dm"].asBool());
    CHECK_EQ(r.dmsTo("21").size(), (size_t)1);
    CHECK(!contains(o2["text"].asStr(), "DM"));
    r.d.noDm.insert("21");
    Json o3 = M.warn(r.act("21", "y"));
    CHECK(contains(o3["text"].asStr(), "couldn't DM"));
    CHECK(o3["ok"].asBool());
    r.setModcfg(jobj({{"dm_on_action", false}}));
    Json o4 = M.warn(r.act("22", "z"));
    CHECK_EQ(r.dmsTo("22").size(), (size_t)0);
    CHECK(!contains(o4["text"].asStr(), "DM"));
    // bad ids
    char k;
    CHECK(contains(errOf([&] { M.warn(r.act("alice")); }, &k), "long number"));
    CHECK_EQ(k, 'U');
    CHECK(contains(errOf([&] { M.warn(r.act("123456789012345678")); }, &k), "No Discord user"));
    CHECK_EQ(k, 'U');
}

TEST(mod_warn_escalation_steps) {
    Rig r;
    r.setModcfg(jobj(
        {{"escalation", jobj({{"enabled", true},
                              {"steps", jarr({jobj({{"warns", 2}, {"action", "timeout"}, {"minutes", 30}}),
                                              jobj({{"warns", 3}, {"action", "kick"}}),
                                              jobj({{"warns", 4}, {"action", "ban"}})})}})}}));
    r.ready();
    Moderator& M = r.E().mod;
    Json w1 = M.warn(r.act("21", "one"));
    CHECK(w1["escalated"].isNull());
    Json w2 = M.warn(r.act("21", "two"));
    CHECK_EQ(w2["escalated"].asStr(), "timeout");
    CHECK(contains(w2["text"].asStr(), "2 warnings reached"));
    CHECK(r.member("21")["communication_disabled_until"].isStr());
    CHECK(parseIso(r.member("21")["communication_disabled_until"].asStr()) > nowSec() + 25 * 60);
    CHECK_EQ(r.E().store.listCases("1").size(), (size_t)3);
    CHECK_EQ(r.E().store.getCase("1", 3)["action"].asStr(), "timeout");
    CHECK_EQ(r.E().store.getCase("1", 3)["source"].asStr(), "escalation");
    Json w3 = M.warn(r.act("21", "three"));
    CHECK_EQ(w3["escalated"].asStr(), "kick");
    CHECK(r.member("21").isNull());
    Json w4 = M.warn(r.act("21", "four"));
    CHECK_EQ(w4["escalated"].asStr(), "ban");
    CHECK(r.banned("21"));
    // a failing escalation (target above the bot) is reported, not thrown
    Json b1 = M.warn(r.act("23", "a"));
    Json b2 = M.warn(r.act("23", "b"));
    CHECK(b2["escalated"].isNull());
    CHECK(contains(b2["escalation_failed"].asStr(), "My role must be higher"));
    CHECK(contains(b2["text"].asStr(), "failed"));
    (void)b1;
}

TEST(mod_timeout_untimeout_and_limits) {
    Rig r;
    r.ready();
    Moderator& M = r.E().mod;
    Act a = r.act("21", "spam");
    a.seconds = 600;
    Json o = M.timeout(a);
    CHECK(o["ok"].asBool());
    CHECK(contains(o["text"].asStr(), "Timed out alice for 10m"));
    double until = parseIso(r.member("21")["communication_disabled_until"].asStr());
    CHECK(until > nowSec() + 590 && until < nowSec() + 610);
    CHECK_EQ(r.d.auditLast["PATCH /guilds/1/members/21"].asStr(), "Panel: spam");
    CHECK_EQ(r.E().store.getCase("1", 1)["action"].asStr(), "timeout");
    CHECK(r.E().store.getCase("1", 1)["expires"].isStr());
    CHECK(r.E().cache.member("1", "21")["communication_disabled_until"].isStr());
    // clamped to 28 days
    a.seconds = 99999999;
    M.timeout(a);
    CHECK(parseIso(r.member("21")["communication_disabled_until"].asStr()) < nowSec() + 28 * 86400 + 100);
    // at least a second
    a.seconds = 0;
    double before = nowSec();
    M.timeout(a);
    CHECK(parseIso(r.member("21")["communication_disabled_until"].asStr()) > before);
    Json u = M.untimeout(r.act("21", "sorry"));
    CHECK(contains(u["text"].asStr(), "Removed the timeout"));
    CHECK(r.member("21")["communication_disabled_until"].isNull());
    // someone who is not in the server
    r.d.mkUser("555", "ghost");
    char k;
    CHECK(contains(errOf(
                       [&] {
                           Act g = r.act("555");
                           g.seconds = 60;
                           M.timeout(g);
                       },
                       &k),
                   "not in the server"));
    CHECK_EQ(k, 'U');
}

TEST(mod_hierarchy_and_actor_checks) {
    Rig r;
    r.ready();
    Moderator& M = r.E().mod;
    char k;
    Json alice = r.member("21"), modguy = r.member("11");
    Act a = r.act("22", "x");
    a.seconds = 60;
    // same rank
    a.actor = alice;
    CHECK(contains(errOf([&] { M.timeout(a); }, &k), "equal to or higher than yours"));
    CHECK_EQ(k, 'U');
    // a mod outranks a member
    a.actor = modguy;
    CHECK(errOf([&] { M.timeout(a); }).empty());
    Act boss = r.act("23");
    boss.seconds = 60;
    boss.actor = modguy;
    CHECK(contains(errOf([&] { M.timeout(boss); }), "My role must be higher"));
    Act own = r.act("10");
    own.seconds = 60;
    own.actor = modguy;
    CHECK(contains(errOf([&] { M.timeout(own); }), "owner can't be punished"));
    Act me = r.act("900");
    me.seconds = 60;
    CHECK(contains(errOf([&] { M.timeout(me); }), "myself"));
    Act self = r.act("11");
    self.seconds = 60;
    self.actor = modguy;
    CHECK(contains(errOf([&] { M.timeout(self); }), "yourself"));
    Act ownerActs = r.act("22");
    ownerActs.seconds = 60;
    ownerActs.actor = r.member("10");
    CHECK(errOf([&] { M.timeout(ownerActs); }).empty());
    CHECK(contains(errOf([&] { M.kick(boss); }), "My role must be higher"));
    CHECK(contains(errOf([&] { M.ban(boss); }), "My role must be higher"));
    CHECK(contains(errOf([&] { M.softban(boss); }), "My role must be higher"));
    CHECK(r.member("23").isObj());
    CHECK(!r.banned("23"));
    Act nk = r.act("23");
    CHECK(contains(errOf([&] { M.nick(nk, "x"); }), "My role must be higher"));
}

TEST(mod_kick_ban_softban_unban) {
    Rig r;
    r.ready();
    Moderator& M = r.E().mod;
    Json k = M.kick(r.act("21", "rude"));
    CHECK(contains(k["text"].asStr(), "Kicked alice"));
    CHECK(r.member("21").isNull());
    CHECK_EQ(r.E().store.getCase("1", 1)["action"].asStr(), "kick");
    CHECK_EQ(r.d.auditLast["DELETE /guilds/1/members/21"].asStr(), "Panel: rude");
    auto dm = r.dmsTo("21");
    CHECK_EQ(dm.size(), (size_t)1);
    CHECK(contains(dm[0], "kicked"));
    Act ba = r.act("22", "raid");
    ba.deleteDays = 3;
    Json b = M.ban(ba);
    CHECK(contains(b["text"].asStr(), "Banned bobby") || contains(b["text"].asStr(), "Banned bob"));
    CHECK(r.banned("22"));
    CHECK(r.member("22").isNull());
    CHECK_EQ(r.d.auditLast["PUT /guilds/1/bans/22"].asStr(), "Panel: raid");
    CHECK(contains(r.dmsTo("22")[0], "banned"));
    Json ub = M.unban(r.act("22", "appeal"));
    CHECK(contains(ub["text"].asStr(), "Unbanned"));
    CHECK(!r.banned("22"));
    CHECK_EQ(r.E().store.getCase("1", 3)["action"].asStr(), "unban");
    // not banned any more: Discord says no
    char kind;
    CHECK(!errOf([&] { M.unban(r.act("22")); }, &kind).empty());
    CHECK_EQ(kind, 'A');
    CHECK(contains(errOf([&] { M.unban(r.act("abc")); }, &kind), "long number"));
    CHECK_EQ(kind, 'U');
    Json s = M.softban(r.act("11", "x"));
    (void)s;
}

TEST(mod_softban_and_tempban) {
    Rig r;
    r.ready();
    Moderator& M = r.E().mod;
    r.d.log.clear();
    Json sb = M.softban(r.act("21", "clean up"));
    CHECK(contains(sb["text"].asStr(), "Softbanned"));
    CHECK(!r.banned("21"));
    CHECK(r.member("21").isNull());
    CHECK(r.d.saw("PUT /guilds/1/bans/21"));
    CHECK(r.d.saw("DELETE /guilds/1/bans/21"));
    CHECK_EQ(r.E().store.getCase("1", 1)["action"].asStr(), "softban");
    r.d.guilds["1"].bans["22"] = "x";
    r.d.mkUser("22", "bob");
    char k;
    CHECK(contains(errOf([&] { M.softban(r.act("22")); }, &k), "already banned"));
    CHECK_EQ(k, 'U');
    // tempban: clamped to at least a minute, records an expiry, a later ban/tempban closes the older one
    r.d.guilds["1"].bans.clear();
    Act t = r.act("22", "cool off");
    t.seconds = 5;
    Json tb = M.tempban(t);
    CHECK(contains(tb["text"].asStr(), "unbanned automatically"));
    CHECK(r.banned("22"));
    Json tc = r.E().store.getCase("1", tb["case_no"].asInt());
    CHECK_EQ(tc["action"].asStr(), "tempban");
    double ex = parseIso(tc["expires"].asStr());
    CHECK(ex > nowSec() + 50 && ex < nowSec() + 70);
    CHECK_EQ(tc["active"].asInt(), 1LL);
    CHECK(contains(r.d.auditLast["PUT /guilds/1/bans/22"].asStr(), "temporary"));
    // the temporary ban no longer counts
    M.ban(r.act("22", "permanent"));
    CHECK_EQ(r.E().store.getCase("1", tb["case_no"].asInt())["active"].asInt(), 0LL);
}

TEST(engine_tick_lifts_due_tempbans) {
    Rig r;
    r.ready();
    Engine& e = r.E();
    CaseInput c;
    c.userId = "22";
    c.userName = "bob";
    c.action = "tempban";
    c.moderator = "x";
    c.expires = isoUtc(nowSec() - 30);
    Json c1 = e.store.addCase("1", c);
    // already unbanned by someone else
    c.userId = "21";
    c.userName = "alice";
    Json c2 = e.store.addCase("1", c);
    c.userId = "23";
    c.expires = isoUtc(nowSec() + 3600);
    Json c3 = e.store.addCase("1", c);
    r.d.guilds["1"].bans["22"] = "tempban";
    r.d.guilds["1"].members.erase("22");
    e.tick();
    CHECK(!r.banned("22"));
    CHECK_EQ(e.store.getCase("1", c1["case_no"].asInt())["active"].asInt(), 0LL);
    CHECK_EQ(e.store.getCase("1", c2["case_no"].asInt())["active"].asInt(), 0LL);
    CHECK_EQ(e.store.getCase("1", c3["case_no"].asInt())["active"].asInt(), 1LL);
    bool sawUnbanCase = false;
    for (auto& x : e.store.listCases("1"))
        if (x["action"].asStr() == "unban" && x["moderator"].asStr() == "\xE2\x8F\xB1 Auto")
            sawUnbanCase = true;
    CHECK(sawUnbanCase);
    // nothing left to do
    int unbans = r.d.count("DELETE /guilds/1/bans/22");
    e.tick();
    CHECK_EQ(r.d.count("DELETE /guilds/1/bans/22"), unbans);
}

TEST(mod_nick_role_notes_clearwarns) {
    Rig r;
    r.ready();
    Moderator& M = r.E().mod;
    char k;
    Json n = M.nick(r.act("21"), "  Cool Alice  ");
    CHECK(contains(n["text"].asStr(), "Cool Alice"));
    CHECK_EQ(r.member("21")["nick"].asStr(), "Cool Alice");
    CHECK_EQ(r.E().cache.member("1", "21")["nick"].asStr(), "Cool Alice");
    Json n2 = M.nick(r.act("21"), "");
    CHECK(contains(n2["text"].asStr(), "Reset"));
    CHECK(r.member("21")["nick"].isNull());
    M.nick(r.act("21"), std::string(60, 'x'));
    CHECK(r.member("21")["nick"].asStr().size() <= 32);
    Json g = M.role(r.act("21"), "Mod", true);
    CHECK(contains(g["text"].asStr(), "Gave"));
    bool has = false;
    Json m21 = r.member("21");
    for (auto& x : m21["roles"].arr())
        if (x.asStr() == "50")
            has = true;
    CHECK(has);
    CHECK_EQ(r.E().cache.member("1", "21")["roles"].size(), (size_t)2);
    Json t = M.role(r.act("21"), "<@&50>", false);
    CHECK(contains(t["text"].asStr(), "Took"));
    CHECK_EQ(r.member("21")["roles"].size(), (size_t)1);
    CHECK_EQ(r.E().cache.member("1", "21")["roles"].size(), (size_t)1);
    CHECK(contains(errOf([&] { M.role(r.act("21"), "Boss", true); }, &k),
                   "My role must be higher than that role"));
    CHECK_EQ(k, 'U');
    CHECK(contains(errOf([&] { M.role(r.act("21"), "Managed", true); }), "managed by an integration"));
    CHECK(contains(errOf([&] { M.role(r.act("21"), "1", true); }), "@everyone"));
    CHECK(contains(errOf([&] { M.role(r.act("21"), "Nonexistent", true); }), "No role called"));
    Act lowActor = r.act("22");
    lowActor.actor = r.member("21");
    CHECK(contains(errOf([&] { M.role(lowActor, "Mod", true); }), "equal to or higher than your own"));
    Act owner = r.act("22");
    owner.actor = r.member("10");
    CHECK(errOf([&] { M.role(owner, "Mod", true); }).empty());
    Json nt = M.addNote("1", "21", "alice", "  watch this one  ", "Panel");
    CHECK(nt["ok"].asBool());
    CHECK_EQ(r.E().store.listNotes("1", "21")[0]["note"].asStr(), "watch this one");
    CHECK(contains(errOf([&] { M.addNote("1", "21", "alice", "   ", "Panel"); }), "Type the note"));
    M.warn(r.act("21", "a"));
    M.warn(r.act("21", "b"));
    Json cw = M.clearWarns("1", "21", "Panel");
    CHECK_EQ(cw["cleared"].asInt(), 2LL);
    CHECK(contains(cw["text"].asStr(), "Forgave 2"));
    CHECK(contains(M.clearWarns("1", "21", "Panel")["text"].asStr(), "no active"));
}

TEST(mod_purge_modes_and_ages) {
    Rig r;
    r.ready();
    Moderator& M = r.E().mod;
    Moderator::PurgeArgs p;
    p.gid = "1";
    p.channelId = "100";
    for (int i = 0; i < 30; i++)
        r.post("21", i == 7 ? "needle in here" : "hello " + std::to_string(i));
    for (int i = 0; i < 5; i++)
        r.post("900", "beep");
    CHECK_EQ(r.historySize("100"), (size_t)35);
    p.limit = 10;
    Json o = M.purge(p);
    CHECK_EQ(o["deleted"].asInt(), 10LL);
    CHECK_EQ(r.historySize("100"), (size_t)25);
    CHECK(contains(o["text"].asStr(), "Deleted 10"));
    CHECK_EQ(r.d.count("POST /channels/100/messages/bulk-delete"), 1);
    // the newest 10 were the bots' 5 + 5 alice; bots already gone? (5 bots were newest)
    p.mode = "bots only";
    p.limit = 100;
    CHECK_EQ(M.purge(p)["deleted"].asInt(), 0LL);
    CHECK_EQ(r.historySize("100"), (size_t)25);
    p.mode = "from a user";
    p.userId = "21";
    p.limit = 100;
    CHECK_EQ(M.purge(p)["deleted"].asInt(), 25LL);
    CHECK_EQ(r.historySize("100"), (size_t)0);
    for (int i = 0; i < 10; i++) {
        r.post("21", i == 4 ? "the NEEDLE" : "x");
    }
    r.post("900", "bot says hi");
    p.mode = "containing text";
    p.text = "needle";
    p.userId = "";
    CHECK_EQ(M.purge(p)["deleted"].asInt(), 1LL);
    p.mode = "humans only";
    p.text = "";
    CHECK_EQ(M.purge(p)["deleted"].asInt(), 9LL);
    CHECK_EQ(r.historySize("100"), (size_t)1);
    p.mode = "all";
    CHECK_EQ(M.purge(p)["deleted"].asInt(), 1LL);
    // pinned messages stay; old messages go one by one and the rest is skipped
    Json pin = r.post("21", "pinned");
    {
        std::lock_guard<std::recursive_mutex> l(r.d.mu);
        r.d.messages["100"].back()["pinned"] = true;
    }
    for (int i = 0; i < 28; i++) {
        Json m = r.msg("21", "old", "100", snow(20 * 86400.0 + i));
        std::lock_guard<std::recursive_mutex> l(r.d.mu);
        r.d.messages["100"].insert(r.d.messages["100"].begin(), m);
    }
    r.post("21", "fresh");
    p.limit = 100;
    Json mix = M.purge(p);
    CHECK_EQ(mix["deleted"].asInt(), 26LL);
    CHECK_EQ(mix["skipped"].asInt(), 3LL);
    CHECK(contains(mix["text"].asStr(), "older than 14 days"));
    // pinned + 3 skipped old
    CHECK_EQ(r.historySize("100"), (size_t)4);
    (void)pin;
}

TEST(mod_purge_pages_and_errors) {
    Rig r;
    r.ready();
    Moderator& M = r.E().mod;
    for (int i = 0; i < 230; i++)
        r.post("21", "m" + std::to_string(i));
    Moderator::PurgeArgs p;
    p.gid = "1";
    p.channelId = "100";
    p.limit = 1000;
    Json o = M.purge(p);
    CHECK_EQ(o["deleted"].asInt(), 230LL);
    CHECK_EQ(o["checked"].asInt(), 230LL);
    CHECK_EQ(r.historySize("100"), (size_t)0);
    CHECK_EQ(r.d.count("POST /channels/100/messages/bulk-delete"), 3);
    char k;
    p.channelId = "9";
    CHECK(contains(errOf([&] { M.purge(p); }, &k), "Pick a text channel"));
    CHECK_EQ(k, 'U');
    p.channelId = "100";
    p.mode = "weird";
    CHECK(contains(errOf([&] { M.purge(p); }), "Unknown purge mode"));
    p.mode = "from a user";
    CHECK(contains(errOf([&] { M.purge(p); }), "user ID"));
    p.mode = "containing text";
    CHECK(contains(errOf([&] { M.purge(p); }), "text to look for"));
    // a lone message is deleted directly
    p.mode = "all";
    r.post("21", "one");
    Json single = M.purge(p);
    CHECK_EQ(single["deleted"].asInt(), 1LL);
    CHECK_EQ(r.d.count("DELETE /channels/100/messages/"), 1);
}

TEST(mod_lock_unlock_slowmode) {
    Rig r;
    r.ready();
    Moderator& M = r.E().mod;
    char k;
    Json l = M.lockChannel("1", "100", true, "Panel");
    CHECK(contains(l["text"].asStr(), "Locked #general"));
    Json ow = r.d.guilds["1"].channels[0]["permission_overwrites"];
    CHECK_EQ(ow.size(), (size_t)1);
    CHECK_EQ(ow.at(0)["id"].asStr(), "1");
    CHECK_EQ(permBits(ow.at(0)["deny"]) & P::SEND_MESSAGES, (uint64_t)P::SEND_MESSAGES);
    CHECK_EQ(r.E().cache.channel("1", "100")["permission_overwrites"].size(), (size_t)1);
    int before = r.d.count("DELETE /channels/100/permissions/1");
    M.lockChannel("1", "100", false, "Panel");
    CHECK_EQ(r.d.count("DELETE /channels/100/permissions/1"), before + 1);
    CHECK_EQ(r.E().cache.channel("1", "100")["permission_overwrites"].size(), (size_t)0);
    CHECK(contains(errOf([&] { M.lockChannel("1", "102", true, "Panel"); }, &k), "Pick a text channel"));
    CHECK_EQ(k, 'U');
    CHECK(contains(errOf([&] { M.lockChannel("1", "999", true, "Panel"); }), "Pick a text channel"));
    // unlocking keeps other overwrite bits (view channel) instead of deleting them
    r.d.guilds["1"].channels[1]["permission_overwrites"] =
        jarr({jobj({{"id", "1"},
                    {"type", 0},
                    {"allow", "0"},
                    {"deny", std::to_string(P::VIEW_CHANNEL | P::SEND_MESSAGES)}})});
    r.E().ensureGuild("1", true);
    M.lockChannel("1", "101", false, "Panel");
    Json o2 = r.d.guilds["1"].channels[1]["permission_overwrites"];
    CHECK_EQ(o2.size(), (size_t)1);
    CHECK_EQ(permBits(o2.at(0)["deny"]), (uint64_t)P::VIEW_CHANNEL);
    Json s = M.slowmode("1", "100", 30, "Panel");
    CHECK(contains(s["text"].asStr(), "30s"));
    CHECK_EQ(r.d.guilds["1"].channels[0]["rate_limit_per_user"].asInt(), 30LL);
    CHECK_EQ(r.E().cache.channel("1", "100")["rate_limit_per_user"].asInt(), 30LL);
    M.slowmode("1", "100", 99999, "Panel");
    CHECK_EQ(r.d.guilds["1"].channels[0]["rate_limit_per_user"].asInt(), 21600LL);
    CHECK(contains(M.slowmode("1", "100", 0, "Panel")["text"].asStr(), "off"));
    CHECK(contains(errOf([&] { M.slowmode("1", "102", 5, "Panel"); }), "Pick a text channel"));
    Json all = M.slowmodeAll("1", 7, "Panel");
    CHECK_EQ(all["count"].asInt(), 2LL);
    CHECK_EQ(r.d.guilds["1"].channels[1]["rate_limit_per_user"].asInt(), 7LL);
    CHECK(r.d.guilds["1"].channels[2]["rate_limit_per_user"].isNull());
}

TEST(mod_lockdown_remembers_and_restores) {
    // #modlog explicitly allows sending
    Rig r(false, true);
    r.d.guilds["1"].channels[1]["permission_overwrites"] =
        jarr({jobj({{"id", "1"}, {"type", 0}, {"allow", std::to_string(P::SEND_MESSAGES)}, {"deny", "0"}})});
    r.ready();
    Moderator& M = r.E().mod;
    char k;
    Json l = M.lockdown("1", true, "Panel");
    CHECK_EQ(l["count"].asInt(), 2LL);
    CHECK(contains(l["text"].asStr(), "Locked 2"));
    for (int i = 0; i < 2; i++) {
        Json ow = r.d.guilds["1"].channels[(size_t)i]["permission_overwrites"];
        CHECK_EQ(ow.size(), (size_t)1);
        CHECK((permBits(ow.at(0)["deny"]) & P::SEND_MESSAGES) != 0);
        CHECK_EQ(permBits(ow.at(0)["allow"]) & P::SEND_MESSAGES, 0ULL);
    }
    // twice must not forget the original state
    M.lockdown("1", true, "Panel");
    Json u = M.lockdown("1", false, "Panel");
    CHECK_EQ(u["count"].asInt(), 2LL);
    // #general was neutral before -> back to neutral
    CHECK_EQ(r.d.guilds["1"].channels[0]["permission_overwrites"].size(), (size_t)0);
    // #modlog got its explicit allow back
    Json ow2 = r.d.guilds["1"].channels[1]["permission_overwrites"];
    CHECK_EQ(ow2.size(), (size_t)1);
    CHECK_EQ(permBits(ow2.at(0)["allow"]) & P::SEND_MESSAGES, (uint64_t)P::SEND_MESSAGES);
    // with no memory (e.g. after a restart) only channels that are locked get opened
    r.E().raid.lockPrev("1").clear();
    M.lockChannel("1", "100", true, "Panel");
    Json u2 = M.lockdown("1", false, "Panel");
    CHECK_EQ(u2["count"].asInt(), 1LL);
    CHECK(contains(errOf([&] { M.lockdown("99", true, "Panel"); }, &k), "not in that server"));
    CHECK_EQ(k, 'U');
}

TEST(mod_user_info) {
    Rig r;
    r.ready();
    Moderator& M = r.E().mod;
    M.warn(r.act("21", "a"));
    M.warn(r.act("21", "b"));
    M.addNote("1", "21", "alice", "note", "Panel");
    Json i = M.userInfo("1", "21");
    CHECK_EQ(i["name"].asStr(), "alice");
    CHECK(i["in_server"].asBool());
    CHECK_EQ(i["history"]["warn"].asInt(), 2LL);
    CHECK_EQ(i["active_warns"].asInt(), 2LL);
    CHECK_EQ(i["roles"].size(), (size_t)1);
    CHECK_EQ(i["roles"].at(0).asStr(), "Member");
    CHECK_EQ(i["notes"].size(), (size_t)1);
    CHECK(!i["banned"].asBool());
    CHECK_EQ(i["joined"].asStr(), "2024-01-02");
    CHECK(i["timeout"].isNull());
    Act t = r.act("21");
    t.seconds = 600;
    M.timeout(t);
    CHECK(M.userInfo("1", "21")["timeout"].isStr());
    M.ban(r.act("22", "x"));
    Json bi = M.userInfo("1", "22");
    CHECK(!bi["in_server"].asBool());
    CHECK(bi["banned"].asBool());
    CHECK_EQ(bi["history"]["ban"].asInt(), 1LL);
    CHECK(bi["nick"].isNull());
    CHECK_EQ(M.userInfo("1", "11")["nick"].isNull(), true);
}
