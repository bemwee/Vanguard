#include "t.h"
#include "testutil.h"
#include "../src/core/restore.h"
using namespace vg;

// a source server with categories, channels of several kinds, roles and members
static void buildSource(fake::Discord& d) {
    d.addGuild("1", "Old Server", "50");
    d.addRole("1", "11", "Admin", 3, "8");
    d.addRole("1", "12", "Mod", 2, "1024");
    d.addRole("1", "13", "Member", 1, "0");
    Json bot = d.addRole("1", "14", "BotRole", 4);
    d.guilds["1"].roles.back()["managed"] = true;
    d.addChannel("1", "100", "INFO", 4, "", 0);
    d.addChannel("1", "101", "VOICE", 4, "", 1);
    Json ann = d.addChannel("1", "110", "news", 5, "100", 0);
    d.guilds["1"].channels.back()["topic"] = "Big news";
    d.addChannel("1", "111", "rules", 0, "100", 1);
    d.guilds["1"].channels.back()["rate_limit_per_user"] = 10;
    d.guilds["1"].channels.back()["nsfw"] = true;
    d.addChannel("1", "120", "General", 2, "101", 0);
    d.guilds["1"].channels.back()["bitrate"] = 384000;
    d.guilds["1"].channels.back()["user_limit"] = 5;
    d.addChannel("1", "121", "stage", 13, "101", 1);
    d.addChannel("1", "130", "lobby", 0, "", 2);
    d.addMember("1", "201", "alice", {"11", "13"}, false, "Ali");
    d.addMember("1", "202", "bob", {"12"});
    d.addMember("1", "203", "carol", {"13"});
    d.addMember("1", "204", "botty", {}, true);
    d.addMember("1", "205", "dave", {});
    for (const char* u : {"201", "202", "203", "205"})
        d.addLogin(u, std::string("acc") + u, std::string("ref") + u);
    d.mkUser("206", "erin");
}

static void buildTarget(fake::Discord& d) {
    d.addGuild("2", "New Server", "50");
    d.addMember("2", "900", "RestoreBot", {}, true);
}

static std::set<std::string> allChannelIds(const Json& snap) {
    std::set<std::string> s;
    for (auto& c : snap["channels"].arr())
        s.insert(c["id"].text());
    return s;
}

TEST(snapshot_take_save_load) {
    fake::Discord d;
    buildSource(d);
    TestApi t(d);
    TempDir td;
    Json snap = takeSnapshot(t.api, "1");
    CHECK_EQ(snap["guild"]["name"].asStr(), "Old Server");
    CHECK_EQ(snap["channels"].size(), (size_t)7);
    CHECK_EQ(snap["roles"].size(), (size_t)5);
    CHECK_EQ(snap["members"].size(), (size_t)5);
    // categories first
    CHECK_EQ(snap["channels"].at(0)["type"].asInt(), 4);
    CHECK_EQ(snap["channels"].at(1)["type"].asInt(), 4);
    CHECK(snap["members"].at(0)["roles"].at(0).isStr());
    std::string f = saveSnapshot(td.path, snap);
    CHECK(fileExists(f));
    CHECK(contains(f, "1_Old_Server_"));
    Json back = loadSnapshot(f);
    CHECK(back == snap);
    auto list = listSnapshots(td.path);
    CHECK_EQ(list.size(), (size_t)1);
    CHECK_EQ(list[0].name, "Old Server");
    CHECK_EQ(list[0].members, (size_t)5);
    writeFile(pathJoin(pathJoin(td.path, "snapshots"), "junk.json"), "{nope");
    writeFile(pathJoin(pathJoin(td.path, "snapshots"), "other.json"), "{\"a\":1}");
    // damaged / foreign files are skipped
    CHECK_EQ(listSnapshots(td.path).size(), (size_t)1);
    bool threw = false;
    try {
        loadSnapshot(pathJoin(pathJoin(td.path, "snapshots"), "other.json"));
    } catch (const UserError& e) {
        threw = contains(e.what(), "isn't a Vanguard snapshot");
    }
    CHECK(threw);
}

TEST(snapshot_members_intent_off) {
    fake::Discord d;
    buildSource(d);
    d.memberReadStatus = 403;
    TestApi t(d);
    std::vector<std::string> logs;
    Json snap = takeSnapshot(t.api, "1", nullptr, [&](const std::string& l, const std::string& x) {
        logs.push_back(l + ":" + x);
    });
    CHECK_EQ(snap["members"].size(), (size_t)0);
    CHECK(!snap["members_error"].asStr().empty());
    CHECK_EQ(logs.size(), (size_t)1);
    CHECK(contains(logs[0], "Server Members Intent"));
    CHECK_EQ(snap["channels"].size(), (size_t)7);
}

TEST(copy_roles_creates_missing_only) {
    // lower-case match
    fake::Discord d;
    buildSource(d);
    buildTarget(d);
    d.addRole("2", "900", "mod", 1);
    TestApi t(d);
    Json snap = takeSnapshot(t.api, "1");
    auto rep = copyRoles(t.api, snap, "2");
    // by position, @everyone/managed/existing skipped
    CHECK_EQ(rep.created.size(), (size_t)2);
    CHECK_EQ(rep.created[0], "Member");
    CHECK_EQ(rep.created[1], "Admin");
    CHECK_EQ(rep.skipped, (long long)3);
    CHECK_EQ(d.guilds["2"].roles.size(), (size_t)4);
    // safe to run twice
    auto again = copyRoles(t.api, snap, "2");
    CHECK_EQ(again.created.size(), (size_t)0);
    CHECK_EQ(d.guilds["2"].roles.size(), (size_t)4);
}

TEST(copy_roles_dry_and_denied) {
    fake::Discord d;
    buildSource(d);
    buildTarget(d);
    TestApi t(d);
    Json snap = takeSnapshot(t.api, "1");
    auto dry = copyRoles(t.api, snap, "2", nullptr, nullptr, true);
    CHECK_EQ(dry.created.size(), (size_t)3);
    CHECK_EQ(d.guilds["2"].roles.size(), (size_t)1);
    d.guilds["2"].botMayManageRoles = false;
    std::vector<std::string> logs;
    auto rep = copyRoles(t.api, snap, "2", nullptr,
                         [&](const std::string& l, const std::string& x) { logs.push_back(l); });
    // stopped after the first refusal
    CHECK_EQ(rep.created.size(), (size_t)0);
    CHECK_EQ(rep.failed.size(), (size_t)1);
    CHECK_EQ(d.count("POST /guilds/2/roles"), 1);
}

TEST(copy_channels_all_and_twice) {
    fake::Discord d;
    buildSource(d);
    buildTarget(d);
    TestApi t(d);
    Json snap = takeSnapshot(t.api, "1");
    auto rep = copyChannels(t.api, snap, "2", allChannelIds(snap));
    CHECK_EQ(rep.created.size(), (size_t)7);
    CHECK_EQ(rep.failed.size(), (size_t)0);
    CHECK_EQ(d.guilds["2"].channels.size(), (size_t)7);
    auto& ch = d.guilds["2"].channels;
    std::map<std::string, Json> by;
    for (auto& c : ch)
        by[c["name"].asStr()] = c;
    CHECK_EQ(by["news"]["parent_id"].asStr(), by["INFO"]["id"].asStr());
    CHECK_EQ(by["General"]["parent_id"].asStr(), by["VOICE"]["id"].asStr());
    CHECK(!by["lobby"].has("parent_id"));
    CHECK_EQ(by["news"]["topic"].asStr(), "Big news");
    CHECK(by["rules"]["nsfw"].asBool());
    CHECK_EQ(by["rules"]["rate_limit_per_user"].asInt(), 10);
    // capped for non-boosted servers
    CHECK_EQ(by["General"]["bitrate"].asInt(), 96000);
    CHECK_EQ(by["General"]["user_limit"].asInt(), 5);
    auto again = copyChannels(t.api, snap, "2", allChannelIds(snap));
    CHECK_EQ(again.created.size(), (size_t)0);
    CHECK_EQ(again.existing.size(), (size_t)7);
    CHECK_EQ(d.guilds["2"].channels.size(), (size_t)7);
}

TEST(copy_channels_pulls_in_category_and_reuses_existing) {
    fake::Discord d;
    buildSource(d);
    buildTarget(d);
    TestApi t(d);
    Json snap = takeSnapshot(t.api, "1");
    // same name as INFO, different case -> reused
    d.addChannel("2", "5000", "info", 4);
    std::vector<std::string> logs;
    auto rep = copyChannels(t.api, snap, "2", {"111"}, nullptr,
                            [&](const std::string& l, const std::string& x) { logs.push_back(x); });
    CHECK_EQ(rep.total, (size_t)2);
    CHECK_EQ(rep.existing.size(), (size_t)1);
    CHECK_EQ(rep.created.size(), (size_t)1);
    CHECK_EQ(d.guilds["2"].channels.size(), (size_t)2);
    CHECK_EQ(d.guilds["2"].channels.back()["parent_id"].asStr(), "5000");
    bool told = false;
    for (auto& l : logs)
        if (contains(l, "Category 'INFO' will be created too"))
            told = true;
    CHECK(told);
}

TEST(copy_channels_fallback_non_community) {
    fake::Discord d;
    buildSource(d);
    buildTarget(d);
    d.guilds["2"].communityServer = false;
    TestApi t(d);
    Json snap = takeSnapshot(t.api, "1");
    std::vector<std::string> logs;
    auto rep = copyChannels(t.api, snap, "2", allChannelIds(snap), nullptr,
                            [&](const std::string& l, const std::string& x) {
                                if (l == "warn")
                                    logs.push_back(x);
                            });
    CHECK_EQ(rep.created.size(), (size_t)7);
    CHECK_EQ(rep.failed.size(), (size_t)0);
    std::map<std::string, long long> type;
    for (auto& c : d.guilds["2"].channels)
        type[c["name"].asStr()] = c["type"].asInt();
    CHECK_EQ(type["news"], 0);
    CHECK_EQ(type["stage"], 2);
    CHECK_EQ(logs.size(), (size_t)2);
}

TEST(copy_channels_dry_denied_cancel) {
    fake::Discord d;
    buildSource(d);
    buildTarget(d);
    TestApi t(d);
    Json snap = takeSnapshot(t.api, "1");
    auto dry = copyChannels(t.api, snap, "2", allChannelIds(snap), nullptr, nullptr, true);
    CHECK_EQ(dry.created.size(), (size_t)7);
    CHECK_EQ(d.guilds["2"].channels.size(), (size_t)0);
    CHECK_EQ(d.count("POST /guilds/2/channels"), 0);
    d.guilds["2"].botMayManageChannels = false;
    auto den = copyChannels(t.api, snap, "2", allChannelIds(snap));
    // stopped at the first 403
    CHECK_EQ(den.created.size(), (size_t)0);
    CHECK_EQ(den.failed.size(), (size_t)1);
    CHECK_EQ(d.count("POST /guilds/2/channels"), 1);
    d.guilds["2"].botMayManageChannels = true;
    Flag f;
    t.api.cancel = &f;
    int seen = 0;
    auto cut = copyChannels(t.api, snap, "2", allChannelIds(snap),
                            [&](long long done, long long, const std::string&) {
                                if (done >= 2 && !seen++)
                                    f.set();
                            });
    CHECK(cut.cancelled);
    CHECK(cut.created.size() < 7);
    CHECK(cut.created.size() >= 2);
}

TEST(pull_members_happy_path_with_roles_and_nicks) {
    fake::Discord d;
    buildSource(d);
    buildTarget(d);
    TestApi t(d);
    Json snap = takeSnapshot(t.api, "1");
    TempDir td;
    TokenStore store(td.file("l.json"));
    store.importText("201,acc201,ref201\n202,acc202,ref202\n203,acc203,ref203\n");
    copyRoles(t.api, snap, "2");
    PullOptions o;
    o.delaySeconds = 1.1;
    auto rep = pullMembers(t.api, store, d.clientId, d.clientSecret, snap, "2",
                           {"201", "202", "203", "204", "205", "206"}, o);
    CHECK_EQ(rep.count("added"), 3);
    CHECK_EQ(rep.count("bot"), 1);
    CHECK_EQ(rep.count("no_login"), 2);
    CHECK_EQ(rep.results.size(), (size_t)6);
    auto& g = d.guilds["2"];
    CHECK(g.members.count("201") && g.members.count("202") && g.members.count("203"));
    CHECK(!g.members.count("204") && !g.members.count("205"));
    CHECK_EQ(g.members["201"]["nick"].asStr(), "Ali");
    CHECK_EQ(g.members["201"]["roles"].size(), (size_t)2);
    // waited between additions
    CHECK(t.slept >= 3.3);
    auto again = pullMembers(t.api, store, d.clientId, d.clientSecret, snap, "2", {"201", "202"}, o);
    CHECK_EQ(again.count("already"), 2);
    CHECK_EQ(again.count("added"), 0);
}

TEST(pull_members_dry_run_and_options) {
    fake::Discord d;
    buildSource(d);
    buildTarget(d);
    TestApi t(d);
    Json snap = takeSnapshot(t.api, "1");
    TempDir td;
    TokenStore store(td.file("l.json"));
    store.importText("201,acc201,ref201\n");
    auto dry = pullMembers(t.api, store, d.clientId, d.clientSecret, snap, "2", {"201"}, PullOptions(),
                           nullptr, nullptr, true);
    CHECK_EQ(dry.count("would_add"), 1);
    CHECK_EQ(d.guilds["2"].members.count("201"), (size_t)0);
    CHECK_EQ(d.count("PUT /guilds/2/members/201"), 0);
    PullOptions o;
    o.copyNicknames = false;
    o.copyRoles = false;
    pullMembers(t.api, store, d.clientId, d.clientSecret, snap, "2", {"201"}, o);
    CHECK(!d.guilds["2"].members["201"].has("nick"));
    CHECK_EQ(d.guilds["2"].members["201"]["roles"].size(), (size_t)0);
}

TEST(pull_members_expired_login_refreshes_or_invalidates) {
    fake::Discord d;
    buildSource(d);
    buildTarget(d);
    TestApi t(d);
    Json snap = takeSnapshot(t.api, "1");
    TempDir td;
    TokenStore store(td.file("l.json"));
    store.importText("201,acc201,ref201\n202,acc202,ref202\n203,acc203,ref203\n");
    // Discord says this access token is stale -> refresh once and retry
    d.invalidAccess.insert("acc201");
    // stale AND the refresh is refused -> must verify again
    d.invalidAccess.insert("acc202");
    d.refreshTokens.erase("ref202");
    auto rep = pullMembers(t.api, store, d.clientId, d.clientSecret, snap, "2", {"201", "202", "203"},
                           PullOptions());
    CHECK_EQ(rep.count("added"), 2);
    CHECK_EQ(rep.count("login_expired"), 1);
    CHECK(d.guilds["2"].members.count("201"));
    CHECK(!d.guilds["2"].members.count("202"));
    CHECK(!store.usable("202"));
    CHECK(store.usable("201"));
    CHECK_EQ(rep.results[1].result, "login_expired");
}

TEST(pull_members_permission_fallbacks_and_aborts) {
    fake::Discord d;
    buildSource(d);
    buildTarget(d);
    TestApi t(d);
    Json snap = takeSnapshot(t.api, "1");
    TempDir td;
    TokenStore store(td.file("l.json"));
    store.importText("201,acc201,ref201\n202,acc202,ref202\n203,acc203,ref203\n205,acc205,ref205\n");
    copyRoles(t.api, snap, "2");
    // can add, but can't set nicknames/roles -> added plainly, warned once
    fake::Discord& dd = d;
    dd.guilds["2"].botMayManageRoles = false;
    std::vector<std::string> logs;
    auto rep = pullMembers(t.api, store, d.clientId, d.clientSecret, snap, "2", {"201", "202"}, PullOptions(),
                           nullptr, [&](const std::string& l, const std::string& x) {
                               if (l == "warn")
                                   logs.push_back(x);
                           });
    CHECK_EQ(rep.count("added"), 2);
    CHECK_EQ(logs.size(), (size_t)1);
    CHECK(contains(logs[0], "can't set roles/nicknames"));
    // banned member -> recorded and the run continues
    d.guilds["2"].botMayManageRoles = true;
    d.mkUser("203", "carol");
    d.guilds["2"].bans["203"] = "spam";
    auto rep2 =
        pullMembers(t.api, store, d.clientId, d.clientSecret, snap, "2", {"203", "205"}, PullOptions());
    CHECK_EQ(rep2.count("banned"), 1);
    CHECK_EQ(rep2.count("added"), 1);
    CHECK_EQ(rep2.aborted, "");
    // the bot can't add anyone -> blocked + stop the run
    d.guilds["2"].members.erase("205");
    d.guilds["2"].botMayAdd = false;
    auto rep3 =
        pullMembers(t.api, store, d.clientId, d.clientSecret, snap, "2", {"205", "201"}, PullOptions());
    CHECK_EQ(rep3.count("blocked"), 1);
    CHECK(contains(rep3.aborted, "Create Invite"));
    CHECK_EQ(rep3.results.size(), (size_t)1);
}

TEST(pull_members_cancel_and_429_abort) {
    fake::Discord d;
    buildSource(d);
    buildTarget(d);
    TestApi t(d);
    Json snap = takeSnapshot(t.api, "1");
    TempDir td;
    TokenStore store(td.file("l.json"));
    store.importText("201,acc201,ref201\n202,acc202,ref202\n203,acc203,ref203\n");
    Flag f;
    t.api.cancel = &f;
    auto rep = pullMembers(t.api, store, d.clientId, d.clientSecret, snap, "2", {"201", "202", "203"},
                           PullOptions(), [&](long long done, long long, const std::string&) {
                               if (done == 1)
                                   f.set();
                           });
    CHECK(rep.cancelled);
    CHECK_EQ(rep.count("added"), 1);
    CHECK(!d.guilds["2"].members.count("202"));
    f.clear();
    t.api.maxRetries = 2;
    d.force429 = 50;
    auto rep2 = pullMembers(t.api, store, d.clientId, d.clientSecret, snap, "2", {"202"}, PullOptions());
    CHECK(contains(rep2.aborted, "rate-limiting"));
}

TEST(pull_members_bad_bot_token_aborts) {
    fake::Discord d;
    buildSource(d);
    buildTarget(d);
    TestApi t(d);
    Json snap = takeSnapshot(t.api, "1");
    TempDir td;
    TokenStore store(td.file("l.json"));
    store.importText("201,acc201,ref201\n202,acc202,ref202\n");
    t.api.token = "revoked";
    auto rep =
        pullMembers(t.api, store, d.clientId, d.clientSecret, snap, "2", {"201", "202"}, PullOptions());
    // the member's login is NOT blamed
    CHECK(contains(rep.aborted, "bot token"));
    CHECK(store.usable("201"));
}

TEST(csv_reports_are_formula_safe) {
    fake::Discord d;
    buildSource(d);
    TestApi t(d);
    Json snap = takeSnapshot(t.api, "1");
    TempDir td;
    TokenStore store(td.file("l.json"));
    store.importText("201,a,r\n");
    std::vector<MemberResult> rs = {{"1", "=HYPERLINK(\"x\")", "added", ""},
                                    {"2", "plain, name", "failed", "+bad"}};
    std::string f = writeReportCsv(td.path, rs);
    std::string txt;
    readFile(f, txt);
    CHECK(startsWith(txt,
                     "\xEF\xBB\xBF"
                     "user_id,name,result,detail\r\n"));
    CHECK(contains(txt, "\"'=HYPERLINK(\"\"x\"\")\""));
    CHECK(contains(txt, "\"plain, name\""));
    CHECK(contains(txt, "'+bad"));
    auto un = exportUnverifiedCsv(td.path, snap, store);
    // 202, 203, 205 (201 verified, 204 is a bot)
    CHECK_EQ(un.second, 3);
    std::set<std::string> only = {"202"};
    CHECK_EQ(exportUnverifiedCsv(td.path, snap, store, &only).second, 1);
}
