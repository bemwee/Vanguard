// test_controller.cpp - the whole app without a screen: every action the pages call, driven against the fake
// Discord and GitHub.
#include "t.h"
#include "ctlrig.h"
using namespace vg;
using crig::Rig;

static bool has(const Json& arr, const char* key, const std::string& val) {
    for (const Json& x : arr.arr()) {
        if (x[key].asStr() == val)
            return true;
    }
    return false;
}

static Json rowFor(const Json& rows, const std::string& id) {
    for (const Json& r : rows.arr()) {
        if (r["id"].asStr() == id)
            return r;
    }
    return Json();
}

static std::string errOf(Rig& r, const std::string& name, const Json& p = Json::object()) {
    try {
        r.c->call(name, p);
    } catch (const UserError& e) {
        return e.what();
    } catch (const ApiError& e) {
        return e.what();
    }
    return "<no error>";
}

TEST(ctl_action_table_is_complete) {
    std::vector<std::string> names = Controller::actionNames();
    std::set<std::string> uniq(names.begin(), names.end());
    // no name twice
    CHECK_EQ(uniq.size(), names.size());
    for (const char* n : {"app.state",
                          "app.connect",
                          "app.setSource",
                          "app.setTarget",
                          "app.channels",
                          "app.members",
                          "app.copyChannels",
                          "app.pullMembers",
                          "app.cancel",
                          "app.startVerify",
                          "app.activate",
                          "app.news",
                          "app.updateCheck",
                          "app.updateInstall",
                          "app.restart",
                          "app.setCfg",
                          "app.setSecret",
                          "owner.save",
                          "owner.keys",
                          "owner.broadcast",
                          "owner.ban",
                          "owner.unban",
                          "owner.publish",
                          "status",
                          "start",
                          "stop",
                          "guilds"})
        CHECK(uniq.count(n) > 0);
    CHECK(errOf(*std::unique_ptr<Rig>(new Rig(false)), "app.nope") == "Unknown action.");
}

TEST(ctl_fresh_state) {
    Rig r(false);
    Json s = r.st();
    CHECK_EQ(s["version"].asStr(), VG_VERSION);
    CHECK_EQ(s["machine_id"].asStr(), "VM-AAAAAAAAAAAA");
    CHECK_EQ(s["banned"].asStr(), "");
    CHECK(!s["connected"].asBool());
    CHECK_EQ(s["busy"].asStr(), "");
    CHECK_EQ(s["guilds"].size(), 0u);
    CHECK(s["snap"].isNull());
    CHECK(!s["license"]["active"].asBool());
    CHECK(!s["owner"]["visible"].asBool());
    CHECK(!s["owner"]["loaded"].asBool());
    CHECK_EQ(s["news"]["unread"].asInt(), 0);
    CHECK(!s["update"]["available"].asBool());
    CHECK(!s["cfg"]["has_bot_token"].asBool());
    CHECK_EQ(s["cfg"]["redirect_uri"].asStr(), "http://localhost:8765/callback");
    CHECK_EQ(s["member_counts"].at(2).asInt(), 0);
    CHECK_EQ(s["channel_counts"].at(1).asInt(), 0);
}

TEST(ctl_secrets_are_rules_and_never_shown) {
    Rig r(false);
    CHECK(contains(errOf(r, "app.setSecret", jobj({{"name", "license_key"}, {"value", "x"}})),
                   "Unknown secret"));
    CHECK(contains(errOf(r, "app.setSecret", jobj({{"name", "bot_token"}, {"value", "abc def"}})), "space"));
    std::string tok = "made-up-test-value-not-a-real-bot-token";
    r.call("app.setSecret", jobj({{"name", "bot_token"}, {"value", "  \"Bot " + tok + "\" "}}));
    // quotes, the word Bot and spaces around it are removed
    CHECK_EQ(r.cfg.secretGet("bot_token"), tok);
    r.call("app.setSecret", jobj({{"name", "client_secret"}, {"value", "shh-secret"}}));
    Json s = r.st();
    CHECK(s["cfg"]["has_bot_token"].asBool());
    CHECK(s["cfg"]["has_client_secret"].asBool());
    std::string all = s.dump();
    CHECK(!contains(all, tok));
    // the screen's state never holds a secret
    CHECK(!contains(all, "shh-secret"));
    r.call("app.setSecret", jobj({{"name", "bot_token"}, {"value", "short"}}));
    CHECK(r.logHas("doesn't look like a bot token"));
    r.call("app.setSecret", jobj({{"name", "bot_token"}, {"value", ""}}));
    CHECK(!r.st()["cfg"]["has_bot_token"].asBool());
}

TEST(ctl_set_cfg_whitelist_and_checks) {
    Rig r(false);
    r.call("app.setCfg", jobj({{"key", "options.dry_run"}, {"value", true}}));
    CHECK(r.cfg.flag("options.dry_run"));
    r.call("app.setCfg", jobj({{"key", "ui.theme"}, {"value", "ocean"}}));
    r.call("app.setCfg", jobj({{"key", "client_id"}, {"value", " 123456789012345678 "}}));
    CHECK_EQ(r.cfg.str("client_id"), "123456789012345678");
    CHECK(contains(errOf(r, "app.setCfg", jobj({{"key", "client_id"}, {"value", "abc"}})),
                   "Client ID is a number"));
    for (const char* k : {"secrets.bot_token", "version", "source", "target_guild", "channels_excluded",
                          "options..x", "nope"})
        CHECK(contains(errOf(r, "app.setCfg", jobj({{"key", k}, {"value", "x"}})), "can't be changed"));
    CHECK(contains(errOf(r, "app.setCfg", jobj({{"key", "callback_port"}, {"value", 80}})),
                   "between 1024 and 65535"));
    CHECK(contains(errOf(r, "app.setCfg", jobj({{"key", "callback_port"}, {"value", "9000"}})),
                   "between 1024 and 65535"));
    // wrong kind of value for that setting
    CHECK(contains(errOf(r, "app.setCfg", jobj({{"key", "options.dry_run"}, {"value", "yes"}})),
                   "isn't allowed"));
    r.call("app.setCfg", jobj({{"key", "callback_port"}, {"value", 9100}}));
    CHECK_EQ(r.cfg.num("callback_port"), 9100);
    // the screen sees the change straight away
    CHECK_EQ(r.st()["cfg"]["options"]["dry_run"].asBool(), true);
    r.call("app.resetSettings");
    CHECK(!r.cfg.flag("options.dry_run"));
    CHECK_EQ(r.cfg.num("callback_port"), 8765);
}

TEST(ctl_connect_reads_servers) {
    Rig r;
    CHECK(!r.call("app.copyChannels")["started"].asBool());
    // not connected: said in words, nothing thrown
    CHECK(r.logHas("Connect your bot first"));
    Json started = r.call("app.connect");
    // no token yet: logged, nothing crashes
    r.c->settle();
    CHECK(r.logHas("Paste your bot token"));
    r.connect();
    Json s = r.st();
    CHECK(s["connected"].asBool());
    CHECK_EQ(s["bot_name"].asStr(), "RestoreBot");
    CHECK_EQ(s["guilds"].size(), 2u);
    CHECK(has(s["guilds"], "name", "Old Server"));
    CHECK(has(s["guilds"], "name", "New Server"));
    // taken from the bot's application
    CHECK_EQ(r.cfg.str("client_id"), r.d.clientId);
    Json opts = r.call("app.sourceOptions");
    CHECK_EQ(opts.size(), 2u);
    CHECK_EQ(opts.at(0)["key"].asStr(), "guild:1");
    CHECK(contains(opts.at(0)["label"].asStr(), "Old Server"));
    (void)started;
}

TEST(ctl_bad_token_is_a_friendly_error) {
    Rig r;
    r.cfg.secretSet("bot_token", "WRONG.TOKEN.HERE");
    r.call("app.connect");
    r.c->settle();
    CHECK(!r.st()["connected"].asBool());
    CHECK(r.logHas("Connect:"));
    CHECK_EQ(r.st()["busy"].asStr(), "");
    r.connect();
    // a good token afterwards works
    CHECK(r.st()["connected"].asBool());
}

TEST(ctl_source_and_target_load) {
    Rig r;
    r.connect();
    r.call("app.setSource", jobj({{"key", "guild:1"}}));
    r.call("app.setTarget", jobj({{"gid", "2"}}));
    r.c->settle();
    Json s = r.st();
    CHECK_EQ(s["snap"]["name"].asStr(), "Old Server");
    CHECK_EQ(s["snap"]["channels"].asInt(), 6);
    CHECK_EQ(s["snap"]["members"].asInt(), 5);
    CHECK_EQ(s["snap"]["label"].asStr(), "live");
    CHECK(s["target_loaded"].asBool());
    CHECK_EQ(s["target_channels"].asInt(), 0);
    CHECK_EQ(s["channel_counts"].at(0).asInt(), 6);
    CHECK_EQ(s["channel_counts"].at(1).asInt(), 6);
    CHECK_EQ(s["member_counts"].at(2).asInt(), 5);
    // everybody, verified
    CHECK_EQ(s["member_counts"].at(1).asInt(), 3);
    CHECK_EQ(r.cfg.str("source"), "guild:1");
    // auto-saved a copy of the live server
    CHECK_EQ(listSnapshots(r.home()).size(), 1u);
    r.call("app.setSource", jobj({{"key", "bogus"}}));
    r.c->settle();
    CHECK(r.logHas("Unknown source"));
}

TEST(ctl_channels_view_ticks_and_filter) {
    Rig r;
    r.ready();
    Json rows = r.call("app.channels");
    CHECK_EQ(rows.size(), 6u);
    // loose channels first
    CHECK_EQ(rows.at(0)["id"].asStr(), "130");
    CHECK_EQ(rowFor(rows, "100")["is_cat"].asBool(), true);
    CHECK_EQ(rowFor(rows, "110")["depth"].asInt(), 1);
    CHECK_EQ(rowFor(rows, "110")["type_name"].asStr(), "Announcement");
    CHECK(rowFor(rows, "130")["included"].asBool());
    CHECK(rowFor(rows, "130")["in_target"].isBool() && !rowFor(rows, "130")["in_target"].asBool());
    Json f = r.call("app.channels", jobj({{"filter", "RUL"}}));
    CHECK_EQ(f.size(), 2u);
    CHECK_EQ(f.at(0)["id"].asStr(), "100");
    // the match plus its category
    CHECK_EQ(f.at(1)["id"].asStr(), "111");
    // un-ticking a category un-ticks everything inside it
    Json changed = r.call("app.setChannel", jobj({{"id", "100"}, {"on", false}}));
    CHECK_EQ(changed.size(), 3u);
    rows = r.call("app.channels");
    CHECK(!rowFor(rows, "100")["included"].asBool());
    CHECK(!rowFor(rows, "110")["included"].asBool());
    CHECK(!rowFor(rows, "111")["included"].asBool());
    CHECK(rowFor(rows, "101")["included"].asBool());
    CHECK_EQ(r.st()["channel_counts"].at(0).asInt(), 3);
    // unknown id: nothing happens
    CHECK_EQ(r.call("app.setChannel", jobj({{"id", "999"}, {"on", false}})).size(), 0u);
    r.call("app.setChannels", jobj({{"on", false}}));
    CHECK_EQ(r.st()["channel_counts"].at(0).asInt(), 0);
    r.call("app.setChannels", jobj({{"on", true}, {"ids", jarr({"130", "131"})}}));
    CHECK_EQ(r.st()["channel_counts"].at(0).asInt(), 1);
    r.call("app.setChannels", jobj({{"on", true}}));
    CHECK_EQ(r.st()["channel_counts"].at(0).asInt(), 6);
    // the ticks belong to the server they were made on: a different source starts fresh
    r.d.addGuild("3", "Third");
    r.d.addChannel("3", "300", "x");
    r.call("app.setChannel", jobj({{"id", "130"}, {"on", false}}));
    r.call("app.refreshGuilds");
    r.c->settle();
    r.call("app.setSource", jobj({{"key", "guild:3"}}));
    r.c->settle();
    CHECK_EQ(r.st()["channel_counts"].at(0).asInt(), 1);
    r.call("app.setSource", jobj({{"key", "guild:1"}}));
    r.c->settle();
    CHECK_EQ(r.st()["channel_counts"].at(0).asInt(), 5);
}

TEST(ctl_copy_channels_end_to_end) {
    Rig r;
    r.ready();
    CHECK(contains(r.call("app.describe", jobj({{"what", "channels"}}))["text"].asStr(),
                   "Create 6 ticked channel(s) from 'Old Server' in 'New Server'"));
    // leave lobby out
    r.call("app.setChannel", jobj({{"id", "130"}, {"on", false}}));
    CHECK_EQ(r.call("app.preflight", jobj({{"what", "channels"}}))["why"].asStr(), "");
    // a dry run changes nothing
    Json dry = r.call("app.copyChannels", jobj({{"dry", true}}));
    CHECK(dry["started"].asBool());
    r.c->settle();
    CHECK_EQ(r.d.guilds["2"].channels.size(), 0u);
    Json rep = r.st()["report"];
    CHECK_EQ(rep["kind"].asStr(), "channels");
    CHECK(rep["dry"].asBool());
    CHECK_EQ(rep["created"].size(), 5u);
    // the real thing
    r.call("app.copyChannels", jobj({{"dry", false}}));
    r.c->settle();
    CHECK_EQ(r.d.guilds["2"].channels.size(), 5u);
    rep = r.st()["report"];
    CHECK(!rep["dry"].asBool());
    CHECK_EQ(rep["created"].size(), 5u);
    CHECK_EQ(rep["existing"].size(), 0u);
    CHECK_EQ(rep["failed"].size(), 0u);
    CHECK_EQ(r.st()["target_channels"].asInt(), 5);
    Json rows = r.call("app.channels");
    CHECK(rowFor(rows, "111")["in_target"].asBool());
    // "already there" marks
    CHECK(!rowFor(rows, "130")["in_target"].asBool());
    // running it again creates nothing new
    r.call("app.setChannels", jobj({{"on", true}}));
    r.call("app.copyChannels", jobj({{"dry", false}}));
    r.c->settle();
    // only lobby was missing
    CHECK_EQ(r.d.guilds["2"].channels.size(), 6u);
    CHECK_EQ(r.st()["report"]["existing"].size(), 5u);
    CHECK_EQ(r.st()["report"]["created"].size(), 1u);
    CHECK_EQ(r.st()["busy"].asStr(), "");
    CHECK(r.logHas("Channels: "));
}

TEST(ctl_preflight_says_what_is_missing) {
    Rig r;
    CHECK(contains(r.call("app.preflight", jobj({{"what", "channels"}}))["why"].asStr(), "Connect your bot"));
    r.connect();
    CHECK(contains(r.call("app.preflight", jobj({{"what", "channels"}}))["why"].asStr(), "Source"));
    r.call("app.setSource", jobj({{"key", "guild:1"}}));
    r.c->settle();
    CHECK(contains(r.call("app.preflight", jobj({{"what", "channels"}}))["why"].asStr(), "Target"));
    r.call("app.setTarget", jobj({{"gid", "1"}}));
    r.c->settle();
    CHECK(contains(r.call("app.preflight", jobj({{"what", "channels"}}))["why"].asStr(), "same server"));
    r.call("app.setTarget", jobj({{"gid", "2"}}));
    r.c->settle();
    r.call("app.setChannels", jobj({{"on", false}}));
    CHECK(contains(r.call("app.preflight", jobj({{"what", "channels"}}))["why"].asStr(),
                   "No channels are ticked"));
    CHECK(contains(r.call("app.preflight", jobj({{"what", "members"}}))["why"].asStr(), "Client Secret"));
    r.call("app.setSecret", jobj({{"name", "client_secret"}, {"value", "secret"}}));
    CHECK_EQ(r.call("app.preflight", jobj({{"what", "members"}}))["why"].asStr(), "");
    Json s = r.call("app.copyChannels");
    CHECK(!s["started"].asBool());
    CHECK(contains(s["why"].asStr(), "No channels"));
    CHECK_EQ(r.d.guilds["2"].channels.size(), 0u);
}

TEST(ctl_members_view_and_ticks) {
    Rig r;
    r.ready();
    Json v = r.call("app.members");
    CHECK_EQ(v["total"].asInt(), 5);
    CHECK_EQ(v["matching"].asInt(), 5);
    CHECK_EQ(v["rows"].size(), 5u);
    CHECK_EQ(rowFor(v["rows"], "201")["name"].asStr(), "Ali");
    CHECK_EQ(rowFor(v["rows"], "201")["status"].asStr(), "verified");
    CHECK_EQ(rowFor(v["rows"], "205")["status"].asStr(), "not_verified");
    CHECK_EQ(rowFor(v["rows"], "204")["status"].asStr(), "bot");
    CHECK_EQ(rowFor(v["rows"], "205")["status_text"].asStr(), "Not verified");
    CHECK_EQ(r.call("app.members", jobj({{"status", "verified"}}))["matching"].asInt(), 3);
    CHECK_EQ(r.call("app.members", jobj({{"text", "BOB"}}))["matching"].asInt(), 1);
    CHECK_EQ(r.call("app.members", jobj({{"text", "203"}}))["matching"].asInt(), 1);
    CHECK_EQ(r.call("app.members", jobj({{"limit", 2}}))["rows"].size(), 2u);
    CHECK_EQ(r.call("app.members", jobj({{"limit", 2}}))["matching"].asInt(), 5);
    // ticked and verified
    CHECK_EQ(r.st()["member_counts"].at(0).asInt(), 3);
    r.call("app.setMember", jobj({{"id", "202"}, {"on", false}}));
    CHECK_EQ(r.st()["member_counts"].at(0).asInt(), 2);
    CHECK(!rowFor(r.call("app.members")["rows"], "202")["included"].asBool());
    r.call("app.setMembers", jobj({{"on", false}, {"status", "verified"}}));
    CHECK_EQ(r.st()["member_counts"].at(0).asInt(), 0);
    r.call("app.setMembers", jobj({{"on", true}}));
    CHECK_EQ(r.st()["member_counts"].at(0).asInt(), 3);
    // somebody who verified but isn't in the list still shows up (a missing member list never blocks anyone)
    r.d.addLogin("206", "acc206", "ref206");
    r.im().store.put("206", "acc206", "ref206", 604800, "erin");
    r.im().rev++;
    v = r.call("app.members");
    CHECK_EQ(v["total"].asInt(), 6);
    CHECK(rowFor(v["rows"], "206")["extra"].asBool());
    CHECK_EQ(rowFor(v["rows"], "206")["status"].asStr(), "verified");
}

TEST(ctl_pull_members_end_to_end) {
    Rig r;
    r.ready();
    r.noDelay();
    r.call("app.setSecret", jobj({{"name", "client_secret"}, {"value", r.d.clientSecret}}));
    // only verified, no bots
    CHECK_EQ(r.call("app.describe", jobj({{"what", "members"}}))["count"].asInt(), 3);
    Json dry = r.call("app.pullMembers", jobj({{"dry", true}}));
    CHECK(dry["started"].asBool());
    r.c->settle();
    // just the bot
    CHECK_EQ(r.d.guilds["2"].members.size(), 1u);
    Json rep = r.st()["report"];
    CHECK_EQ(rep["kind"].asStr(), "members");
    CHECK(rep["dry"].asBool());
    CHECK_EQ(rep["counts"]["would_add"].asInt(), 3);
    r.call("app.pullMembers", jobj({{"dry", false}}));
    r.c->settle();
    CHECK_EQ(r.d.guilds["2"].members.size(), 4u);
    rep = r.st()["report"];
    CHECK_EQ(rep["counts"]["added"].asInt(), 3);
    CHECK_EQ(rep["results"].size(), 3u);
    CHECK(!rep["csv"].asStr().empty());
    CHECK(fileExists(rep["csv"].asStr()));
    CHECK(r.d.guilds["2"].members.count("201") > 0);
    CHECK(r.d.guilds["2"].members.count("205") == 0);
    r.call("app.pullMembers", jobj({{"dry", false}}));
    // twice is safe
    r.c->settle();
    CHECK_EQ(r.st()["report"]["counts"]["already"].asInt(), 3);
    CHECK_EQ(r.d.guilds["2"].members.size(), 4u);
    CHECK(r.logHas("Done: "));
    // with "only verified" off, people who haven't verified are reported, never forced
    r.call("app.setCfg", jobj({{"key", "options.only_verified"}, {"value", false}}));
    r.call("app.pullMembers", jobj({{"dry", false}}));
    r.c->settle();
    CHECK(r.st()["report"]["counts"]["no_login"].asInt() >= 1);
    CHECK(r.d.guilds["2"].members.count("205") == 0);
}

TEST(ctl_pull_members_refuses_without_what_it_needs) {
    Rig r;
    r.ready();
    Json s = r.call("app.pullMembers", jobj({{"dry", false}}));
    CHECK(!s["started"].asBool());
    CHECK(contains(s["why"].asStr(), "Client Secret"));
    r.call("app.setSecret", jobj({{"name", "client_secret"}, {"value", "secret"}}));
    r.call("app.setMembers", jobj({{"on", false}}));
    s = r.call("app.pullMembers");
    CHECK(!s["started"].asBool());
    CHECK(contains(s["why"].asStr(), "No members"));
}

TEST(ctl_one_job_at_a_time_and_cancel) {
    Rig r;
    r.ready();
    std::atomic<bool> release{false};
    CHECK(r.im().runTask("Slow job", [&] {
        for (int i = 0; i < 400 && !release && !r.im().cancel.isSet(); i++)
            sleepMs(5);
        if (r.im().cancel.isSet())
            throw Cancelled();
    }));
    CHECK_EQ(r.st()["busy"].asStr(), "Slow job");
    Json s = r.call("app.copyChannels");
    // refused while busy
    CHECK(!s["started"].asBool());
    CHECK(r.logHas("Please wait - 'Slow job' is still running"));
    CHECK(!r.call("app.setSource", jobj({{"key", "guild:1"}}))["ok"].asBool());
    CHECK(r.logHas("Wait for 'Slow job' to finish"));
    CHECK(r.call("app.cancel")["ok"].asBool());
    r.c->settle();
    CHECK(r.logHas("Slow job: cancelled"));
    CHECK_EQ(r.st()["busy"].asStr(), "");
    // nothing to cancel now
    CHECK(!r.call("app.cancel")["ok"].asBool());
    r.call("app.copyChannels");
    r.c->settle();
    // and the next job starts normally
    CHECK_EQ(r.d.guilds["2"].channels.size(), 6u);
}

TEST(ctl_jobs_survive_errors) {
    Rig r;
    r.ready();
    r.im().runTask("Boom", [] { throw std::runtime_error("kaboom"); });
    r.c->settle();
    CHECK(r.logHas("Boom: unexpected problem - kaboom"));
    CHECK(contains(([&] {
                       std::string t;
                       readFile(pathJoin(r.home(), "error_log.txt"), t);
                       return t;
                   })(),
                   "kaboom"));
    r.im().runTask("Api", [] { throw ApiError(403, 50013, "Missing Permissions", "/x"); });
    r.c->settle();
    CHECK(r.logHas("Api: "));
    CHECK_EQ(r.st()["busy"].asStr(), "");
    CHECK(fileExists(pathJoin(r.home(), "restore.log")));
}

TEST(ctl_saved_copies) {
    Rig r;
    r.ready();
    Json snaps = r.call("app.snapshots");
    CHECK_EQ(snaps.size(), 1u);
    CHECK_EQ(snaps.at(0)["name"].asStr(), "Old Server");
    CHECK_EQ(snaps.at(0)["members"].asInt(), 5);
    CHECK(!snaps.at(0)["when_text"].asStr().empty());
    std::string file = snaps.at(0)["file"].asStr();
    // the original server is gone: the saved copy takes its place as the source
    r.call("app.setSource", jobj({{"key", "snap:" + file}}));
    r.c->settle();
    CHECK_EQ(r.st()["snap"]["label"].asStr(), "saved copy");
    CHECK_EQ(r.st()["snap"]["channels"].asInt(), 6);
    CHECK_EQ(r.call("app.sourceOptions").size(), 3u);
    r.call("app.copyChannels");
    r.c->settle();
    CHECK_EQ(r.d.guilds["2"].channels.size(), 6u);
    Json saved = r.call("app.saveSnapshot");
    CHECK(fileExists(saved["path"].asStr()));
    CHECK(r.call("app.snapshots").size() >= 1u);
    CHECK(contains(errOf(r, "app.snapshotDelete", jobj({{"file", ""}})), "Pick a saved copy"));
    CHECK(!r.call("app.snapshotDelete", jobj({{"file", "../config.json"}}))["ok"].asBool());
    // a path can't reach outside the folder
    CHECK(fileExists(r.cfg.path));
    CHECK(r.call("app.snapshotDelete", jobj({{"file", file}}))["ok"].asBool());
    CHECK(!fileExists(pathJoin(snapshotDir(r.home()), file)));
}

TEST(ctl_export_and_import_logins) {
    Rig r;
    r.ready();
    CHECK(contains(errOf(r, "app.importLogins", jobj({{"path", ""}})), "Pick the file"));
    Json ex = r.call("app.exportUnverified");
    CHECK_EQ(ex["count"].asInt(), 1);
    // dave only (bots never need to verify)
    CHECK(fileExists(ex["file"].asStr()));
    std::string csv;
    readFile(ex["file"].asStr(), csv);
    CHECK(contains(csv, "dave"));
    std::string bad = r.td.file("bad.json");
    writeFile(bad, "{nope");
    CHECK(contains(errOf(r, "app.importLogins", jobj({{"path", bad}})), "didn't find any logins"));
    CHECK(r.logHas("No logins were found in bad.json"));
    // a good file: export this app's own logins from another controller's store and import it here
    std::string good = r.td.file("logins_other.json");
    {
        TokenStore other(good);
        other.put("777", "accX", "refX", 604800, "zed");
    }
    Json im = r.call("app.importLogins", jobj({{"path", good}}));
    CHECK_EQ(im["count"].asInt(), 1);
    CHECK_EQ(r.st()["verify"]["logins"].asInt(), 4);
    CHECK(r.logHas("Imported 1 login"));
}

TEST(ctl_verify_page_end_to_end) {
    Rig r;
    r.ready();
    Json l = r.call("app.verifyLink");
    CHECK(contains(l["needs"].asStr(), ""));
    CHECK(contains(l["link"].asStr(), "client_id=" + r.d.clientId));
    CHECK(contains(l["link"].asStr(), "redirect_uri="));
    CHECK_EQ(l["problem"].asStr(), "");
    CHECK(!l["public"].asBool());
    CHECK(!l["running"].asBool());
    CHECK(!r.call("app.startVerify")["running"].asBool());
    // the secret is missing
    CHECK(r.logHas("Client Secret"));
    int port = crig::freePort();
    r.call("app.setCfg", jobj({{"key", "callback_port"}, {"value", port}}));
    // the address still says 8765
    CHECK(contains(r.call("app.verifyLink")["problem"].asStr(), "port 8765"));
    r.call("app.setCfg", jobj({{"key", "redirect_uri"},
                               {"value", "http://localhost:" + std::to_string(port) + "/callback"}}));
    r.call("app.setSecret", jobj({{"name", "client_secret"}, {"value", r.d.clientSecret}}));
    CHECK_EQ(r.call("app.verifyLink")["problem"].asStr(), "");
    CHECK(r.call("app.startVerify")["running"].asBool());
    CHECK(r.st()["verify"]["running"].asBool());
    std::string state = r.cfg.str("oauth_state");
    CHECK(state.size() >= 30);
    std::string resp = crig::httpGet(port, "/callback?code=code_206&state=" + state);
    CHECK(startsWith(resp, "HTTP/1.1 200"));
    CHECK(r.im().store.count() == 4);
    CHECK(r.logHas("erin"));
    Json v = r.call("app.members");
    // the page notices at once
    CHECK_EQ(rowFor(v["rows"], "206")["status"].asStr(), "verified");
    CHECK(startsWith(crig::httpGet(port, "/callback?code=code_207&state=WRONG"), "HTTP/1.1 400"));
    CHECK(startsWith(crig::httpGet(port, "/callback?code=junk&state=" + state), "HTTP/1.1 502"));
    r.call("app.stopVerify");
    CHECK(!r.st()["verify"]["running"].asBool());
    CHECK(crig::httpGet(port, "/") == "CONNECT FAILED");
    // changing the address while it runs stops it (so the old address can't be left half-working)
    r.call("app.startVerify");
    CHECK(r.st()["verify"]["running"].asBool());
    r.call("app.setCfg", jobj({{"key", "callback_port"}, {"value", crig::freePort()}}));
    CHECK(!r.st()["verify"]["running"].asBool());
}

TEST(ctl_verify_redirect_problems) {
    Rig r(false);
    r.cfg.set("client_id", "123");
    for (const char* bad :
         {"", "localhost:8765/callback", "ftp://x/callback", "http://localhost:8765/other",
          "http://localhost:99999999/callback", "http://:8765/callback", "http://localhost:80a/callback"}) {
        r.call("app.setCfg", jobj({{"key", "redirect_uri"}, {"value", bad}}));
        CHECK(contains(r.call("app.verifyLink")["problem"].asStr(), "Redirect address must look like"));
    }
    r.call("app.setCfg", jobj({{"key", "redirect_uri"}, {"value", "https://my.site.example/callback"}}));
    Json l = r.call("app.verifyLink");
    CHECK_EQ(l["problem"].asStr(), "");
    // a public address is allowed (the person runs their own page there)
    CHECK(l["public"].asBool());
    r.call("app.setCfg", jobj({{"key", "redirect_uri"}, {"value", "http://127.0.0.1:8765/callback/"}}));
    CHECK_EQ(r.call("app.verifyLink")["problem"].asStr(), "");
    r.call("app.setCfg", jobj({{"key", "redirect_uri"}, {"value", "http://[::1]:8765/callback"}}));
    CHECK_EQ(r.call("app.verifyLink")["problem"].asStr(), "");
    CHECK(!r.call("app.verifyLink")["public"].asBool());
    r.call("app.setCfg", jobj({{"key", "redirect_uri"}, {"value", "http://localhost:9999/callback"}}));
    CHECK(contains(r.call("app.verifyLink")["problem"].asStr(), "port 9999"));
    r.cfg.set("client_id", "");
    CHECK(contains(r.call("app.verifyLink")["needs"].asStr(), "Client ID"));
}

TEST(ctl_async_pump_and_settle) {
    Rig r;
    r.ready();
    std::vector<std::string> got;
    int calls = 0;
    r.c->async("app.channels", Json::object(), [&](const Controller::Result& res) {
        calls++;
        got.push_back(res.ok ? "ok:" + std::to_string(res.data.size()) : "err:" + res.error);
    });
    r.c->async("app.nope", Json::object(), [&](const Controller::Result& res) {
        calls++;
        got.push_back(res.ok ? "ok" : "err:" + res.error);
    });
    // no callback is fine
    r.c->async("app.describe", jobj({{"what", "channels"}}), nullptr);
    CHECK(r.c->pending());
    // nothing is delivered until the screen asks
    CHECK_EQ(calls, 0);
    CHECK(r.c->settle());
    CHECK_EQ(calls, 2);
    CHECK(!r.c->pending());
    std::sort(got.begin(), got.end());
    CHECK_EQ(got[0], "err:Unknown action.");
    CHECK_EQ(got[1], "ok:6");
    // an unexpected exception inside an action is reported, not fatal
    r.c->async("app.snapshotDelete", jobj({{"file", ""}}),
               [&](const Controller::Result& res) { got.push_back(res.ok ? "ok" : "err:" + res.error); });
    CHECK(r.c->settle());
    CHECK(contains(got.back(), "Pick a saved copy"));
    for (int i = 0; i < 40; i++)
        r.c->async("app.state", Json::object(), [&](const Controller::Result& res) {
            if (res.ok)
                calls++;
        });
    CHECK(r.c->settle());
    CHECK_EQ(calls, 42);
}

TEST(ctl_state_is_fresh_after_an_action) {
    Rig r(false);
    CHECK(!r.st()["cfg"]["options"]["dry_run"].asBool());
    r.call("app.setCfg", jobj({{"key", "options.dry_run"}, {"value", true}}));
    // no 150 ms staleness after an action
    CHECK(r.st()["cfg"]["options"]["dry_run"].asBool());
    r.call("app.setCfg", jobj({{"key", "options.dry_run"}, {"value", false}}));
    CHECK(!r.st()["cfg"]["options"]["dry_run"].asBool());
    long long rev = r.st()["rev"].asInt();
    r.c->log("info", "hello");
    CHECK(r.c->state()["rev"].asInt() >= rev);
}

TEST(ctl_logs_and_open_helpers) {
    Rig r(false);
    r.c->log("ok", "one");
    r.c->log("warn", "two");
    Json l = r.call("app.logs", jobj({{"max", 1}}));
    CHECK_EQ(l.size(), 1u);
    CHECK_EQ(l.at(0)["text"].asStr(), "two");
    CHECK_EQ(l.at(0)["level"].asStr(), "warn");
    CHECK_EQ(r.call("app.logs").size(), 2u);
    r.call("app.clearLogs");
    CHECK_EQ(r.call("app.logs").size(), 0u);
    std::string t;
    readFile(pathJoin(r.home(), "restore.log"), t);
    CHECK(contains(t, "[ok] one"));
    // the file keeps the history
    CHECK(contains(t, "[warn] two"));
    r.call("app.openUrl", jobj({{"url", "https://github.com/bemwee/Vanguard/releases"}}));
    CHECK_EQ(r.openedUrls.size(), 1u);
    CHECK(
        contains(errOf(r, "app.openUrl", jobj({{"url", "file:///etc/passwd"}})), "only open web addresses"));
    CHECK(
        contains(errOf(r, "app.openUrl", jobj({{"url", "javascript:alert(1)"}})), "only open web addresses"));
    CHECK_EQ(r.openedUrls.size(), 1u);
    r.call("app.openPath");
    CHECK_EQ(r.openedPaths.at(0), r.home());
    r.call("app.openPath", jobj({{"path", pathJoin(r.home(), "reports")}}));
    CHECK_EQ(r.openedPaths.size(), 2u);
    CHECK(contains(errOf(r, "app.openPath", jobj({{"path", "/etc"}})), "outside Vanguard's folder"));
    CHECK(contains(errOf(r, "app.openPath", jobj({{"path", r.home() + "/../x"}})),
                   "outside Vanguard's folder"));
    CHECK_EQ(r.openedPaths.size(), 2u);
}

TEST(ctl_bot_actions_pass_through) {
    Rig r;
    r.connect();
    Json g = r.call("guilds");
    CHECK(g.isArr() || g.isObj());
    Json s = r.call("status");
    CHECK(s.isObj());
    // unknown bot names are refused by the bot table
    CHECK(errOf(r, "definitely_not_an_action") != "<no error>");
}
