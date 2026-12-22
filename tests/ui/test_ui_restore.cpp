// The restore pages, driven by clicks and typing against the fake Discord.
#include "../t.h"
#include <fstream>
#include "uirig.h"
using namespace uirig;

static size_t targetChannels(Ui& u) {
    std::lock_guard<std::recursive_mutex> l(u.r.d.mu);
    return u.r.d.guilds["2"].channels.size();
}

static size_t targetMembers(Ui& u) {
    std::lock_guard<std::recursive_mutex> l(u.r.d.mu);
    return u.r.d.guilds["2"].members.size();
}

TEST(ui_dashboard_guides_and_links) {
    Ui u;
    u.run(5);
    CHECK(u.seen("Dashboard"));
    CHECK(u.has("dash.next"));
    // "Next: Connect your bot" before anything is set up
    u.click("dash.next");
    CHECK_EQ(std::string(PageKey(u.page())), "connect");
    u.r.ready();
    u.go(Page::Dashboard);
    CHECK(u.seen("Old Server"));
    CHECK(u.seen("Online") || u.seen("Connected"));
    u.click("dash.go.modtools");
    CHECK_EQ(std::string(PageKey(u.page())), "modtools");
}

TEST(ui_connect_saves_the_token_and_connects) {
    Ui u;
    u.go(Page::Connect);
    CHECK(!u.st()["connected"].asBool());
    // nothing typed yet: a friendly nudge, not a crash
    u.click("con.connect");
    u.secs(0.3);
    CHECK(u.seen("Paste your bot token"));
    u.type("con.token.in", u.r.d.botToken);
    u.click("con.connect");
    u.idle();
    Json s = u.st();
    CHECK(s["connected"].asBool());
    CHECK_EQ(s["bot_name"].asStr(), "RestoreBot");
    CHECK(s["cfg"]["has_bot_token"].asBool());
    CHECK_EQ(s["guilds"].size(), 2u);
    CHECK(u.seen("Connected as RestoreBot"));
    // stored, and never shown back
    CHECK(u.r.cfg.secretGet("bot_token") == u.r.d.botToken);
    CHECK(!u.seen(u.r.d.botToken));
}

TEST(ui_connect_with_a_wrong_token_says_so) {
    Ui u;
    u.go(Page::Connect);
    u.type("con.token.in", std::string(30, 'a') + "." + std::string(6, 'b') + "." + std::string(30, 'c'));
    u.click("con.connect");
    u.idle();
    CHECK(!u.st()["connected"].asBool());
    CHECK(u.seen("token") || u.seen("Token"));
}

TEST(ui_connect_saves_the_member_login_settings) {
    Ui u;
    u.go(Page::Connect);
    u.type("con.cid", "123456789012345678");
    u.type("con.csec", "secret_value_123");
    u.type("con.port", "8800");
    u.click("con.save");
    u.idle();
    Json c = u.st()["cfg"];
    CHECK_EQ(c["client_id"].asStr(), "123456789012345678");
    CHECK(c["has_client_secret"].asBool());
    CHECK_EQ(c["callback_port"].asInt(), 8800LL);
    u.type("con.cid", "not a number");
    u.click("con.save");
    u.idle();
    // refused, kept the old one
    CHECK_EQ(u.st()["cfg"]["client_id"].asStr(), "123456789012345678");
    CHECK(u.seen("number") || u.seen("Client ID"));
}

TEST(ui_channels_tick_untick_and_copy) {
    Ui u;
    u.r.ready();
    u.settle();
    u.go(Page::Channels);
    u.idle();
    CHECK_EQ(u.st()["channel_counts"].at(1).asInt(), 6LL);
    CHECK_EQ(u.st()["channel_counts"].at(0).asInt(), 6LL);
    // one row unticked
    CHECK(u.click("ch.list#0"));
    CHECK_EQ(u.st()["channel_counts"].at(0).asInt(), 5LL);
    u.click("ch.untick");
    CHECK_EQ(u.st()["channel_counts"].at(0).asInt(), 0LL);
    u.click("ch.tick");
    CHECK_EQ(u.st()["channel_counts"].at(0).asInt(), 6LL);
    u.type("ch.search", "rules");
    u.idle();
    CHECK(u.seen("shown"));
    // only the shown ones: "rules" and the INFO folder it sits in
    u.click("ch.untick");
    CHECK_EQ(u.st()["channel_counts"].at(0).asInt(), 4LL);
    u.type("ch.search", "");
    u.idle();
    u.click("ch.tick");
    CHECK_EQ(targetChannels(u), 0u);
    u.click("ch.bar.go");
    u.idle();
    CHECK(u.dialogOpen());
    CHECK(u.seen("Copy these channels"));
    // cancelling copies nothing
    u.dialogCancel();
    CHECK_EQ(targetChannels(u), 0u);
    u.click("ch.bar.go");
    u.idle();
    u.dialogOk();
    u.idle();
    CHECK_EQ(targetChannels(u), 6u);
    u.go(Page::Activity);
    CHECK(u.seen("Copied") || u.seen("copied") || u.seen("channel"));
}

TEST(ui_channels_dry_run_changes_nothing) {
    Ui u;
    u.r.ready();
    u.settle();
    u.go(Page::Channels);
    u.idle();
    u.click("ch.bar.dry");
    CHECK(u.st()["cfg"]["options"]["dry_run"].asBool());
    // a dry run needs no "are you sure"
    u.click("ch.bar.go");
    u.idle();
    CHECK(!u.dialogOpen());
    CHECK_EQ(targetChannels(u), 0u);
}

TEST(ui_channels_without_a_source_explain_what_to_do) {
    Ui u;
    u.go(Page::Channels);
    u.idle();
    CHECK(u.seen("Pick the old server") || u.seen("Connect your bot"));
    u.click("ch.bar.go");
    u.idle();
    CHECK(targetChannels(u) == 0u);
}

TEST(ui_members_filters_ticks_and_pull) {
    Ui u;
    u.r.ready();
    u.settle();
    u.go(Page::Members);
    u.idle();
    Json mc = u.st()["member_counts"];
    CHECK_EQ(mc.at(2).asInt(), 5LL);
    CHECK_EQ(mc.at(1).asInt(), 3LL);
    CHECK(u.seen("alice") || u.seen("Ali"));
    // "Verified" hides the one who never authorized
    u.click("mem.filter#1");
    u.idle();
    CHECK(!u.seen("dave"));
    u.click("mem.filter#2");
    u.idle();
    CHECK(u.seen("dave"));
    u.click("mem.filter#0");
    u.idle();
    u.click("mem.untick");
    u.idle();
    CHECK_EQ(u.st()["member_counts"].at(0).asInt(), 0LL);
    // only verified members are "ready"
    u.click("mem.tick");
    u.idle();
    CHECK_EQ(u.st()["member_counts"].at(0).asInt(), 3LL);
    u.type("mem.search", "bob");
    u.idle();
    CHECK(u.seen("bob"));
    CHECK(!u.seen("carol"));
    u.type("mem.search", "");
    u.idle();
    size_t before = targetMembers(u);
    // refused with a reason, nothing happens
    u.click("mem.bar.go");
    u.idle();
    CHECK(u.seen("Client Secret"));
    CHECK_EQ(targetMembers(u), before);
    u.r.noDelay();
    u.r.call("app.setCfg", jobj({{"key", "client_id"}, {"value", "123456789012345678"}}));
    u.r.call("app.setSecret", jobj({{"name", "client_secret"}, {"value", "abc"}}));
    u.idle();
    u.click("mem.bar.go");
    u.idle();
    if (u.dialogOpen())
        u.dialogOk();
    u.idle(3);
    CHECK_EQ(targetMembers(u), before + 3);
}

TEST(ui_members_export_not_verified_and_import_logins) {
    Ui u;
    u.r.ready();
    u.settle();
    u.go(Page::Members);
    u.idle();
    u.click("mem.export");
    u.idle();
    CHECK(u.logs().find("Exported") != std::string::npos || u.seen("Saved the list") ||
          u.logs().find("Saved") != std::string::npos);
    std::string f = u.r.home() + "/in.csv";
    {
        std::ofstream o(f);
        o << "user_id,access_token,refresh_token\n205,accD,refD\n";
    }
    u.picks["Pick a logins file"] = f;
    u.click("mem.import");
    u.idle();
    u.settle();
    CHECK_EQ(u.pickAsked.back(), "Pick a logins file");
    // dave is verified now
    CHECK_EQ(u.st()["member_counts"].at(1).asInt(), 4LL);
    u.picks["Pick a logins file"] = u.r.home() + "/nope.csv";
    // a missing file says so instead of crashing
    u.click("mem.import");
    u.idle();
    CHECK(u.seen("import") || u.seen("Couldn"));
    // cancelling the chooser does nothing
    u.picks.erase("Pick a logins file");
    u.click("mem.import");
    u.idle();
}

TEST(ui_verify_page_needs_the_secret_then_runs) {
    Ui u;
    u.r.ready();
    u.settle();
    u.go(Page::Verify);
    u.idle();
    CHECK(u.seen("Client Secret"));
    // the shortcut to where it is set
    u.click("ver.open");
    CHECK_EQ(std::string(PageKey(u.page())), "connect");
    // set it up the way a person would
    u.go(Page::Connect);
    long long port = crig::freePort();
    u.type("con.cid", "123456789012345678");
    u.type("con.csec", "abc");
    u.type("con.port", std::to_string(port));
    u.click("con.save");
    u.idle();
    // followed the port
    CHECK(u.st()["cfg"]["redirect_uri"].asStr() == "http://localhost:" + std::to_string(port) + "/callback");
    u.go(Page::Verify);
    u.idle();
    u.click("ver.start");
    u.idle();
    CHECK(u.st()["verify"]["running"].asBool());
    u.click("ver.copy");
    CHECK(std::string(ImGui::GetClipboardText() ? ImGui::GetClipboardText() : "").find("oauth2/authorize") !=
          std::string::npos);
    // the same button now stops it
    u.click("ver.start");
    u.idle();
    CHECK(!u.st()["verify"]["running"].asBool());
}

TEST(ui_saved_copies_save_use_and_delete) {
    Ui u;
    u.r.ready();
    u.settle();
    u.go(Page::Backups);
    u.idle();
    u.click("bak.save");
    u.idle();
    CHECK(u.has("bak.list#0"));
    u.click("bak.list#0");
    u.idle();
    u.click("bak.use");
    u.idle();
    CHECK(u.st()["cfg"]["source"].asStr().rfind("snap:", 0) == 0 || !u.st()["cfg"]["source"].asStr().empty());
    u.go(Page::Backups);
    u.idle();
    u.click("bak.list#0");
    u.click("bak.delete");
    u.idle();
    if (u.dialogOpen())
        u.dialogOk();
    u.idle();
    CHECK(!u.has("bak.list#0") || !u.seen("Old Server"));
}

TEST(ui_activity_shows_and_filters_the_log) {
    Ui u;
    u.r.ready();
    u.settle();
    u.r.c->log("error", "Something broke on purpose");
    u.go(Page::Activity);
    u.idle();
    CHECK(u.seen("Something broke on purpose"));
    // Errors only
    u.click("act.level#2");
    u.idle();
    CHECK(u.seen("Something broke on purpose"));
    u.click("act.level#1");
    u.idle();
    u.click("act.copy");
    CHECK(std::string(ImGui::GetClipboardText()).find("Something broke") != std::string::npos);
    u.click("act.clear");
    u.idle();
    if (u.dialogOpen())
        u.dialogOk();
    u.idle();
    u.click("act.level#0");
    u.idle();
    CHECK(!u.seen("Something broke on purpose"));
}
