// Slash commands, the Mod Buttons panel (buttons + pop-up forms) - driven through Engine::dispatch against
// the fake Discord.
#include "botrig.h"
using namespace vg;
using namespace rig;

static const char* APP = "111222333444555666";
static int g_iid = 0;

static Json memberFor(Rig& r, const std::string& uid) {
    Json m = r.member(uid);
    Json out = jobj({{"user", m["user"]}, {"roles", m["roles"]}, {"joined_at", m["joined_at"]}});
    out["permissions"] =
        std::to_string(r.E().cache.perms("1", jobj({{"user", m["user"]}, {"roles", m["roles"]}}), "100"));
    return out;
}

static Json base(Rig& r, const std::string& uid, int type) {
    return jobj({{"id", "i" + std::to_string(++g_iid)},
                 {"token", "tok" + std::to_string(g_iid)},
                 {"application_id", APP},
                 {"type", type},
                 {"guild_id", "1"},
                 {"channel_id", "100"},
                 {"member", memberFor(r, uid)}});
}

static Json slash(Rig& r, const std::string& uid, const std::string& name,
                  const std::vector<std::pair<std::string, Json>>& opts = {}) {
    Json it = base(r, uid, 2);
    Json o = Json::array();
    for (auto& kv : opts)
        o.push(jobj({{"name", kv.first}, {"value", kv.second}}));
    it["data"] = jobj({{"name", name}, {"options", o}});
    return it;
}

static Json click(Rig& r, const std::string& uid, const std::string& id) {
    Json it = base(r, uid, 3);
    it["data"] = jobj({{"custom_id", id}, {"component_type", 2}});
    return it;
}

static Json submit(Rig& r, const std::string& uid, const std::string& id,
                   const std::vector<std::pair<std::string, std::string>>& fields) {
    Json it = base(r, uid, 5);
    Json rows = Json::array();
    for (auto& kv : fields)
        rows.push(jobj(
            {{"type", 1},
             {"components", jarr({jobj({{"type", 4}, {"custom_id", kv.first}, {"value", kv.second}})})}}));
    it["data"] = jobj({{"custom_id", id}, {"components", rows}});
    return it;
}

/// run one interaction and return what the person saw (the text of the last reply)
static std::string run(Rig& r, const Json& it) {
    {
        std::lock_guard<std::recursive_mutex> l(r.d.mu);
        r.d.replies.clear();
    }
    r.E().dispatch("INTERACTION_CREATE", it);
    std::lock_guard<std::recursive_mutex> l(r.d.mu);
    if (r.d.replies.empty())
        return "<no reply>";
    const Json& last = r.d.replies.back();
    const Json& b = last["body"];
    return last["kind"].asStr() == "callback" ? b["data"]["content"].asStr() : b["content"].asStr();
}

static Json lastBody(Rig& r) {
    std::lock_guard<std::recursive_mutex> l(r.d.mu);
    return r.d.replies.empty() ? Json() : r.d.replies.back()["body"];
}

static Json firstBody(Rig& r) {
    std::lock_guard<std::recursive_mutex> l(r.d.mu);
    return r.d.replies.empty() ? Json() : r.d.replies.front()["body"];
}

/// the first card of the answer, whether it came at once or as an edit of "thinking..."
static Json card(Rig& r) {
    Json b = lastBody(r);
    return b["data"].isObj() ? b["data"]["embeds"].at(0) : b["embeds"].at(0);
}

static Rig& ready(Rig& r) {
    r.ready();
    return r;
}

/// Discord's rule for command and option names: 1-32 chars of a-z 0-9 _ -  (std::regex trips a GCC false
/// positive under -Werror, so it is hand-rolled)
static bool goodName(const std::string& n) {
    if (n.empty() || n.size() > 32)
        return false;
    for (char c : n) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok)
            return false;
    }
    return true;
}

TEST(slash_definitions_are_valid_for_discord) {
    auto defs = interactions::definitions();
    CHECK_EQ(defs.size(), (size_t)67);
    CHECK(defs.size() <= 100);
    std::set<std::string> names;
    for (const Json& d : defs.arr()) {
        // right-click commands: spaces allowed, no description
        std::string n = d["name"].asStr();
        if (d["type"].asInt(1) != 1) {
            CHECK(!n.empty() && n.size() <= 32);
            CHECK(!d.has("description"));
            CHECK(!d.has("options"));
            continue;
        }
        CHECK(goodName(n));
        CHECK(names.insert(n).second);
        CHECK(!d["description"].asStr().empty() && d["description"].asStr().size() <= 100);
        CHECK(!d["dm_permission"].asBool(true));
        bool seenOptional = false;
        CHECK(d["options"].size() <= 25);
        for (const Json& o : d["options"].arr()) {
            CHECK(goodName(o["name"].asStr()));
            CHECK(!o["description"].asStr().empty() && o["description"].asStr().size() <= 100);
            CHECK(o["type"].asInt() >= 3 && o["type"].asInt() <= 8);
            // Discord: required options come first
            if (!o["required"].asBool())
                seenOptional = true;
            else
                CHECK(!seenOptional);
        }
    }
    for (const char* c :
         {"warn",       "warnings", "clearwarns", "note",    "notes",      "timeout",    "untimeout",
          "kick",       "ban",      "tempban",    "softban", "unban",      "nick",       "role",
          "userinfo",   "case",     "purge",      "lock",    "unlock",     "slowmode",   "lockdown",
          "unlockdown", "raidmode", "stats",      "automod", "help",       "reason",     "watch",
          "unwatch",    "modstats", "snipe",      "say",     "vmute",      "vunmute",    "vdeafen",
          "vundeafen",  "vkick",    "vmove",      "massban", "cleanjoins", "serverinfo", "report",
          "suggest",    "tag",      "ticket",     "rebuild", "play",       "queue",      "giveaway",
          "poll",       "rank"})
        CHECK(names.count(c));
    CHECK_EQ(interactions::commands().size() + 2, defs.size());
}

TEST(slash_permissions_and_basic_replies) {
    Rig r;
    ready(r);
    CHECK(contains(run(r, slash(r, "21", "warn", {{"member", "22"}, {"reason", "x"}})),
                   "don't have permission"));
    CHECK_EQ(r.E().store.caseCount("1"), (size_t)0);
    // only the person sees it
    CHECK_EQ(firstBody(r)["data"]["flags"].asInt(), 64LL);
    std::string ok = run(r, slash(r, "11", "warn", {{"member", "21"}, {"reason", "spamming"}}));
    CHECK(contains(ok, "Warned alice"));
    CHECK(contains(ok, "case #1"));
    CHECK_EQ(r.E().store.caseCount("1"), (size_t)1);
    CHECK_EQ(r.E().store.getCase("1", 1)["moderator"].asStr(), "modguy");
    CHECK_EQ(r.E().store.getCase("1", 1)["source"].asStr(), "slash");
    // "thinking..." first: Discord only waits 3 seconds
    CHECK_EQ(firstBody(r)["type"].asInt(), 5LL);
    CHECK_EQ(firstBody(r)["data"]["flags"].asInt(), 64LL);
    CHECK(lastBody(r)["allowed_mentions"]["parse"].isArr());
    // everyone sees what they may use
    {
        run(r, slash(r, "21", "help"));
        std::string h = card(r)["description"].asStr();
        CHECK(contains(h, "/report"));
        CHECK(!contains(h, "/warn`"));
        r.E().modules.save("1", "music", jobj({{"enabled", true}}));
        run(r, slash(r, "10", "help"));
        h = card(r)["description"].asStr();
        CHECK(contains(h, "/warn`"));
        CHECK(contains(h, "/lockdown"));
        // every command is there, and nothing was cut off
        for (const auto& c : interactions::commands())
            CHECK(contains(h, "`/" + std::string(c.name) + "` "));
        CHECK(h.size() < 4096);
        CHECK(!r.lastReply()["body"]["data"].isNull());
    }
    CHECK(contains(run(r, slash(r, "21", "nonsense")), "do not know that command"));
    Json dm = slash(r, "11", "warn", {{"member", "21"}});
    dm.erase("guild_id");
    dm.erase("member");
    CHECK(contains(run(r, dm), "Use this in a server"));
    // friendly error, no crash
    CHECK(contains(run(r, slash(r, "11", "warn", {{"member", "abc"}})), "\xE2\x9D\x8C"));
    // the bot can't act on somebody above its own role
    CHECK(contains(run(r, slash(r, "11", "warn", {{"member", "23"}, {"reason", "x"}})),
                   "My role must be higher"));
    CHECK_EQ(r.E().store.caseCount("1"), (size_t)1);
    // the owner outranks everyone
    CHECK(contains(run(r, slash(r, "10", "timeout", {{"member", "11"}, {"minutes", 5}})),
                   "My role must be higher") == false);
}

TEST(slash_moderation_commands) {
    Rig r;
    ready(r);
    Engine& e = r.E();
    CHECK(contains(
        run(r, slash(r, "11", "timeout", {{"member", "21"}, {"minutes", 15}, {"reason", "calm down"}})),
        "Timed out alice for 15m"));
    CHECK(r.member("21")["communication_disabled_until"].isStr());
    CHECK(contains(run(r, slash(r, "11", "untimeout", {{"member", "21"}})), "Removed the timeout"));
    CHECK(r.member("21")["communication_disabled_until"].isNull());
    CHECK(contains(run(r, slash(r, "11", "timeout", {{"member", "23"}, {"minutes", 5}})),
                   "My role must be higher"));
    CHECK(contains(run(r, slash(r, "11", "timeout", {{"member", "11"}, {"minutes", 5}})), "yourself"));
    CHECK(contains(run(r, slash(r, "11", "kick", {{"member", "22"}, {"reason", "bye"}})), "Kicked"));
    CHECK(r.member("22").isNull());
    CHECK(contains(run(r, slash(r, "11", "ban", {{"member", "21"}, {"reason", "raid"}, {"delete_days", 2}})),
                   "Banned alice"));
    CHECK(r.banned("21"));
    CHECK(contains(run(r, slash(r, "11", "unban", {{"user_id", "<@21>"}})), "Unbanned"));
    CHECK(!r.banned("21"));
    r.d.addMember("1", "30", "carol", {"70"});
    e.ensureGuild("1", true);
    std::string tb =
        run(r, slash(r, "11", "tempban", {{"member", "30"}, {"duration", "2h"}, {"reason", "cool"}}));
    CHECK(contains(tb, "2h"));
    CHECK(r.banned("30"));
    size_t at = tb.find("case #");
    CHECK(at != std::string::npos);
    int caseNo = at == std::string::npos ? 0 : std::atoi(tb.c_str() + at + 6);
    CHECK(e.store.getCase("1", caseNo)["expires"].isStr());
    CHECK_EQ(e.store.getCase("1", caseNo)["action"].asStr(), "tempban");
    CHECK(contains(run(r, slash(r, "11", "tempban", {{"member", "21"}, {"duration", "forever"}})),
                   "like 30m, 12h, 3d or 1w"));
    r.d.addMember("1", "31", "dave", {"70"});
    CHECK(contains(run(r, slash(r, "11", "softban", {{"member", "31"}})), "Softbanned"));
    CHECK(!r.banned("31"));
    r.d.addMember("1", "32", "erin", {"70"});
    CHECK(contains(run(r, slash(r, "11", "nick", {{"member", "32"}, {"nickname", "Erin!"}})), "Erin!"));
    CHECK_EQ(r.member("32")["nick"].asStr(), "Erin!");
    CHECK(contains(run(r, slash(r, "11", "nick", {{"member", "32"}})), "Reset"));
    CHECK(contains(run(r, slash(r, "10", "role", {{"member", "32"}, {"role", "50"}})), "Gave"));
    CHECK(contains(run(r, slash(r, "10", "role", {{"member", "32"}, {"role", "50"}, {"give", false}})),
                   "Took"));
    // /role needs Manage Roles, a mod doesn't have it
    CHECK(contains(run(r, slash(r, "11", "role", {{"member", "32"}, {"role", "50"}})),
                   "don't have permission"));
    // integration roles can't be handed out
    CHECK(contains(run(r, slash(r, "10", "role", {{"member", "32"}, {"role", "90"}})),
                   "managed by an integration"));
    // role above the bot's
    CHECK(contains(run(r, slash(r, "10", "role", {{"member", "32"}, {"role", "80"}})),
                   "My role must be higher than that role"));
}

TEST(slash_notes_warnings_cases_info) {
    Rig r;
    ready(r);
    CHECK(contains(run(r, slash(r, "11", "warnings", {{"member", "21"}})), "no warnings"));
    run(r, slash(r, "11", "warn", {{"member", "21"}, {"reason", "first"}}));
    run(r, slash(r, "11", "warn", {{"member", "21"}, {"reason", "second"}}));
    std::string w = run(r, slash(r, "11", "warnings", {{"member", "21"}}));
    CHECK(contains(w, "2 active"));
    CHECK(contains(w, "#1"));
    CHECK(contains(w, "first"));
    CHECK(contains(w, "second"));
    CHECK(contains(run(r, slash(r, "11", "clearwarns", {{"member", "21"}})), "Forgave 2"));
    std::string w2 = run(r, slash(r, "11", "warnings", {{"member", "21"}}));
    CHECK(contains(w2, "0 active"));
    CHECK(contains(w2, "~~first~~"));
    CHECK(contains(run(r, slash(r, "11", "notes", {{"member", "21"}})), "No notes"));
    CHECK(contains(run(r, slash(r, "11", "note", {{"member", "21"}, {"text", "likes cats"}})), "Note saved"));
    std::string n = run(r, slash(r, "11", "notes", {{"member", "21"}}));
    CHECK(contains(n, "likes cats"));
    CHECK(contains(n, "modguy"));
    run(r, slash(r, "11", "case", {{"number", 1}}));
    Json emb = card(r);
    CHECK_EQ(emb["title"].asStr(), "Case #1 \xC2\xB7 WARN");
    CHECK(hasText(emb, "first"));
    CHECK(hasText(emb, "revoked"));
    CHECK(contains(run(r, slash(r, "11", "case", {{"number", 99}})), "no case #99"));
    run(r, slash(r, "11", "userinfo", {{"member", "21"}}));
    Json ui = card(r);
    CHECK_EQ(ui["title"].asStr(), "alice");
    CHECK(hasText(ui, "2\xC3\x97 warn"));
    CHECK(hasText(ui, "Member"));
    CHECK(hasText(ui, "Account created"));
    CHECK(contains(run(r, slash(r, "21", "userinfo", {{"member", "22"}})), "don't have permission"));
}

TEST(slash_channel_and_server_commands) {
    Rig r;
    ready(r);
    Engine& e = r.E();
    CHECK(contains(run(r, slash(r, "11", "lock")), "don't have permission"));
    CHECK(contains(run(r, slash(r, "10", "lock")), "Locked #general"));
    CHECK_EQ(r.d.guilds["1"].channels[0]["permission_overwrites"].size(), (size_t)1);
    CHECK(contains(run(r, slash(r, "10", "unlock")), "Unlocked #general"));
    CHECK_EQ(r.d.guilds["1"].channels[0]["permission_overwrites"].size(), (size_t)0);
    CHECK(contains(run(r, slash(r, "10", "slowmode", {{"seconds", 12}})), "12s"));
    CHECK_EQ(r.d.guilds["1"].channels[0]["rate_limit_per_user"].asInt(), 12LL);
    // /purge and /lockdown answer later ("thinking...") and then edit the reply
    for (int i = 0; i < 8; i++)
        r.post("21", "m" + std::to_string(i));
    std::string p = run(r, slash(r, "11", "purge", {{"amount", 5}}));
    CHECK(contains(p, "Deleted 5"));
    CHECK_EQ(firstBody(r)["type"].asInt(), 5LL);
    CHECK_EQ(r.historySize("100"), (size_t)3);
    {
        std::lock_guard<std::recursive_mutex> l(r.d.mu);
        CHECK_EQ(r.d.replies.size(), (size_t)2);
        CHECK_EQ(r.d.replies[1]["kind"].asStr(), "edit");
        CHECK_EQ(r.d.replies[1]["token"].asStr(), r.d.replies[0]["token"].asStr());
        CHECK_EQ(r.d.replies[1]["id"].asStr(), APP);
    }
    r.post("900", "bot");
    r.post("21", "human");
    run(r, slash(r, "11", "purge", {{"amount", 10}, {"only_bots", true}}));
    CHECK_EQ(r.historySize("100"), (size_t)4);
    run(r, slash(r, "11", "purge", {{"amount", 10}, {"only_user", "21"}}));
    CHECK_EQ(r.historySize("100"), (size_t)0);
    CHECK(contains(run(r, slash(r, "10", "lockdown")), "Locked 2"));
    CHECK(contains(run(r, slash(r, "10", "unlockdown")), "Unlocked 2"));
    CHECK(contains(run(r, slash(r, "10", "raidmode", {{"enabled", true}, {"minutes", 3}})), "ON for 3"));
    CHECK(e.raid.active("1"));
    CHECK(contains(run(r, slash(r, "10", "raidmode", {{"enabled", false}})), "OFF"));
    CHECK(!e.raid.active("1"));
    CHECK(contains(run(r, slash(r, "10", "automod", {{"enabled", true}})), "ON"));
    CHECK(e.automod.settings("1")["enabled"].asBool());
    CHECK(contains(run(r, slash(r, "10", "automod", {{"enabled", false}})), "OFF"));
    CHECK(!e.automod.settings("1")["enabled"].asBool());
    CHECK(contains(run(r, slash(r, "11", "stats")), ""));
    Json st = card(r);
    CHECK(hasText(st, "Test Server"));
    CHECK(hasText(st, "Members"));
    CHECK(hasText(st, "Auto Moderation"));
    CHECK(contains(run(r, slash(r, "21", "stats")), "don't have permission"));
}

TEST(slash_helper_roles_extend_permissions) {
    Rig r;
    r.d.addRole("1", "95", "Helper", 3, "0");
    r.d.addMember("1", "25", "helper", {"95"});
    r.ready();
    CHECK(contains(run(r, slash(r, "25", "warn", {{"member", "21"}})), "don't have permission"));
    r.E().store.setGs("1", "buttons", jobj({{"roles", "helper, Other"}}));
    CHECK(contains(run(r, slash(r, "25", "warn", {{"member", "21"}, {"reason", "x"}})), "Warned alice"));
    CHECK(contains(run(r, slash(r, "25", "timeout", {{"member", "21"}, {"minutes", 5}})), "Timed out"));
    // server-wide powers never come from helper roles
    CHECK(contains(run(r, slash(r, "25", "lockdown")), "don't have permission"));
    CHECK(contains(run(r, slash(r, "25", "automod", {{"enabled", true}})), "don't have permission"));
    CHECK(contains(run(r, slash(r, "25", "warn", {{"member", "22"}, {"reason", "x"}})), "Warned"));
    // removing people always needs the real Discord permission
    for (const char* c : {"kick", "ban"})
        CHECK(contains(run(r, slash(r, "25", c, {{"member", "22"}})), "don't have permission"));
    // a role ID works as well as a name
    r.E().store.setGs("1", "buttons", jobj({{"roles", "95"}}));
    CHECK(contains(run(r, slash(r, "25", "warn", {{"member", "22"}, {"reason", "x"}})), "Warned"));
}

TEST(slash_api_failures_become_friendly_replies) {
    Rig r;
    ready(r);
    r.d.failContains = "PUT /guilds/1/bans";
    std::string t = run(r, slash(r, "11", "ban", {{"member", "21"}}));
    r.d.failContains.clear();
    // nothing is logged for a ban that did not happen
    CHECK(contains(t, "\xE2\x9D\x8C"));
    CHECK(contains(t, "Missing permissions"));
    CHECK(!r.banned("21"));
    CHECK_EQ(r.E().store.caseCount("1"), (size_t)0);
    r.d.failContains = "PATCH /guilds/1/members";
    CHECK(contains(run(r, slash(r, "11", "timeout", {{"member", "21"}, {"minutes", 5}})),
                   "Missing permissions"));
    r.d.failContains.clear();
    // not a user
    CHECK(contains(run(r, slash(r, "11", "kick", {{"member", "999999999999999999"}})), "\xE2\x9D\x8C"));
    Json bad = slash(r, "11", "warn", {{"member", "21"}});
    bad["guild_id"] = "777";
    std::string g = run(r, bad);
    CHECK(contains(g, "\xE2\x9D\x8C"));
    CHECK(contains(g, "doesn't know that server"));
    // and everything still works afterwards
    CHECK(contains(run(r, slash(r, "11", "warn", {{"member", "21"}, {"reason", "after errors"}})),
                   "Warned alice"));
}

// Mod Buttons
TEST(modbuttons_panel_message_and_modals) {
    Json pm = interactions::panelMessage();
    CHECK_EQ(pm["components"].size(), (size_t)3);
    CHECK_EQ(pm["embeds"].size(), (size_t)1);
    size_t n = 0;
    for (const Json& row : pm["components"].arr()) {
        CHECK_EQ(row["type"].asInt(), 1LL);
        CHECK(row["components"].size() <= 5);
        for (const Json& b : row["components"].arr()) {
            n++;
            CHECK_EQ(b["type"].asInt(), 2LL);
            CHECK(startsWith(b["custom_id"].asStr(), "sh_panel:"));
            CHECK(!b["label"].asStr().empty());
            CHECK(b["custom_id"].asStr().size() <= 100);
        }
    }
    CHECK_EQ(n, (size_t)10);
    for (const char* a : {"timeout", "untimeout", "kick", "ban", "lock", "unlock", "slowmode", "purge"}) {
        Json m = interactions::modalFor(a);
        CHECK_EQ(m["type"].asInt(), 9LL);
        CHECK_EQ(m["data"]["custom_id"].asStr(), std::string("sh_modal:") + a);
        CHECK(m["data"]["title"].asStr().size() <= 45);
        CHECK(m["data"]["components"].size() >= 1 && m["data"]["components"].size() <= 5);
        for (const Json& row : m["data"]["components"].arr()) {
            const Json& c = row["components"].at(0);
            CHECK(c["label"].asStr().size() <= 45);
            CHECK(c["custom_id"].asStr().size() <= 100);
            CHECK(c["max_length"].asInt() <= 4000);
        }
    }
}

TEST(modbuttons_click_opens_form_or_acts) {
    Rig r;
    ready(r);
    Engine& e = r.E();
    run(r, click(r, "11", "sh_panel:ban"));
    Json b = lastBody(r);
    CHECK_EQ(b["type"].asInt(), 9LL);
    CHECK_EQ(b["data"]["custom_id"].asStr(), "sh_modal:ban");
    // a mod may not flip auto-mod (manage server)
    CHECK(contains(run(r, click(r, "21", "sh_panel:ban")), "don't have permission"));
    CHECK(contains(run(r, click(r, "11", "sh_panel:automod")), "don't have permission"));
    CHECK(contains(run(r, click(r, "10", "sh_panel:automod")), "ON"));
    CHECK(e.automod.settings("1")["enabled"].asBool());
    CHECK(contains(run(r, click(r, "10", "sh_panel:automod")), "OFF"));
    CHECK(!e.automod.settings("1")["enabled"].asBool());
    run(r, click(r, "11", "sh_panel:stats"));
    CHECK(hasText(card(r), "Test Server"));
    // not ours: ignored
    CHECK(contains(run(r, click(r, "11", "sh_panel:bogus")), "not available any more"));
    CHECK(contains(run(r, click(r, "11", "other:thing")), "<no reply>"));
    r.d.addRole("1", "95", "Helper", 3, "0");
    r.d.addMember("1", "25", "helper", {"95"});
    e.ensureGuild("1", true);
    e.store.setGs("1", "buttons", jobj({{"roles", "Helper"}}));
    // helper roles: the timeout form, not the kick form
    run(r, click(r, "25", "sh_panel:timeout"));
    CHECK_EQ(lastBody(r)["type"].asInt(), 9LL);
    CHECK(contains(run(r, click(r, "25", "sh_panel:kick")), "don't have permission"));
}

TEST(staff_levels_decide_who_may_do_what) {
    Rig r;
    r.d.addRole("1", "95", "Helper", 3, "0");
    // this role could ban by hand in Discord, the bot still says no
    r.d.addRole("1", "96", "Trial Mod", 4, std::to_string(P::BAN_MEMBERS | P::KICK_MEMBERS));
    r.d.addRole("1", "97", "Senior", 6, "0");
    r.d.addMember("1", "25", "helper", {"95"});
    r.d.addMember("1", "26", "trial", {"96"});
    r.d.addMember("1", "27", "senior", {"97", "95"});
    ready(r);
    Engine& e = r.E();
    e.store.setGs(
        "1", "module.staff",
        jobj({{"enabled", true},
              {"items", jarr({jobj({{"role", "95"}, {"level", "helper"}, {"also", "/slowmode"}}),
                              jobj({{"role", "96"}, {"level", "moderator"}, {"never", "purge, say"}}),
                              jobj({{"role", "97"}, {"level", "senior moderator"}})})}}));
    auto no = [&](const char* uid, const char* cmd, const std::vector<std::pair<std::string, Json>>& o) {
        return contains(run(r, slash(r, uid, cmd, o)), "don't have permission");
    };
    // a helper: warn yes, timeout and ban no, plus the one extra
    CHECK(!no("25", "warn", {{"member", "21"}, {"reason", "x"}}));
    CHECK(no("25", "timeout", {{"member", "21"}, {"minutes", 5}}));
    CHECK(no("25", "ban", {{"member", "21"}}));
    CHECK(!no("25", "slowmode", {{"seconds", 5}}));
    // a moderator: timeout yes, ban no (even with the Discord permission), purge taken away
    CHECK(!no("26", "timeout", {{"member", "21"}, {"minutes", 5}}));
    CHECK(no("26", "ban", {{"member", "21"}}));
    CHECK(no("26", "kick", {{"member", "21"}}));
    CHECK(no("26", "purge", {{"amount", 5}}));
    CHECK(!r.banned("21"));
    // two staff roles: the higher one counts
    CHECK(!no("27", "ban", {{"member", "22"}}));
    CHECK(r.banned("22"));
    CHECK(no("27", "massban", {{"ids", "21"}}));
    CHECK(no("27", "lockdown", {}));
    // Discord permissions alone are not enough any more, the owner always is
    CHECK(no("11", "warn", {{"member", "21"}}));
    CHECK(!no("10", "lockdown", {}));
    // members keep their own commands
    CHECK(!no("21", "serverinfo", {}));
    // the buttons, their forms and right-click ask the same question
    CHECK(contains(run(r, click(r, "26", "sh_panel:ban")), "don't have permission"));
    CHECK(contains(run(r, submit(r, "26", "sh_modal:kick", {{"who", "21"}})), "don't have permission"));
    run(r, click(r, "26", "sh_panel:timeout"));
    CHECK_EQ(lastBody(r)["type"].asInt(), 9LL);
    CHECK(contains(run(r, click(r, "25", "vg:report:timeout:21")), "don't have permission"));
    // the list shows exactly that
    run(r, slash(r, "25", "help"));
    std::string h = card(r).dump();
    CHECK(contains(h, "`/warn`") && contains(h, "`/slowmode`") && contains(h, "staff level: helper"));
    CHECK(!contains(h, "`/ban`") && !contains(h, "`/timeout`"));
    // the window warns about the role that can still ban by hand
    Json leaks = e.invoke("staffInfo", jobj({{"gid", "1"}}))["leaks"];
    CHECK_EQ(leaks.size(), (size_t)1);
    CHECK(contains(leaks.dump(), "Trial Mod") && contains(leaks.dump(), "ban"));
    // switched off: Discord permissions count again
    e.store.setGs("1", "module.staff", jobj({{"enabled", false}}));
    CHECK(!no("11", "warn", {{"member", "21"}, {"reason", "x"}}));
}

TEST(help_message_is_only_for_the_staff_member_who_asked) {
    Rig r;
    r.d.addRole("1", "95", "Helper", 3, "0");
    r.d.addMember("1", "25", "helper", {"95"});
    ready(r);
    Engine& e = r.E();
    e.store.setGs("1", "module.staff",
                  jobj({{"enabled", true}, {"items", jarr({jobj({{"role", "95"}, {"level", "helper"}})})}}));
    // a member gets no answer
    e.dispatch("MESSAGE_CREATE", r.post("21", "!help"));
    CHECK_EQ(r.sentTo("100").size(), (size_t)0);
    size_t before = r.historySize("100");
    e.dispatch("MESSAGE_CREATE", r.post("25", "!HELP "));
    CHECK_EQ(r.sentTo("100").size(), (size_t)1);
    Json m = r.sentTo("100").back();
    CHECK(contains(m.dump(), "vg:help:25"));
    // the commands themselves are not in the open, and the "!help" is gone
    CHECK(!contains(m.dump(), "/warn"));
    CHECK_EQ(r.historySize("100"), before + 1);
    // typing it over and over changes nothing
    e.dispatch("MESSAGE_CREATE", r.post("25", "!help"));
    CHECK_EQ(r.sentTo("100").size(), (size_t)1);
    // somebody else presses it
    CHECK(contains(run(r, click(r, "11", "vg:help:25")), "somebody else"));
    Json c = click(r, "25", "vg:help:25");
    c["message"] = jobj({{"id", m["id"]}});
    run(r, c);
    CHECK_EQ(firstBody(r)["data"]["flags"].asInt(), 64LL);
    CHECK(contains(card(r).dump(), "`/warn`"));
    // the button is gone after that
    for (const Json& x : r.d.messages["100"])
        CHECK(x["id"].asStr() != m["id"].asStr());
}

TEST(modbuttons_forms_do_the_work) {
    Rig r;
    ready(r);
    Engine& e = r.E();
    r.d.addMember("1", "30", "carol", {"70"});
    r.d.addMember("1", "31", "dave", {"70"});
    e.ensureGuild("1", true);
    CHECK(contains(
        run(r, submit(r, "11", "sh_modal:timeout", {{"who", "21"}, {"minutes", "20"}, {"reason", "calm"}})),
        "Timed out alice for 20m"));
    CHECK_EQ(e.store.getCase("1", 1)["source"].asStr(), "buttons");
    CHECK_EQ(e.store.getCase("1", 1)["moderator"].asStr(), "modguy (mod panel)");
    CHECK(contains(run(r, submit(r, "11", "sh_modal:timeout", {{"who", "<@22>"}, {"minutes", "abc"}})),
                   "Minutes must be a number"));
    CHECK(contains(run(r, submit(r, "11", "sh_modal:timeout", {{"who", "<@22>"}, {"minutes", "nan"}})),
                   "Minutes must be a number"));
    CHECK(contains(run(r, submit(r, "11", "sh_modal:timeout", {{"who", "22"}, {"minutes", "0"}})),
                   "Minutes must be a number"));
    CHECK(
        contains(run(r, submit(r, "11", "sh_modal:timeout", {{"who", "22"}, {"minutes", "999999"}})),
                 "Timed out bobby for 28d") ||
        contains(run(r, submit(r, "11", "sh_modal:timeout", {{"who", "22"}, {"minutes", "999999"}})), "28d"));
    // by name
    CHECK(contains(run(r, submit(r, "11", "sh_modal:untimeout", {{"who", "alice"}})), "Removed the timeout"));
    CHECK(contains(run(r, submit(r, "11", "sh_modal:kick", {{"who", "@carol"}, {"reason", "x"}})),
                   "Kicked carol"));
    CHECK(r.member("30").isNull());
    // by nickname
    CHECK(contains(run(r, submit(r, "11", "sh_modal:ban", {{"who", "Bobby"}, {"reason", "x"}})), "Banned"));
    CHECK(r.banned("22"));
    CHECK(contains(run(r, submit(r, "11", "sh_modal:ban", {{"who", "nobody-here"}})), "Member not found"));
    CHECK(contains(run(r, submit(r, "21", "sh_modal:ban", {{"who", "31"}})), "don't have permission"));
    CHECK(!r.banned("31"));
    // empty = this channel
    CHECK(contains(run(r, submit(r, "10", "sh_modal:lock", {{"chan", "#general"}})), "Locked #general"));
    CHECK(contains(run(r, submit(r, "10", "sh_modal:unlock", {{"chan", ""}})), "Unlocked #general"));
    CHECK(contains(run(r, submit(r, "10", "sh_modal:lock", {{"chan", "nope"}})), "Text channel not found"));
    CHECK(contains(run(r, submit(r, "10", "sh_modal:lock", {{"chan", "Voice"}})), "Text channel not found"));
    CHECK(contains(run(r, submit(r, "10", "sh_modal:slowmode", {{"chan", "modlog"}, {"num", "9"}})), "9s"));
    CHECK_EQ(r.d.guilds["1"].channels[1]["rate_limit_per_user"].asInt(), 9LL);
    CHECK(contains(run(r, submit(r, "10", "sh_modal:slowmode", {{"chan", ""}, {"num", "x"}})),
                   "type a number"));
    for (int i = 0; i < 6; i++) {
        r.post("21", "m");
    }
    CHECK(contains(run(r, submit(r, "11", "sh_modal:purge", {{"chan", ""}, {"num", "4"}})), "Deleted 4"));
    CHECK_EQ(r.historySize("100"), (size_t)2);
    CHECK(contains(run(r, submit(r, "11", "sh_modal:purge", {{"chan", ""}, {"num", "99999"}})), "Deleted 2"));
    CHECK(contains(run(r, submit(r, "11", "sh_modal:nonsense", {})), "not available any more"));
}

TEST(slash_v12_commands) {
    Rig r;
    ready(r);
    Engine& e = r.E();
    auto say = [&](const char* uid, const char* name,
                   const std::vector<std::pair<std::string, Json>>& o = {}) {
        return run(r, slash(r, uid, name, o));
    };
    auto mod = [&](const char* id, Json c) {
        c["enabled"] = true;
        e.modules.save("1", id, c);
    };
    // nobody without the right gets anywhere, and every command answers something
    for (const auto& c : interactions::commands()) {
        std::string a = run(r, slash(r, "21", c.name));
        CHECK(a != "<no reply>");
        if (c.perm)
            CHECK(contains(a, "don't have permission"));
    }
    CHECK_EQ(e.store.caseCount("1"), (size_t)0);
    say("11", "warn", {{"member", "21"}, {"reason", "typo"}});
    CHECK(contains(say("11", "reason", {{"number", 1}, {"text", "spamming links"}}), "new reason"));
    CHECK_EQ(e.store.getCase("1", 1)["reason"].asStr(), "spamming links");
    CHECK(contains(say("11", "reason", {{"number", 9}, {"text", "x"}}), "no case #9"));
    CHECK(contains(say("11", "modstats"), "modguy"));
    CHECK(contains(say("11", "watch", {{"member", "21"}, {"reason", "x"}}), "watchlist channel"));
    mod("watch", jobj({{"channel", "101"}}));
    CHECK(contains(say("11", "watch", {{"member", "21"}}), "Now watching"));
    CHECK(contains(say("11", "unwatch", {{"member", "21"}}), "No longer"));
    say("11", "snipe");
    Json m = r.post("21", "oops, wrong chat");
    e.dispatch("MESSAGE_CREATE", m);
    e.dispatch("MESSAGE_DELETE", jobj({{"id", m["id"]}, {"channel_id", "100"}, {"guild_id", "1"}}));
    say("11", "snipe");
    CHECK(hasText(lastBody(r), "oops, wrong chat"));
    // /say can't be used to ping everybody
    say("11", "say", {{"text", "Hello @everyone"}});
    Json s = r.sentTo("100").back();
    CHECK_EQ(s["content"].asStr(), "Hello @everyone");
    CHECK(!hasText(s["allowed_mentions"], "everyone"));
    r.d.inVoice.insert("21");
    CHECK(contains(say("10", "vmute", {{"member", "21"}}), "Muted"));
    CHECK(contains(say("10", "vunmute", {{"member", "21"}}), "Unmuted"));
    CHECK(contains(say("10", "vdeafen", {{"member", "21"}}), "Deafened"));
    CHECK(contains(say("10", "vundeafen", {{"member", "21"}}), "Undeafened"));
    CHECK(contains(say("10", "vmove", {{"member", "21"}, {"channel", "102"}}), "Moved"));
    CHECK(contains(say("10", "vkick", {{"member", "21"}}), "Disconnected"));
    CHECK(contains(say("10", "massban", {{"ids", "22 23"}, {"reason", "raid"}}), "Banned 1 of 2"));
    CHECK(r.banned("22"));
    CHECK(contains(say("10", "cleanjoins", {{"minutes", 5}, {"action", "kick"}}), "Nobody matches"));
    say("21", "serverinfo");
    CHECK(hasText(lastBody(r), "Test Server"));
    CHECK(contains(say("21", "report", {{"member", "11"}, {"reason", "rude"}}), "not switched on"));
    mod("reports", jobj({{"channel", "101"}}));
    CHECK(contains(say("21", "report", {{"member", "11"}, {"reason", "rude"}}), "Thank you"));
    mod("suggestions", jobj({{"channel", "101"}}));
    CHECK(contains(say("21", "suggest", {{"idea", "more cats"}}), "Posted your suggestion"));
    mod("tags", jobj({{"items", jarr({jobj({{"name", "rules"}, {"text", "Be nice."}})})}}));
    say("21", "tag", {{"name", "rules"}});
    CHECK(hasText(lastBody(r), "Be nice.") || hasText(r.sentTo("100").back(), "Be nice."));
    // tickets: opened with the button, more people added, closed with the command
    mod("tickets", jobj({{"staff", "50"}}));
    CHECK(contains(run(r, click(r, "21", "vg:ticket:open")), "Your ticket is open"));
    std::string cid = e.modules.tickets("1").at(0)["channel"].asStr();
    auto in = [&](const char* uid, const std::vector<std::pair<std::string, Json>>& o) {
        Json it = slash(r, uid, "ticket", o);
        it["channel_id"] = cid;
        return run(r, it);
    };
    CHECK(contains(in("11", {{"action", "add"}, {"member", "23"}}), "Added"));
    CHECK(contains(say("11", "ticket", {{"action", "close"}}), "not an open ticket"));
    in("11", {{"action", "close"}});
    CHECK(!e.modules.tickets("1").at(0)["open"].asBool());
    // right-click -> Apps
    Json rep = base(r, "21", 2);
    Json bad = r.post("11", "bad words here");
    rep["data"] = jobj({{"name", "Report message"},
                        {"type", 3},
                        {"target_id", bad["id"]},
                        {"resolved", jobj({{"messages", jobj({})}})}});
    rep["data"]["resolved"]["messages"][bad["id"].asStr()] = bad;
    CHECK(contains(run(r, rep), "Thank you"));
    CHECK(hasText(r.sentTo("101").back(), "bad words here"));
    Json ui = base(r, "11", 2);
    ui["data"] = jobj({{"name", "User info"}, {"type", 2}, {"target_id", "21"}});
    run(r, ui);
    CHECK_EQ(card(r)["title"].asStr(), "alice");
    ui = base(r, "21", 2);
    ui["data"] = jobj({{"name", "User info"}, {"type", 2}, {"target_id", "22"}});
    CHECK(contains(run(r, ui), "don't have permission"));
}
