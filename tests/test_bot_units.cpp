// Plain-function tests for the bot's building blocks: moderation helpers, permissions, the server cache and
// the database files.
#include <cmath>
#include "t.h"
#include "testutil.h"
#include "../src/core/cache.h"
#include "../src/core/modcfg.h"
#include "../src/core/perms.h"
#include "../src/core/store.h"
using namespace vg;

// Modcfg
TEST(mod_parse_duration) {
    CHECK_EQ(mod::parseDuration("10m"), 600LL);
    CHECK_EQ(mod::parseDuration("2h"), 7200LL);
    CHECK_EQ(mod::parseDuration("3d"), 259200LL);
    CHECK_EQ(mod::parseDuration("1w"), 604800LL);
    // default unit minutes
    CHECK_EQ(mod::parseDuration("90"), 5400LL);
    CHECK_EQ(mod::parseDuration("90", 'h'), 324000LL);
    CHECK_EQ(mod::parseDuration(" 5 M "), 300LL);
    CHECK_EQ(mod::parseDuration("30s"), 30LL);
    CHECK_EQ(mod::parseDuration("abc"), 0LL);
    CHECK_EQ(mod::parseDuration(""), 0LL);
    CHECK_EQ(mod::parseDuration("-5m"), 0LL);
    CHECK_EQ(mod::parseDuration("0m"), 0LL);
    // whole numbers only
    CHECK_EQ(mod::parseDuration("1.5h"), 0LL);
    CHECK(mod::parseDuration("99999999999w") <= mod::kMaxDuration);
}

TEST(mod_fmt_duration_and_expires) {
    CHECK_EQ(mod::fmtDuration(0), "\xE2\x80\x94");
    CHECK_EQ(mod::fmtDuration(-4), "\xE2\x80\x94");
    CHECK_EQ(mod::fmtDuration(45), "45s");
    CHECK_EQ(mod::fmtDuration(600), "10m");
    CHECK_EQ(mod::fmtDuration(7500), "2h 5m");
    CHECK_EQ(mod::fmtDuration(90000), "1d 1h");
    std::string e = mod::expiresIso(3600);
    double t = parseIso(e);
    CHECK(std::fabs(t - (nowSec() + 3600)) < 3);
}

TEST(mod_render_and_parse_id) {
    CHECK_EQ(mod::render("Hi {user}, you are #{count} in {server}! {nope} {user}",
                         {{"user", "Bob"}, {"count", "7"}, {"server", "S"}}),
             "Hi Bob, you are #7 in S! {nope} Bob");
    CHECK_EQ(mod::render("{a}{b}", {{"a", "1"}}), "1{b}");
    CHECK_EQ(mod::render("{}x{", {}), "{}x{");
    CHECK_EQ(mod::parseId("<@123456789012345678>"), "123456789012345678");
    CHECK_EQ(mod::parseId("<@!123456789012345678>"), "123456789012345678");
    CHECK_EQ(mod::parseId("<@&555>"), "555");
    CHECK_EQ(mod::parseId("123456789012345678"), "123456789012345678");
    CHECK_EQ(mod::parseId("  42  "), "42");
    CHECK_EQ(mod::parseId("id is 123456789012345678 ok"), "123456789012345678");
    CHECK_EQ(mod::parseId("bob"), "");
    CHECK_EQ(mod::parseId("12 34"), "");
    CHECK_EQ(mod::parseId(""), "");
}

TEST(mod_clamp_and_cfg_defaults) {
    CHECK_EQ(mod::clampNum(Json(5), 1, 0, 10), 5LL);
    CHECK_EQ(mod::clampNum(Json(500), 1, 0, 10), 10LL);
    CHECK_EQ(mod::clampNum(Json(-3), 1, 0, 10), 0LL);
    CHECK_EQ(mod::clampNum(Json("7"), 1, 0, 10), 7LL);
    CHECK_EQ(mod::clampNum(Json("x"), 1, 0, 10), 1LL);
    CHECK_EQ(mod::clampNum(Json(), 4, 0, 10), 4LL);
    CHECK_EQ(mod::clampNum(Json(2.9), 1, 0, 10), 2LL);
    CHECK_EQ(mod::clampNum(Json(std::nan("")), 3, 0, 10), 3LL);
    CHECK_EQ(mod::clampNum(Json(true), 3, 0, 10), 3LL);
    Json d = mod::getCfg(Json());
    CHECK(!d["antiraid"]["enabled"].asBool());
    CHECK_EQ(d["antiraid"]["joins"].asInt(), 6LL);
    CHECK(d["dm_on_action"].asBool());
    CHECK_EQ(d["escalation"]["steps"].size(), (size_t)3);
    Json bad = mod::getCfg(jobj({{"antiraid", jobj({{"joins", 9999},
                                                    {"seconds", 0},
                                                    {"action", "explode"},
                                                    {"age_action", "ban"},
                                                    {"min_age_days", -4}})},
                                 {"modlog_channel", "abc"},
                                 {"welcome", "nope"},
                                 {"dm_on_action", "yes"}}));
    CHECK_EQ(bad["antiraid"]["joins"].asInt(), 100LL);
    CHECK_EQ(bad["antiraid"]["seconds"].asInt(), 1LL);
    CHECK_EQ(bad["antiraid"]["action"].asStr(), "kick");
    CHECK_EQ(bad["antiraid"]["age_action"].asStr(), "ban");
    CHECK_EQ(bad["antiraid"]["min_age_days"].asInt(), 0LL);
    CHECK_EQ(bad["modlog_channel"].asStr(), "");
    CHECK(bad["welcome"]["message"].isStr());
    CHECK(bad["dm_on_action"].asBool());
    Json ok = mod::getCfg(
        jobj({{"modlog_channel", "123456"},
              {"escalation", jobj({{"enabled", true},
                                   {"steps", jarr({jobj({{"warns", 2}, {"action", "ban"}}),
                                                   jobj({{"warns", 0}, {"action", "ban"}}),
                                                   jobj({{"warns", 3}, {"action", "fly"}})})}})}}));
    CHECK_EQ(ok["modlog_channel"].asStr(), "123456");
    CHECK(ok["escalation"]["enabled"].asBool());
    CHECK_EQ(ok["escalation"]["steps"].size(), (size_t)1);
    CHECK_EQ(ok["escalation"]["steps"].at(0)["warns"].asInt(), 2LL);
    // idempotent
    CHECK_EQ(mod::getCfg(mod::getCfg(ok)).dump(), mod::getCfg(ok).dump());
}

TEST(mod_raid_and_escalation_maths) {
    std::vector<double> t = {100, 101, 102, 103, 104, 105};
    CHECK(mod::raidTriggered(t, 106, 6, 10));
    CHECK(!mod::raidTriggered(t, 106, 7, 10));
    CHECK(!mod::raidTriggered(t, 200, 6, 10));
    CHECK(mod::raidTriggered(t, 106, 3, 3));
    CHECK(!mod::raidTriggered({}, 1, 1, 1));
    Json steps = jarr({jobj({{"warns", 3}, {"action", "timeout"}, {"minutes", 60}}),
                       jobj({{"warns", 5}, {"action", "kick"}}), jobj({{"warns", 7}, {"action", "ban"}})});
    Json out;
    CHECK(mod::escalationStep(steps, 3, out));
    CHECK_EQ(out["action"].asStr(), "timeout");
    CHECK(!mod::escalationStep(steps, 4, out));
    CHECK(mod::escalationStep(steps, 7, out));
    CHECK_EQ(out["action"].asStr(), "ban");
    CHECK(!mod::escalationStep(steps, 0, out));
    CHECK(!mod::escalationStep(Json(), 3, out));
}

TEST(mod_purge_check_modes) {
    Json user = jobj({{"author", jobj({{"id", "5"}, {"bot", false}})}, {"content", "Hello World"}}),
         bot = jobj({{"author", jobj({{"id", "6"}, {"bot", true}})}, {"content", "beep https://x.io"}});
    Json att = jobj({{"author", jobj({{"id", "5"}})}, {"content", ""}});
    att["attachments"] = jarr({jobj({{"id", "1"}})});
    Json emb = jobj({{"author", jobj({{"id", "5"}})}, {"content", ""}});
    emb["embeds"] = jarr({jobj({{"type", "rich"}})});
    CHECK(mod::purgeCheck("all", "", "")(user));
    CHECK(mod::purgeCheck("from a user", "5", "")(user));
    CHECK(!mod::purgeCheck("from a user", "5", "")(bot));
    CHECK(!mod::purgeCheck("from a user", "", "")(user));
    CHECK(mod::purgeCheck("bots only", "", "")(bot));
    CHECK(!mod::purgeCheck("bots only", "", "")(user));
    CHECK(mod::purgeCheck("humans only", "", "")(user));
    CHECK(!mod::purgeCheck("humans only", "", "")(bot));
    CHECK(mod::purgeCheck("with links", "", "")(bot));
    CHECK(!mod::purgeCheck("with links", "", "")(user));
    CHECK(mod::purgeCheck("with attachments", "", "")(att));
    CHECK(!mod::purgeCheck("with attachments", "", "")(user));
    CHECK(mod::purgeCheck("with embeds", "", "")(emb));
    CHECK(mod::purgeCheck("containing text", "", "WORLD")(user));
    CHECK(!mod::purgeCheck("containing text", "", "")(user));
    CHECK(!mod::purgeCheck("nonsense", "", "")(user));
    CHECK(mod::isPurgeMode("bots only"));
    CHECK(!mod::isPurgeMode("everything"));
}

TEST(mod_csv_and_reason_helpers) {
    CHECK_EQ(mod::csvCell("a\"b"), "\"a\"\"b\"");
    CHECK_EQ(mod::csvCell("=1+1"), "\"'=1+1\"");
    CHECK_EQ(mod::csvCell("-2"), "\"'-2\"");
    CHECK_EQ(mod::csvCell("@x"), "\"'@x\"");
    CHECK_EQ(mod::csvCell(""), "\"\"");
    CHECK_EQ(mod::cleanReason("Panel", ""), "Panel: no reason");
    CHECK_EQ(mod::cleanReason("Panel", "spam"), "Panel: spam");
    CHECK(mod::cleanReason("P", std::string(2000, 'x')).size() <= 480);
    CHECK_EQ(mod::actionColor("ban"), 0xFF2D55LL);
    CHECK_EQ(mod::actionColor("zzz"), 0x8C3CFFLL);
    CHECK(mod::accountAgeDays("1") == 0 || mod::accountAgeDays("1") > 0);
    // a 2016 snowflake
    CHECK(mod::accountAgeDays("175928847299117063") > 3000);
}

// Perms + cache
static Json guildWith() {
    Json g = jobj({{"id", "1"}, {"name", "Test"}, {"owner_id", "10"}, {"member_count", 3}});
    // view channel
    g["roles"] = jarr(
        {jobj({{"id", "1"}, {"name", "@everyone"}, {"position", 0}, {"permissions", "1024"}}),
         // manage messages
         jobj({{"id", "2"}, {"name", "Mod"}, {"position", 5}, {"permissions", "8192"}}),
         jobj({{"id", "3"}, {"name", "Admin"}, {"position", 9}, {"permissions", "8"}}),
         jobj({{"id", "4"}, {"name", "Muted"}, {"position", 2}, {"permissions", "0"}, {"managed", true}})});
    g["channels"] = jarr({jobj({{"id", "20"}, {"name", "general"}, {"type", 0}, {"position", 1}}),
                          jobj({{"id", "21"}, {"name", "rules"}, {"type", 0}, {"position", 0}}),
                          jobj({{"id", "22"}, {"name", "Voice"}, {"type", 2}, {"position", 3}})});
    g["members"] =
        jarr({jobj({{"user", jobj({{"id", "10"}, {"username", "owner"}})}, {"roles", Json::array()}}),
              jobj({{"user", jobj({{"id", "11"}, {"username", "mod"}})}, {"roles", jarr({"2"})}}),
              jobj({{"user", jobj({{"id", "12"}, {"username", "adm"}})}, {"roles", jarr({"3"})}})});
    return g;
}

TEST(perms_bits_and_has) {
    CHECK_EQ(permBits(Json("8192")), 8192ULL);
    CHECK_EQ(permBits(Json(8192)), 8192ULL);
    CHECK_EQ(permBits(Json("abc")), 0ULL);
    CHECK_EQ(permBits(Json("")), 0ULL);
    CHECK_EQ(permBits(Json()), 0ULL);
    CHECK_EQ(permBits(Json("1071698660929")), 1071698660929ULL);
    CHECK_EQ(permBits(Json(-1)), 0ULL);
    CHECK_EQ(permBits(Json(std::string(30, '9'))), 0ULL);
    CHECK(hasPerm((uint64_t)P::ADMINISTRATOR, P::BAN_MEMBERS));
    CHECK(hasPerm(P::BAN_MEMBERS | P::KICK_MEMBERS, P::KICK_MEMBERS));
    CHECK(!hasPerm((uint64_t)P::KICK_MEMBERS, P::BAN_MEMBERS));
    CHECK(hasPerm(Json("8"), P::MANAGE_GUILD));
    CHECK_EQ(P::MODERATE_MEMBERS, 1ULL << 40);
    CHECK_EQ(P::SEND_MESSAGES, 2048ULL);
}

TEST(cache_guild_create_lookups_and_events) {
    Cache c;
    CHECK(!c.hasGuild("1"));
    CHECK_EQ(c.apply("GUILD_CREATE", guildWith()), "1");
    CHECK(c.hasGuild("1"));
    CHECK_EQ(c.guildName("1"), "Test");
    CHECK_EQ(c.ownerId("1"), "10");
    CHECK_EQ(c.guildCount(), (size_t)1);
    std::string n, o;
    long long m = 0;
    size_t ch = 0, ro = 0;
    CHECK(c.guildBasics("1", n, o, m, ch, ro));
    CHECK_EQ(m, 3LL);
    CHECK_EQ(ch, (size_t)3);
    CHECK_EQ(ro, (size_t)4);
    CHECK(!c.guildBasics("9", n, o, m, ch, ro));
    CHECK_EQ(c.member("1", "11")["user"]["username"].asStr(), "mod");
    CHECK(c.member("1", "99").isNull());
    CHECK(c.member("9", "11").isNull());
    // sorted by position, voice left out
    auto tc = c.textChannels("1");
    CHECK_EQ(tc.size(), (size_t)2);
    CHECK_EQ(tc[0]["name"].asStr(), "rules");
    CHECK_EQ(tc[1]["name"].asStr(), "general");
    CHECK_EQ(c.channels("1").size(), (size_t)3);
    CHECK_EQ(c.roles("1").size(), (size_t)4);
    CHECK_EQ(c.members("1").size(), (size_t)3);
    // members come and go
    c.apply("GUILD_MEMBER_ADD", jobj({{"guild_id", "1"},
                                      {"user", jobj({{"id", "13"}, {"username", "new"}})},
                                      {"roles", Json::array()}}));
    CHECK(c.member("1", "13").isObj());
    std::string n2;
    c.guildBasics("1", n2, o, m, ch, ro);
    CHECK_EQ(m, 4LL);
    c.apply("GUILD_MEMBER_UPDATE", jobj({{"guild_id", "1"},
                                         {"user", jobj({{"id", "13"}, {"username", "new"}})},
                                         {"nick", "Nicky"},
                                         {"roles", jarr({"2"})}}));
    CHECK_EQ(c.member("1", "13")["nick"].asStr(), "Nicky");
    CHECK_EQ(c.member("1", "13")["roles"].size(), (size_t)1);
    c.apply("GUILD_MEMBER_REMOVE", jobj({{"guild_id", "1"}, {"user", jobj({{"id", "13"}})}}));
    CHECK(c.member("1", "13").isNull());
    c.guildBasics("1", n2, o, m, ch, ro);
    CHECK_EQ(m, 3LL);
    // channels
    c.apply("CHANNEL_CREATE",
            jobj({{"guild_id", "1"}, {"id", "30"}, {"name", "new"}, {"type", 0}, {"position", 5}}));
    CHECK(c.channel("1", "30").isObj());
    c.apply("CHANNEL_UPDATE",
            jobj({{"guild_id", "1"}, {"id", "30"}, {"name", "renamed"}, {"type", 0}, {"position", 5}}));
    CHECK_EQ(c.channel("1", "30")["name"].asStr(), "renamed");
    c.apply("CHANNEL_DELETE", jobj({{"guild_id", "1"}, {"id", "30"}}));
    CHECK(c.channel("1", "30").isNull());
    c.patchChannel("1", "20", "rate_limit_per_user", 9);
    CHECK_EQ(c.channel("1", "20")["rate_limit_per_user"].asInt(), 9LL);
    c.putChannel("1", jobj({{"id", "31"}, {"name", "x"}, {"type", 0}}));
    CHECK(c.channel("1", "31").isObj());
    // roles
    c.apply("GUILD_ROLE_CREATE",
            jobj({{"guild_id", "1"},
                  {"role", jobj({{"id", "7"}, {"name", "VIP"}, {"position", 3}, {"permissions", "0"}})}}));
    CHECK(c.role("1", "7").isObj());
    c.apply("GUILD_ROLE_UPDATE",
            jobj({{"guild_id", "1"},
                  {"role", jobj({{"id", "7"}, {"name", "VIPs"}, {"position", 3}, {"permissions", "0"}})}}));
    CHECK_EQ(c.role("1", "7")["name"].asStr(), "VIPs");
    c.apply("GUILD_MEMBER_UPDATE",
            jobj({{"guild_id", "1"}, {"user", jobj({{"id", "11"}})}, {"roles", jarr({"2", "7"})}}));
    // removed from members too
    c.apply("GUILD_ROLE_DELETE", jobj({{"guild_id", "1"}, {"role_id", "7"}}));
    CHECK(c.role("1", "7").isNull());
    CHECK_EQ(c.member("1", "11")["roles"].size(), (size_t)1);
    // guild update + delete
    c.apply("GUILD_UPDATE", jobj({{"id", "1"}, {"name", "Renamed"}, {"owner_id", "12"}}));
    CHECK_EQ(c.guildName("1"), "Renamed");
    CHECK_EQ(c.ownerId("1"), "12");
    // an outage keeps it
    c.apply("GUILD_DELETE", jobj({{"id", "1"}, {"unavailable", true}}));
    CHECK(c.hasGuild("1"));
    c.apply("GUILD_DELETE", jobj({{"id", "1"}}));
    CHECK(!c.hasGuild("1"));
    // unknown guild: nothing crashes
    c.apply("CHANNEL_CREATE", jobj({{"guild_id", "55"}, {"id", "1"}}));
    c.apply("GUILD_MEMBER_ADD", jobj({{"guild_id", "55"}, {"user", jobj({{"id", "1"}})}}));
    c.patchMember("55", "1", "x", 1);
    c.putMember("55", jobj({{"user", jobj({{"id", "1"}})}}));
    c.apply("NOPE", Json::object());
}

TEST(cache_ready_me_appid_summaries_and_clear) {
    Cache c;
    c.apply("READY", jobj({{"user", jobj({{"id", "900"}, {"username", "Bot"}})},
                           {"application", jobj({{"id", "111"}})}}));
    CHECK_EQ(c.me()["username"].asStr(), "Bot");
    CHECK_EQ(c.appId(), "111");
    c.setAppId("222");
    CHECK_EQ(c.appId(), "222");
    c.setMe(Json());
    CHECK(c.me().isNull());
    Json g2 = guildWith();
    g2["id"] = "2";
    g2["name"] = "alpha";
    c.apply("GUILD_CREATE", guildWith());
    c.apply("GUILD_CREATE", g2);
    auto s = c.guildSummaries();
    CHECK_EQ(s.size(), (size_t)2);
    CHECK_EQ(s[0]["name"].asStr(), "alpha");
    CHECK_EQ(s[0]["members"].asInt(), 3LL);
    CHECK_EQ(s[0]["channels"].asInt(), 3LL);
    CHECK_EQ(c.guildIds().size(), (size_t)2);
    c.clear();
    CHECK_EQ(c.guildCount(), (size_t)0);
}

TEST(cache_find_role_and_tops) {
    Cache c;
    c.apply("GUILD_CREATE", guildWith());
    CHECK_EQ(c.findRole("1", "Mod")["id"].asStr(), "2");
    CHECK_EQ(c.findRole("1", "@mod")["id"].asStr(), "2");
    CHECK_EQ(c.findRole("1", "<@&3>")["id"].asStr(), "3");
    CHECK_EQ(c.findRole("1", "3")["name"].asStr(), "Admin");
    CHECK(c.findRole("1", "nobody").isNull());
    CHECK(c.findRole("1", "").isNull());
    CHECK(c.findRole("9", "Mod").isNull());
    CHECK(c.findRole("1", "99").isNull());
    CHECK_EQ(c.top("1", c.member("1", "11")), 5.0);
    CHECK_EQ(c.top("1", c.member("1", "12")), 9.0);
    CHECK(std::isinf(c.top("1", c.member("1", "10"))));
    CHECK_EQ(c.top("1", Json()), 0.0);
}

TEST(cache_permissions_and_overwrites) {
    Cache c;
    Json g = guildWith();
    // @everyone can't view #general
    g["channels"].arrMut()[0]["permission_overwrites"] =
        jarr({jobj({{"id", "1"}, {"type", 0}, {"allow", "0"}, {"deny", "1024"}}),
              // ...but Mod can
              jobj({{"id", "2"}, {"type", 0}, {"allow", "1024"}, {"deny", "0"}}),
              // member 13 may send
              jobj({{"id", "13"}, {"type", 1}, {"allow", "2048"}, {"deny", "0"}})});
    c.apply("GUILD_CREATE", g);
    Json plain = jobj({{"user", jobj({{"id", "50"}})}, {"roles", Json::array()}});
    CHECK(hasPerm(c.perms("1", plain), P::VIEW_CHANNEL));
    CHECK(!hasPerm(c.perms("1", plain, "20"), P::VIEW_CHANNEL));
    CHECK(hasPerm(c.perms("1", plain, "21"), P::VIEW_CHANNEL));
    Json mod = c.member("1", "11");
    CHECK(hasPerm(c.perms("1", mod, "20"), P::VIEW_CHANNEL));
    CHECK(hasPerm(c.perms("1", mod, "20"), P::MANAGE_MESSAGES));
    CHECK(!hasPerm(c.perms("1", mod), P::BAN_MEMBERS));
    // admin + owner see everything
    Json adm = c.member("1", "12");
    CHECK(c.perms("1", adm, "20") == kAllPerms);
    CHECK(c.perms("1", c.member("1", "10")) == kAllPerms);
    Json m13 = jobj({{"user", jobj({{"id", "13"}})}, {"roles", Json::array()}});
    CHECK(hasPerm(c.perms("1", m13, "20"), P::SEND_MESSAGES));
    CHECK(!hasPerm(c.perms("1", m13, "20"), P::VIEW_CHANNEL));
    CHECK_EQ(c.perms("9", plain), 0ULL);
    CHECK_EQ(c.perms("1", Json()), 0ULL);
}

// Store
TEST(store_settings_and_persistence) {
    TempDir td;
    std::string dir = td.file("db");
    {
        Store s(dir);
        CHECK(s.getGs("1", "x").isNull());
        CHECK_EQ(s.getGs("1", "x", Json(7)).asInt(), 7LL);
        s.setGs("1", "x", jobj({{"a", 1}}));
        s.setGs("0", "archive", false);
        s.setGs("2", "x", "other");
        CHECK_EQ(s.getGs("1", "x")["a"].asInt(), 1LL);
        CHECK_EQ(s.getGs("2", "x").asStr(), "other");
        CHECK(!s.getGs("0", "archive", true).asBool(true));
    }
    // survives a restart
    {
        Store s(dir);
        CHECK_EQ(s.getGs("1", "x")["a"].asInt(), 1LL);
        CHECK(!s.getGs("0", "archive", true).asBool(true));
    }
}

TEST(store_cases_numbering_queries_and_warns) {
    TempDir td;
    Store s(td.file("db"));
    CaseInput a;
    a.userId = "5";
    a.userName = "bob";
    a.action = "warn";
    a.reason = "spam";
    a.moderator = "Panel";
    Json c1 = s.addCase("1", a);
    CHECK_EQ(c1["case_no"].asInt(), 1LL);
    a.reason = "again";
    Json c2 = s.addCase("1", a);
    CHECK_EQ(c2["case_no"].asInt(), 2LL);
    // numbers are per server
    CaseInput o;
    o.userId = "6";
    o.userName = "amy";
    o.action = "kick";
    o.moderator = "Panel";
    CHECK_EQ(s.addCase("1", o)["case_no"].asInt(), 3LL);
    CHECK_EQ(s.addCase("2", o)["case_no"].asInt(), 1LL);
    CHECK_EQ(s.caseCount("1"), (size_t)3);
    CHECK_EQ(s.getCase("1", 2)["reason"].asStr(), "again");
    CHECK(s.getCase("1", 99).isNull());
    // newest first
    auto all = s.listCases("1");
    CHECK_EQ(all.size(), (size_t)3);
    CHECK_EQ(all[0]["case_no"].asInt(), 3LL);
    CaseQuery q;
    q.userId = "5";
    CHECK_EQ(s.listCases("1", q).size(), (size_t)2);
    q.action = "kick";
    CHECK_EQ(s.listCases("1", q).size(), (size_t)0);
    CaseQuery q2;
    q2.search = "AGAIN";
    CHECK_EQ(s.listCases("1", q2).size(), (size_t)1);
    CaseQuery q3;
    q3.search = "amy";
    CHECK_EQ(s.listCases("1", q3).size(), (size_t)1);
    CaseQuery q4;
    q4.limit = 2;
    CHECK_EQ(s.listCases("1", q4).size(), (size_t)2);
    CHECK_EQ(s.countActiveWarns("1", "5"), 2LL);
    s.setCaseActive("1", 1, false);
    CHECK_EQ(s.countActiveWarns("1", "5"), 1LL);
    s.setCaseActive("1", 1, true);
    // "since" in the future: nothing counts
    CHECK_EQ(s.countActiveWarns("1", "5", isoUtc(nowSec() + 100)), 0LL);
    CHECK_EQ(s.countActiveWarns("1", "5", isoUtc(nowSec() - 100)), 2LL);
    s.setCaseReason("1", 2, "new reason");
    CHECK_EQ(s.getCase("1", 2)["reason"].asStr(), "new reason");
    Json sum = s.userCaseSummary("1", "5");
    CHECK_EQ(sum["warn"].asInt(), 2LL);
    CHECK_EQ(s.clearWarns("1", "5"), 2LL);
    CHECK_EQ(s.countActiveWarns("1", "5"), 0LL);
    CHECK_EQ(s.clearWarns("1", "5"), 0LL);
    CHECK_EQ(s.getCase("1", 1)["active"].asInt(), 0LL);
    {
        Store again(td.file("db"));
        CHECK_EQ(again.caseCount("1"), (size_t)3);
        CHECK_EQ(again.getCase("1", 2)["reason"].asStr(), "new reason");
        CaseInput n;
        n.userId = "5";
        n.action = "warn";
        CHECK_EQ(again.addCase("1", n)["case_no"].asInt(), 4LL);
    }
}

TEST(store_tempbans_due_and_closing) {
    TempDir td;
    Store s(td.file("db"));
    CaseInput t;
    t.userId = "5";
    t.userName = "bob";
    t.action = "tempban";
    t.moderator = "x";
    t.expires = isoUtc(nowSec() - 60);
    Json c1 = s.addCase("1", t);
    t.expires = isoUtc(nowSec() + 3600);
    Json c2 = s.addCase("1", t);
    t.userId = "6";
    t.expires = isoUtc(nowSec() - 5);
    Json c3 = s.addCase("2", t);
    auto due = s.dueCases();
    CHECK_EQ(due.size(), (size_t)2);
    CHECK(s.dueCases(isoUtc(nowSec() + 7200)).size() == 3);
    s.setCaseActive("1", c1["case_no"].asInt(), false);
    CHECK_EQ(s.dueCases().size(), (size_t)1);
    // keeps the newest
    s.closeTempbans("1", "5", c2["case_no"].asInt());
    CHECK_EQ(s.getCase("1", c2["case_no"].asInt())["active"].asInt(), 1LL);
    s.closeTempbans("1", "5");
    CHECK_EQ(s.getCase("1", c2["case_no"].asInt())["active"].asInt(), 0LL);
    (void)c3;
}

TEST(store_notes_messages_actions_and_housekeeping) {
    TempDir td;
    std::string dir = td.file("db");
    {
        Store s(dir);
        Json n1 = s.addNote("1", "5", "bob", "likes cats", "Panel");
        s.addNote("1", "5", "bob", "second", "Panel");
        s.addNote("1", "6", "amy", "other", "Panel");
        auto notes = s.listNotes("1", "5");
        CHECK_EQ(notes.size(), (size_t)2);
        CHECK_EQ(notes[0]["note"].asStr(), "second");
        s.deleteNote(n1["id"].asInt());
        CHECK_EQ(s.listNotes("1", "5").size(), (size_t)1);
        for (int i = 1; i <= 5; i++) {
            Json m = jobj({{"id", std::to_string(100 + i)},
                           {"guild_id", "1"},
                           {"channel_id", i % 2 ? "20" : "21"},
                           {"channel", "c"},
                           {"author_id", i == 4 ? "6" : "5"},
                           {"author", "a"},
                           {"author_display", "a"},
                           {"is_bot", i == 3},
                           {"ts", isoUtc(nowSec() - (6 - i) * 10)},
                           {"content", i == 2 ? "Hello Cats" : "msg"},
                           {"media", i == 5 ? jarr({jarr({"IMAGE", "http://x/y.png"})}) : Json::array()}});
            s.saveMessage(m);
        }
        s.saveMessage(jobj({{"id", "999"},
                            {"guild_id", "2"},
                            {"channel_id", "40"},
                            {"author_id", "5"},
                            {"ts", isoUtc()},
                            {"content", "other guild"}}));
        // oldest first
        CHECK_EQ(s.messageCount("1"), (size_t)5);
        CHECK_EQ(s.messageCount(), (size_t)6);
        CHECK_EQ(s.messages("1").size(), (size_t)5);
        CHECK_EQ(s.messages("1")[0]["id"].asStr(), "101");
        MessageQuery q;
        q.channelId = "20";
        CHECK_EQ(s.messages("1", q).size(), (size_t)3);
        MessageQuery q2;
        q2.q = "cats";
        CHECK_EQ(s.messages("1", q2).size(), (size_t)1);
        MessageQuery q3;
        q3.q = "6";
        CHECK_EQ(s.messages("1", q3).size(), (size_t)1);
        MessageQuery q4;
        q4.mediaOnly = true;
        CHECK_EQ(s.messages("1", q4).size(), (size_t)1);
        MessageQuery q5;
        q5.hideBots = true;
        CHECK_EQ(s.messages("1", q5).size(), (size_t)4);
        MessageQuery q6;
        q6.limit = 2;
        CHECK_EQ(s.messages("1", q6).size(), (size_t)2);
        CHECK_EQ(s.messages("1", q6)[1]["id"].asStr(), "105");
        s.markDeleted("102");
        CHECK(s.getMessage("102")["deleted"].asBool());
        CHECK(s.getMessage("nope").isNull());
        Json edit = s.getMessage("101");
        edit["content"] = "changed";
        s.saveMessage(edit);
        CHECK_EQ(s.getMessage("101")["content"].asStr(), "changed");
        CHECK(s.getMessage("101")["edited"].asBool());
        CHECK_EQ(s.messageCount("1"), (size_t)5);
        Json la = s.logAction("Panel", "1", "Test", "BAN x");
        CHECK(la["id"].asInt() > 0);
        s.logAction("Panel", "2", "Other", "KICK y");
        CHECK_EQ(s.recentActions().size(), (size_t)2);
        CHECK_EQ(s.recentActions(10, "1").size(), (size_t)1);
        CHECK_EQ(s.recentActions()[0]["text"].asStr(), "KICK y");
        StoreStats st = s.stats();
        CHECK_EQ(st.messages, (size_t)6);
        CHECK_EQ(st.notes, (size_t)2);
        CHECK_EQ(st.actions, (size_t)2);
        s.flush();
    }
    // everything survives a restart, including edits and the deleted flag
    {
        Store s(dir);
        CHECK_EQ(s.messageCount(), (size_t)6);
        CHECK(s.getMessage("102")["deleted"].asBool());
        CHECK_EQ(s.getMessage("101")["content"].asStr(), "changed");
        CHECK_EQ(s.listNotes("1", "5").size(), (size_t)1);
        CHECK_EQ(s.recentActions().size(), (size_t)2);
        CHECK_EQ(s.addNote("1", "7", "z", "n", "x")["id"].asInt() > 0, true);
        s.vacuum();
        CHECK_EQ(s.messageCount(), (size_t)6);
        CHECK(s.getMessage("102")["deleted"].asBool());
        std::string dest = s.backupTo(td.file("bk"));
        CHECK(fileExists(pathJoin(dest, "settings.json")) || !listFiles(dest).empty());
        CHECK_EQ(s.deleteMessagesOf("2"), (size_t)1);
        CHECK_EQ(s.messageCount(), (size_t)5);
        CHECK_EQ(s.deleteOldMessages(1), (size_t)0);
        CHECK(s.deleteOldMessages(1) == 0);
        s.clearActions();
        CHECK_EQ(s.recentActions().size(), (size_t)0);
    }
    {
        Store s(dir);
        CHECK_EQ(s.recentActions().size(), (size_t)0);
        CHECK_EQ(s.messageCount(), (size_t)5);
    }
}

TEST(store_survives_damaged_files) {
    TempDir td;
    std::string dir = td.file("db");
    makeDirs(dir);
    writeFile(pathJoin(dir, "settings.json"), "{not json");
    writeFile(pathJoin(dir, "cases.json"), "[1,2");
    writeFile(
        pathJoin(dir, "messages.jsonl"),
        "garbage\n{\"id\":\"1\",\"guild_id\":\"1\",\"ts\":\"2020-01-01T00:00:00Z\",\"content\":\"ok\"}\n{broken");
    Store s(dir);
    CHECK_EQ(s.caseCount("1"), (size_t)0);
    CHECK_EQ(s.messageCount(), (size_t)1);
    CaseInput c;
    c.userId = "1";
    c.action = "warn";
    CHECK_EQ(s.addCase("1", c)["case_no"].asInt(), 1LL);
    s.setGs("1", "a", 1);
    CHECK_EQ(s.getGs("1", "a").asInt(), 1LL);
}

TEST(store_old_messages_are_cleaned_by_age) {
    TempDir td;
    Store s(td.file("db"));
    s.saveMessage(jobj({{"id", "1"},
                        {"guild_id", "1"},
                        {"channel_id", "2"},
                        {"ts", isoUtc(nowSec() - 40 * 86400.0)},
                        {"content", "old"}}));
    s.saveMessage(jobj({{"id", "2"},
                        {"guild_id", "1"},
                        {"channel_id", "2"},
                        {"ts", isoUtc(nowSec() - 2 * 86400.0)},
                        {"content", "newer"}}));
    CHECK_EQ(s.deleteOldMessages(30), (size_t)1);
    CHECK_EQ(s.messageCount(), (size_t)1);
    CHECK(s.getMessage("1").isNull());
    CHECK(s.getMessage("2").isObj());
}
