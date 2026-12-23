// Auto moderation, anti-raid, welcome / leave / auto-role.
#include "botrig.h"
using namespace vg;
using namespace rig;

static bool deleted(Rig& r, const Json& m) {
    std::lock_guard<std::recursive_mutex> l(r.d.mu);
    for (auto& x : r.d.messages[m["channel_id"].asStr()])
        if (x["id"].asStr() == m["id"].asStr())
            return false;
    return true;
}

/// post a message as `uid`, push it through the engine, say whether it was deleted
static bool send(Rig& r, const std::string& uid, const std::string& text, const std::string& cid = "100") {
    Json m = r.post(uid, text, cid);
    r.E().dispatch("MESSAGE_CREATE", m);
    return deleted(r, m);
}

TEST(automod_off_does_nothing_and_bots_are_ignored) {
    // not enabled yet
    Rig r;
    r.ready();
    CHECK(!send(r, "21", "join discord.gg/abcdef"));
    // bots are never checked
    r.setAutomod(jobj({{"badwords", "darn"}}));
    CHECK(send(r, "21", "darn"));
    CHECK(!send(r, "900", "darn"));
    // direct messages are not our business
    Json dm = r.msg("21", "hi");
    dm.erase("guild_id");
    r.E().dispatch("MESSAGE_CREATE", dm);
}

TEST(automod_badwords_whole_words_leet_and_phrases) {
    Rig r;
    r.ready();
    r.setAutomod(jobj({{"badwords", "Darn, heck yes\nfudge"}, {"spam_on", false}, {"dupes_on", false}}));
    CHECK(send(r, "21", "oh DARN it"));
    CHECK(send(r, "21", "d4rn"));
    CHECK(send(r, "21", "what the fudge!"));
    CHECK(send(r, "21", "well heck yes"));
    CHECK(send(r, "21", "$p@m fudge"));
    // whole words only; phrases need all words
    CHECK(!send(r, "21", "darnation"));
    CHECK(!send(r, "21", "hello there"));
    CHECK(!send(r, "21", "heck no"));
    auto cases = r.E().store.listCases("1");
    (void)cases;
    CHECK(r.E().store.recentActions().size() >= 5);
    CHECK(contains(r.E().store.recentActions()[0]["text"].asStr(), "Bad word"));
}

TEST(automod_invites_links_mentions_caps) {
    // @everyone may not ping everyone
    Rig r;
    r.ready();
    r.d.guilds["1"].roles[0]["permissions"] = std::to_string(1071698660929ULL & ~(1ULL << 17));
    r.E().ensureGuild("1", true);
    r.setAutomod(jobj({{"badwords_on", false},
                       {"links_on", true},
                       {"links_allow", "tenor.com, example.org"},
                       {"caps_on", true},
                       {"caps_pct", 70},
                       {"mentions_max", 3},
                       {"spam_on", false},
                       {"dupes_on", false}}));
    CHECK(send(r, "21", "come to discord.gg/abc123"));
    CHECK(send(r, "21", "https://discord.com/invite/xyz"));
    CHECK(!send(r, "21", "discord.gg/ is a thing"));
    CHECK(send(r, "21", "look http://evil.example.net/x"));
    CHECK(!send(r, "21", "gif https://tenor.com/view/x"));
    CHECK(!send(r, "21", "https://media.tenor.com/a.gif"));
    CHECK(!send(r, "21", "https://www.example.org/page?q=1"));
    // look-alike hosts are not allowed
    CHECK(send(r, "21", "https://tenor.com.evil.io/x"));
    CHECK(send(r, "21", "https://user@evil.io/x"));
    CHECK(!send(r, "21", "see https://cdn.discordapp.com/attachments/1/2/a.png"));
    Json m3 = r.post("21", "hey");
    m3["mentions"] = jarr({jobj({{"id", "1"}}), jobj({{"id", "2"}}), jobj({{"id", "3"}})});
    r.E().dispatch("MESSAGE_CREATE", m3);
    CHECK(deleted(r, m3));
    // the same person twice counts once
    Json m2 = r.post("21", "hey");
    m2["mentions"] = jarr({jobj({{"id", "1"}}), jobj({{"id", "1"}}), jobj({{"id", "2"}})});
    r.E().dispatch("MESSAGE_CREATE", m2);
    CHECK(!deleted(r, m2));
    // roles count too
    Json mr = r.post("21", "hey");
    mr["mentions"] = jarr({jobj({{"id", "1"}}), jobj({{"id", "2"}})});
    mr["mention_roles"] = jarr({"70"});
    r.E().dispatch("MESSAGE_CREATE", mr);
    CHECK(deleted(r, mr));
    // a mod is exempt (manage messages)
    CHECK(send(r, "21", "hello @everyone"));
    CHECK(send(r, "21", "@here look"));
    CHECK(!send(r, "11", "hello @everyone"));
    CHECK(send(r, "21", "THIS IS REALLY LOUD TEXT"));
    CHECK(!send(r, "21", "OK FINE"));
    CHECK(!send(r, "21", "This Is Normal text here ok"));
    CHECK(!send(r, "21", "1234567890 !!!!!!"));
    CHECK(send(r, "21", "ÀÉÎÕÜ ÀÉÎÕÜ loud"));
}

TEST(automod_spam) {
    Rig r;
    r.ready();
    r.setAutomod(jobj({{"badwords_on", false},
                       {"invites_on", false},
                       {"dupes_on", false},
                       {"spam_count", 4},
                       {"spam_seconds", 30},
                       {"timeout_after", 0}}));
    // 4 messages in 30 s
    CHECK(!send(r, "21", "one"));
    CHECK(!send(r, "21", "two"));
    CHECK(!send(r, "21", "three"));
    CHECK(send(r, "21", "four"));
    // counter reset after a hit
    CHECK(!send(r, "21", "five"));
    // other people have their own count
    CHECK(!send(r, "22", "a"));
    CHECK(!send(r, "22", "b"));
}

TEST(automod_duplicates) {
    Rig r;
    r.ready();
    r.setAutomod(jobj({{"badwords_on", false},
                       {"invites_on", false},
                       {"spam_on", false},
                       {"dupes_count", 3},
                       {"timeout_after", 0}}));
    // the third equal message (ignoring case / spaces)
    CHECK(!send(r, "22", "same"));
    CHECK(!send(r, "22", "same"));
    CHECK(send(r, "22", "Same "));
    // counting starts over after a hit
    CHECK(!send(r, "22", "same"));
    // blank messages never count as duplicates
    CHECK(!send(r, "22", "   "));
    CHECK(!send(r, "22", "   "));
    CHECK(!send(r, "22", "   "));
}

TEST(automod_exemptions) {
    Rig r;
    r.ready();
    r.setAutomod(
        jobj({{"badwords", "darn"}, {"spam_on", false}, {"dupes_on", false}, {"exempt_roles", "Member"}}));
    // alice and bob have the exempt role
    CHECK(!send(r, "21", "darn"));
    CHECK(!send(r, "22", "darn"));
    r.setAutomod(
        jobj({{"badwords", "darn"}, {"spam_on", false}, {"dupes_on", false}, {"exempt_roles", "boss, vip"}}));
    // boss role, mod (manage messages), owner
    CHECK(send(r, "21", "darn"));
    CHECK(!send(r, "23", "darn"));
    CHECK(!send(r, "11", "darn"));
    CHECK(!send(r, "10", "darn"));
    r.setAutomod(
        jobj({{"badwords", "darn"}, {"spam_on", false}, {"dupes_on", false}, {"ignore_mods", false}}));
    CHECK(send(r, "11", "darn"));
    r.setAutomod(jobj({{"badwords", "darn"},
                       {"spam_on", false},
                       {"dupes_on", false},
                       {"exempt_channels", "#modlog, other"}}));
    CHECK(!send(r, "21", "darn", "101"));
    CHECK(send(r, "21", "darn", "100"));
}

TEST(automod_strikes_escalation_and_dm) {
    Rig r;
    r.ready();
    r.setAutomod(jobj({{"badwords", "darn"},
                       {"spam_on", false},
                       {"dupes_on", false},
                       {"timeout_after", 2},
                       {"timeout_minutes", 5},
                       {"kick_after", 3},
                       {"ban_after", 4}}));
    CHECK(send(r, "21", "darn"));
    CHECK(r.member("21")["communication_disabled_until"].isNull());
    auto dm = r.dmsTo("21");
    CHECK_EQ(dm.size(), (size_t)1);
    CHECK(contains(dm[0], "Strike 1"));
    CHECK(contains(dm[0], "Bad word"));
    CHECK(send(r, "21", "darn"));
    CHECK(r.member("21")["communication_disabled_until"].isStr());
    CHECK(contains(r.dmsTo("21")[1], "timed out for 5 minute"));
    // kicked at 3
    CHECK(send(r, "21", "darn"));
    CHECK(r.member("21").isNull());
    CHECK_EQ(r.E().store.listCases("1").size(), (size_t)2);
    CHECK_EQ(r.E().store.listCases("1")[0]["action"].asStr(), "kick");
    CHECK_EQ(r.E().store.listCases("1")[0]["moderator"].asStr(), "\xF0\x9F\xA4\x96 AutoMod");
    // ban wins over kick over timeout when counts overlap
    r.setAutomod(jobj({{"badwords", "darn"},
                       {"spam_on", false},
                       {"dupes_on", false},
                       {"timeout_after", 1},
                       {"kick_after", 1},
                       {"ban_after", 1}}));
    CHECK(send(r, "22", "darn"));
    CHECK(r.banned("22"));
    // a failing punishment (target above the bot) is reported, the message still goes
    r.d.addMember("1", "24", "heavy", {"80"});
    r.E().ensureGuild("1", true);
    CHECK(send(r, "24", "darn"));
    CHECK(contains(r.E().store.recentActions()[0]["text"].asStr(), "failed"));
}

TEST(automod_options_delete_dm_log_and_events) {
    Rig r;
    r.ready();
    r.setAutomod(jobj({{"badwords", "darn"},
                       {"spam_on", false},
                       {"dupes_on", false},
                       {"delete", false},
                       {"warn_dm", false},
                       {"log_channel", "#modlog"}}));
    // deleting off, DM off
    CHECK(!send(r, "21", "darn"));
    CHECK_EQ(r.dmsTo("21").size(), (size_t)0);
    auto log = r.sentTo("101");
    CHECK_EQ(log.size(), (size_t)1);
    CHECK_EQ(log[0]["embeds"].at(0)["title"].asStr(), "\xF0\x9F\xA4\x96 Auto Moderation");
    CHECK(hasText(log[0], "Bad word"));
    CHECK(hasText(log[0], "<@21>"));
    auto evs = r.E().drainEvents(0);
    bool sawAutomod = false;
    for (auto& ev : evs)
        if (ev.name == "automod") {
            sawAutomod = true;
            CHECK_EQ(ev.data["user"].asStr(), "alice");
            CHECK_EQ(ev.data["strike"].asInt(), 1LL);
        }
    CHECK(sawAutomod);
    // by id too
    r.setAutomod(
        jobj({{"badwords", "darn"}, {"spam_on", false}, {"dupes_on", false}, {"log_channel", "101"}}));
    send(r, "21", "darn");
    CHECK_EQ(r.sentTo("101").size(), (size_t)2);
    // closed DMs don't stop the punishment
    r.d.force429 = 0;
    r.d.noDm.insert("22");
    CHECK(send(r, "22", "darn"));
}

TEST(automod_settings_normalize_and_find) {
    Json d = automodDefaults();
    CHECK(!d["enabled"].asBool());
    CHECK_EQ(d["spam_count"].asInt(), 5LL);
    Json n = automodNormalize(jobj({{"spam_count", 1},
                                    {"caps_pct", 5},
                                    {"timeout_minutes", 9999999},
                                    {"badwords", "a, b"},
                                    {"enabled", "yes"},
                                    {"strike_hours", -4},
                                    {"links_allow", 12}}));
    CHECK_EQ(n["spam_count"].asInt(), 2LL);
    CHECK_EQ(n["caps_pct"].asInt(), 10LL);
    CHECK_EQ(n["timeout_minutes"].asInt(), 40320LL);
    CHECK_EQ(n["badwords"].asStr(), "a, b");
    CHECK(!n["enabled"].asBool());
    CHECK_EQ(n["strike_hours"].asInt(), 1LL);
    CHECK(n["links_allow"].isStr());
    CHECK_EQ(automodNormalize(automodNormalize(n)).dump(), automodNormalize(n).dump());
    CHECK_EQ(automodNormalize(Json()).dump(), d.dump());
    Rig r;
    AutoMod probe(r.E());
    Json s = automodNormalize(jobj({{"badwords", "darn"}, {"spam_on", false}, {"dupes_on", false}}));
    Json m = jobj({{"guild_id", "1"},
                   {"id", "0"},
                   {"channel_id", "0"},
                   {"author", jobj({{"id", "1"}, {"username", "t"}})},
                   {"content", "darn it"}});
    CHECK_EQ(probe.find(m, s), "Bad word: \"darn\"");
    m["content"] = "fine";
    CHECK_EQ(probe.find(m, s), "");
}

// a real server's rules post
static const char* const kRules =
    "# 🛡️ ┃ VANGUARD RULES\n"
    "*Moderate, protect and restore. That starts here.*\n"
    "━━━━━━━━━━━━━━━━━━━━\n"
    "\n"
    "**🌸 1 ┃ Be respectful**\n"
    "> No harassment, hate speech, threats or personal attacks.\n"
    "\n"
    "**🚫 2 ┃ No spam or raiding**\n"
    "> No flooding, mass pings, or planning raids on any server.\n"
    "\n"
    "**🔞 3 ┃ Keep it clean**\n"
    "> No NSFW, gore or illegal content.\n"
    "\n"
    "**📢 4 ┃ No advertising**\n"
    "> No promos or invites without staff permission, including in DMs.\n"
    "\n"
    "**💬 5 ┃ Use the right channels**\n"
    "> Stay on topic, and open a ticket if you need private help.\n"
    "\n"
    "**👤 6 ┃ Protect privacy**\n"
    "> Never share anyone's personal info, including your own.\n"
    "\n"
    "**📜 7 ┃ Follow Discord's rules**\n"
    "> Discord's Terms and Community Guidelines apply here. You must meet Discord's minimum age.\n"
    "\n"
    "**⚖️ 8 ┃ Respect staff decisions**\n"
    "> Disagree? Open a ticket. Don't argue in chat or evade a ban.\n"
    "\n"
    "# 💎 ┃ USING VANGUARD\n"
    "━━━━━━━━━━━━━━━━━━━━\n"
    "\n"
    "**🔑 9 ┃ Keep your token and key secret**\n"
    "> Staff will **never** ask for your bot token or password. Leaked your token? Reset it right away.\n"
    "\n"
    "**📦 10 ┃ Official downloads only**\n"
    "> Get Vanguard only from <https://github.com/bemwee/Vanguard/releases>. Don't post other copies here.\n"
    "\n"
    "**🏴‍☠️ 11 ┃ No cracks or key sharing**\n"
    "> No bypassing the licence, and no sharing or reselling keys.\n"
    "\n"
    "**⚔️ 12 ┃ Don't misuse Vanguard**\n"
    "> Only use it on servers you own or are allowed to moderate.\n"
    "\n"
    "**🐛 13 ┃ Report security issues privately**\n"
    "> Use **Security → Report a vulnerability** on GitHub, never a public channel.\n"
    "\n"
    "━━━━━━━━━━━━━━━━━━━━\n"
    "**🚨 If you break a rule**\n"
    "⚠️ Warn → 🔇 Timeout → 👢 Kick → 🔨 Ban\n"
    "*Serious cases can mean an instant ban.*\n"
    "\n"
    "🤖 *This server uses a moderation bot that checks and saves messages, including edited and deleted ones, to keep everyone safe. Questions about your data? Open a ticket.*\n"
    "\n"
    "✅ **By staying here, you agree to these rules.**\n";

TEST(automod_everyday_words_are_not_bad_words) {
    Rig r;
    AutoMod probe(r.E());
    Json s =
        automodNormalize(jobj({{"badwords", "*ass\n*hell\n*hoe\n*bugger\n*loser\n*crap\n*tard\n*screw you"},
                               {"spam_on", false},
                               {"dupes_on", false}}));
    auto why = [&](const std::string& t) {
        return probe.find(jobj({{"guild_id", "1"}, {"author", jobj({{"id", "1"}})}, {"content", t}}), s);
    };
    CHECK_EQ(why(kRules), "");
    CHECK_EQ(why("No mass pings! Pass the _glass_, MASS! bypass class"), "");
    CHECK_EQ(why("PowerShell, a shoe, a debugger, closer, scrap, mustard"), "");
    CHECK_EQ(why("screw your shelf to the wall"), "");
    // the real thing is still caught, and the reason says what it was
    CHECK_EQ(why("you dumbass"), "Bad word: \"dumbass\" (on your list as `*ass`)");
    CHECK_EQ(why("what a jack@$$!"), "Bad word: \"jackass\" (on your list as `*ass`)");
    CHECK(contains(why("mass pings, ass"), "\"ass\""));
    CHECK(!why("hell!").empty());
    CHECK(!why("oh screw you!").empty());
    // words both sides open, and an everyday word that was listed on purpose
    s["badwords"] = "*ass*, *mass";
    CHECK_EQ(why("my password, an assistant"), "");
    CHECK(!why("you asshole").empty());
    CHECK(contains(why("mass"), "*mass"));
    s["badwords_on"] = false;
    s["emoji_on"] = true;
    s["lines_on"] = true;
    CHECK(contains(why(kRules), "Too many emoji ("));
    s["emoji_on"] = false;
    CHECK(contains(why(kRules), "the limit is 15"));
}

TEST(automod_staff_can_post_in_rules_channels) {
    Rig r;
    // 110 by name, 111 because only staff can write there, 112 because members can
    r.d.addChannel("1", "110", "\xF0\x9F\x93\x9C-rules", 0, "", 4);
    r.d.addChannel("1", "111", "info", 0, "", 5);
    r.d.addChannel("1", "112", "members", 0, "", 6);
    Json no = jobj({{"id", "1"}, {"type", 0}, {"allow", "0"}, {"deny", "2048"}});
    Json yes = jobj({{"id", "70"}, {"type", 0}, {"allow", "2048"}, {"deny", "0"}});
    Json staff = jobj({{"id", "50"}, {"type", 0}, {"allow", "2048"}, {"deny", "0"}});
    for (Json& c : r.d.guilds["1"].channels) {
        if (c["id"].asStr() == "111")
            c["permission_overwrites"] = jarr({no, staff});
        if (c["id"].asStr() == "112")
            c["permission_overwrites"] = jarr({no, yes, staff});
    }
    r.ready();
    r.setAutomod(jobj({{"badwords", "darn"},
                       {"spam_on", false},
                       {"dupes_on", false},
                       {"ignore_mods", false},
                       {"emoji_on", true},
                       {"lines_on", true},
                       {"log_channel", "101"},
                       {"timeout_after", 1}}));
    for (const char* who : {"10", "11"}) {
        CHECK(!send(r, who, kRules, "110"));
        CHECK(!send(r, who, "darn", "111"));
        CHECK(send(r, who, "darn", "112"));
        CHECK(send(r, who, "darn", "100"));
    }
    // members get no free pass
    CHECK(send(r, "21", "darn", "110"));
    // the report names the word, and why the owner wasn't timed out
    CHECK(hasText(r.sentTo("101")[0], "Bad word: \\\"darn\\\""));
    CHECK(hasText(r.sentTo("101")[0], "punish the owner"));
}

// Anti-raid
static Json joinEv(Rig& r, const std::string& id, const std::string& name, bool bot = false) {
    r.d.addMember("1", id, name, {}, bot);
    return jobj({{"guild_id", "1"},
                 {"user", r.d.guilds["1"].members[id]["user"]},
                 {"roles", Json::array()},
                 {"joined_at", isoUtc()}});
}

static std::string uid(double ageDays) {
    return snow(ageDays * 86400.0);
}

TEST(raid_join_rate_starts_raid_mode_and_punishes) {
    Rig r;
    r.setModcfg(jobj({{"modlog_channel", "101"},
                      {"antiraid", jobj({{"enabled", true},
                                         {"joins", 3},
                                         {"seconds", 30},
                                         {"action", "kick"},
                                         {"raid_minutes", 5}})}}));
    r.ready();
    Engine& e = r.E();
    std::string a = uid(400), b = uid(400), c = uid(400), d4 = uid(400);
    e.dispatch("GUILD_MEMBER_ADD", joinEv(r, a, "a"));
    e.dispatch("GUILD_MEMBER_ADD", joinEv(r, b, "b"));
    CHECK(!e.raid.active("1"));
    CHECK(r.member(a).isObj());
    CHECK(r.member(b).isObj());
    // the third join trips it and is kicked
    e.dispatch("GUILD_MEMBER_ADD", joinEv(r, c, "c"));
    CHECK(e.raid.active("1"));
    CHECK(r.member(c).isNull());
    Json st = e.raid.state("1");
    CHECK(st["on"].asBool());
    CHECK(st["left"].asInt() > 280 && st["left"].asInt() <= 300);
    CHECK(!st["locked"].asBool());
    // raid mode: everyone new is kicked
    e.dispatch("GUILD_MEMBER_ADD", joinEv(r, d4, "d"));
    CHECK(r.member(d4).isNull());
    // earlier joiners are left alone
    CHECK(r.member(a).isObj());
    bool kicked = false;
    for (auto& x : e.store.listCases("1"))
        if (x["action"].asStr() == "kick" && x["source"].asStr() == "anti-raid")
            kicked = true;
    CHECK(kicked);
    bool raidEvent = false;
    for (auto& ev : e.drainEvents(0))
        if (ev.name == "raid" && ev.data["on"].asBool())
            raidEvent = true;
    CHECK(raidEvent);
    bool postedOn = false;
    for (auto& m : r.sentTo("101"))
        if (hasText(m, "Raid mode ON"))
            postedOn = true;
    CHECK(postedOn);
    CHECK_EQ(e.raid.activeGuilds().size(), (size_t)1);
    e.raid.end("1", "test over");
    CHECK(!e.raid.active("1"));
    CHECK(!e.raid.state("1")["on"].asBool());
    std::string f = uid(400);
    e.dispatch("GUILD_MEMBER_ADD", joinEv(r, f, "f"));
    CHECK(r.member(f).isObj());
}

TEST(raid_alert_only_bots_age_and_ban_actions) {
    Rig r;
    r.setModcfg(jobj(
        {{"antiraid", jobj({{"enabled", true}, {"joins", 2}, {"seconds", 30}, {"action", "alert only"}})}}));
    r.ready();
    Engine& e = r.E();
    std::string a = uid(400), b = uid(400), c = uid(400);
    e.dispatch("GUILD_MEMBER_ADD", joinEv(r, a, "a"));
    e.dispatch("GUILD_MEMBER_ADD", joinEv(r, b, "b"));
    CHECK(e.raid.active("1"));
    e.dispatch("GUILD_MEMBER_ADD", joinEv(r, c, "c"));
    // alert only: nobody is punished
    CHECK(r.member(a).isObj() && r.member(b).isObj() && r.member(c).isObj());
    e.raid.end("1");
    // bots do not count towards the rate and are never punished
    Rig r2;
    r2.setModcfg(
        jobj({{"antiraid", jobj({{"enabled", true}, {"joins", 2}, {"seconds", 30}, {"action", "kick"}})}}));
    r2.ready();
    Engine& e2 = r2.E();
    for (int i = 0; i < 4; i++) {
        e2.dispatch("GUILD_MEMBER_ADD", joinEv(r2, uid(10), "bot" + std::to_string(i), true));
    }
    CHECK(!e2.raid.active("1"));
    e2.dispatch("GUILD_MEMBER_ADD", joinEv(r2, uid(400), "h1"));
    e2.dispatch("GUILD_MEMBER_ADD", joinEv(r2, uid(400), "h2"));
    CHECK(e2.raid.active("1"));
    std::string bot = uid(1);
    e2.dispatch("GUILD_MEMBER_ADD", joinEv(r2, bot, "newbot", true));
    CHECK(r2.member(bot).isObj());
    // young accounts
    Rig r3;
    r3.setModcfg(
        jobj({{"antiraid",
               jobj({{"enabled", true}, {"joins", 50}, {"min_age_days", 7}, {"age_action", "ban"}})}}));
    r3.ready();
    Engine& e3 = r3.E();
    std::string young = uid(2), old = uid(200);
    e3.dispatch("GUILD_MEMBER_ADD", joinEv(r3, young, "young"));
    e3.dispatch("GUILD_MEMBER_ADD", joinEv(r3, old, "old"));
    CHECK(r3.banned(young));
    CHECK(r3.member(old).isObj());
    CHECK(!e3.raid.active("1"));
    // timeout action in raid mode
    Rig r4;
    r4.setModcfg(jobj({{"antiraid", jobj({{"enabled", true}, {"joins", 50}, {"action", "timeout"}})}}));
    r4.ready();
    r4.E().raid.start("1", 5, "manual");
    std::string t = uid(300);
    r4.E().dispatch("GUILD_MEMBER_ADD", joinEv(r4, t, "t"));
    CHECK(r4.member(t)["communication_disabled_until"].isStr());
}

TEST(raid_ends_by_itself_and_can_lock_the_server) {
    Rig r;
    r.setModcfg(jobj(
        {{"modlog_channel", "101"},
         {"antiraid",
          jobj(
              {{"enabled", true}, {"joins", 2}, {"seconds", 30}, {"action", "kick"}, {"lockdown", true}})}}));
    r.ready();
    Engine& e = r.E();
    e.dispatch("GUILD_MEMBER_ADD", joinEv(r, uid(400), "a"));
    e.dispatch("GUILD_MEMBER_ADD", joinEv(r, uid(400), "b"));
    CHECK(e.raid.active("1"));
    CHECK(e.raid.state("1")["locked"].asBool());
    for (size_t i = 0; i < 2; i++) {
        Json ow = r.d.guilds["1"].channels[i]["permission_overwrites"];
        CHECK_EQ(ow.size(), (size_t)1);
        CHECK((permBits(ow.at(0)["deny"]) & P::SEND_MESSAGES) != 0);
    }
    // the ticker ends it
    e.raid.setUntil("1", nowSec() - 1);
    e.tick();
    CHECK(!e.raid.active("1"));
    // ...and lifts the lock
    for (size_t i = 0; i < 2; i++)
        CHECK_EQ(r.d.guilds["1"].channels[i]["permission_overwrites"].size(), (size_t)0);
    bool off = false;
    for (auto& m : r.sentTo("101"))
        if (hasText(m, "Raid mode OFF"))
            off = true;
    CHECK(off);
    // ending twice is harmless
    e.raid.end("1");
    CHECK(contains(e.raid.end("1")["text"].asStr(), "OFF"));
    // at least a minute
    Json started = e.raid.start("1", 0, "manual");
    CHECK(contains(started["text"].asStr(), "1 minute"));
}

TEST(raid_welcome_leave_and_autorole) {
    Rig r;
    r.setModcfg(jobj({{"welcome", jobj({{"enabled", true},
                                        {"channel", "100"},
                                        {"message", "Welcome {mention} to **{server}**! You are #{count}."},
                                        {"dm", true},
                                        {"dm_message", "Hi {user}, welcome to {server}!"},
                                        {"leave_enabled", true},
                                        {"leave_message", "{user} left."}})},
                      {"autorole", jobj({{"enabled", true}, {"role", "Member"}})}}));
    r.ready();
    Engine& e = r.E();
    std::string id = uid(300);
    e.dispatch("GUILD_MEMBER_ADD", joinEv(r, id, "newbie"));
    auto w = r.sentTo("100");
    CHECK_EQ(w.size(), (size_t)1);
    CHECK(contains(w[0]["content"].asStr(), "<@" + id + ">"));
    CHECK(contains(w[0]["content"].asStr(), "Test Server"));
    CHECK(hasText(w[0]["allowed_mentions"], id));
    auto dm = r.dmsTo(id);
    CHECK_EQ(dm.size(), (size_t)1);
    CHECK_EQ(dm[0], "Hi newbie, welcome to Test Server!");
    bool has = false;
    Json mem = r.member(id);
    for (auto& x : mem["roles"].arr())
        if (x.asStr() == "70")
            has = true;
    CHECK(has);
    CHECK_EQ(r.d.auditLast["PUT /guilds/1/members/" + id + "/roles/70"].asStr(), "Vanguard auto-role");
    CHECK_EQ(e.cache.member("1", id)["roles"].size(), (size_t)1);
    e.dispatch("GUILD_MEMBER_REMOVE", jobj({{"guild_id", "1"}, {"user", mem["user"]}}));
    auto after = r.sentTo("100");
    CHECK_EQ(after.size(), (size_t)2);
    CHECK_EQ(after[1]["content"].asStr(), "newbie left.");
    // channel missing / role missing / switched off: silent, no crash
    r.setModcfg(jobj({{"welcome", jobj({{"enabled", true}, {"channel", "999"}})},
                      {"autorole", jobj({{"enabled", true}, {"role", "NoSuchRole"}})}}));
    std::string id2 = uid(300);
    e.dispatch("GUILD_MEMBER_ADD", joinEv(r, id2, "second"));
    CHECK_EQ(r.sentTo("100").size(), (size_t)2);
    r.setModcfg(Json::object());
    e.dispatch("GUILD_MEMBER_ADD", joinEv(r, uid(300), "third"));
    CHECK_EQ(r.sentTo("100").size(), (size_t)2);
    // a kicked raider gets no welcome
    Rig r2;
    r2.setModcfg(jobj(
        {{"antiraid", jobj({{"enabled", true}, {"joins", 50}, {"min_age_days", 30}, {"age_action", "kick"}})},
         {"welcome", jobj({{"enabled", true}, {"channel", "100"}})}}));
    r2.ready();
    r2.E().dispatch("GUILD_MEMBER_ADD", joinEv(r2, uid(1), "baby"));
    CHECK_EQ(r2.sentTo("100").size(), (size_t)0);
}
