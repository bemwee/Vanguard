// The moderation pages, driven by clicks and typing against the fake Discord.
#include "../t.h"
#include "uirig.h"
using namespace uirig;

TEST(ui_moderation_shows_messages_filters_and_deletes) {
    Ui u(false);
    u.modServer();
    u.say("21", "hello world");
    u.say("22", "cat pictures");
    u.say("21", "in the modlog", "101");
    u.go(Page::Moderation);
    u.idle();
    CHECK(u.seen("hello world"));
    CHECK(u.seen("cat pictures"));
    CHECK(u.seen("in the modlog"));
    CHECK(u.seen("3 shown"));
    u.type("mod.search", "cat");
    u.idle();
    u.secs(2.5);
    u.idle();
    CHECK(u.seen("cat pictures"));
    CHECK(!u.seen("hello world"));
    CHECK(u.seen("1 shown"));
    u.type("mod.search", "");
    u.idle();
    u.secs(2.5);
    u.idle();
    CHECK(u.seen("hello world"));
    size_t before = u.history("100");
    u.click("mod.del#0");
    u.idle();
    CHECK(u.dialogOpen());
    CHECK(u.seen("Delete this message?"));
    u.dialogCancel();
    CHECK_EQ(u.history("100"), before);
    u.click("mod.del#0");
    u.idle();
    u.dialogOk();
    u.idle();
    // really gone from Discord
    CHECK_EQ(u.history("100") + 1, before);
}

TEST(ui_moderate_a_person_from_the_feed) {
    Ui u(false);
    u.modServer();
    u.say("21", "buy my stuff now");
    u.go(Page::Moderation);
    u.idle();
    CHECK(u.click("mod.who#0"));
    u.idle();
    CHECK(u.dialogOpen());
    CHECK(u.seen("Moderate alice"));
    CHECK(u.has("ac.kind"));
    u.dialogCancel();
    CHECK(!u.dialogOpen());
    // warn
    u.click("mod.who#0");
    u.idle();
    u.type("ac.reason", "spamming");
    u.dialogOk();
    u.idle();
    CHECK(!u.dialogOpen());
    Json cases = u.r.call("cases", jobj({{"gid", "1"}}));
    CHECK(cases["rows"].size() >= 1u);
    CHECK_EQ(cases["rows"].at(0)["action"].asStr(), "warn");
    CHECK_EQ(cases["rows"].at(0)["reason"].asStr(), "spamming");
}

TEST(ui_dangerous_actions_ask_twice) {
    Ui u(false);
    u.modServer();
    u.say("22", "i will be banned");
    u.go(Page::Moderation);
    u.idle();
    u.click("mod.who#0");
    u.idle();
    // open the list
    u.click("ac.kind");
    u.idle();
    // Ban
    u.click("ac.kind#4");
    u.idle();
    CHECK(u.seen("Removes them for good"));
    u.type("ac.reason", "being rude");
    u.dialogOk();
    u.idle();
    // first press only arms it
    CHECK(u.dialogOpen());
    CHECK(!u.banned("22"));
    CHECK(u.seen("Press the button again"));
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(u.banned("22"));
    CHECK(!u.dialogOpen());
}

static Json channelOf(Ui& u, const std::string& id) {
    std::lock_guard<std::recursive_mutex> l(u.r.d.mu);
    for (const Json& c : u.r.d.guilds["1"].channels)
        if (c["id"].asStr() == id)
            return c;
    return Json();
}

// opens the "Channel" dropdown and chooses by its label
static void pickChannel(Ui& u, const std::string& name) {
    u.click("mt.channel");
    u.idle();
    u.click("mt.channel:#" + name);
    u.idle();
}

TEST(ui_mod_tools_look_up_and_moderate) {
    Ui u(false);
    u.modServer();
    u.go(Page::ModTools);
    u.idle();
    u.type("mt.q", "21");
    u.click("mt.look");
    u.idle();
    CHECK(u.seen("alice"));
    CHECK(u.has("who.moderate"));
    CHECK(u.seen("In server"));
    CHECK(u.seen("0 active warnings"));
    u.click("who.timeout");
    u.idle();
    CHECK(u.dialogOpen());
    CHECK(u.seen("How long"));
    u.type("ac.duration", "30m");
    u.type("ac.reason", "calm down");
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(!u.dialogOpen());
    // Discord now has the timeout
    CHECK(u.member("21")["communication_disabled_until"].isStr());
    // and the lookup refreshed itself
    CHECK(u.seen("Timed out until"));
    u.click("who.note");
    u.idle();
    u.type("ac.note", "watch this one");
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(u.seen("watch this one"));
    u.click("who.warn");
    u.idle();
    u.type("ac.reason", "first");
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(u.seen("1 active warning"));
    Json n = u.r.call("lookup", jobj({{"gid", "1"}, {"user", "21"}}))["notes"];
    CHECK_EQ(n.size(), 1u);
    u.click("who.delnote." + n.at(0)["id"].text());
    u.idle();
    CHECK(!u.seen("watch this one"));
    // somebody who does not exist
    u.type("mt.q", "99999999");
    u.click("mt.look");
    u.idle();
    CHECK(u.seen("No Discord user has that ID."));
}

TEST(ui_mod_tools_clean_up_and_lock_channels) {
    Ui u(false);
    u.modServer();
    for (int i = 0; i < 5; i++)
        u.say(i % 2 ? "21" : "22", "msg " + std::to_string(i));
    u.go(Page::ModTools);
    u.idle();
    // nothing chosen yet
    u.click("mt.purge");
    u.idle();
    CHECK(!u.dialogOpen());
    CHECK(u.seen("Pick a channel first"));
    pickChannel(u, "general");
    u.type("mt.amount", "3");
    u.blur();
    u.click("mt.purge");
    u.idle();
    CHECK(u.dialogOpen());
    CHECK(u.seen("Delete up to 3 messages?"));
    u.dialogCancel();
    CHECK_EQ(u.history("100"), 5u);
    u.click("mt.purge");
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK_EQ(u.history("100"), 2u);
    u.type("mt.slow", "30");
    u.blur();
    u.click("mt.slowgo");
    u.idle();
    CHECK_EQ(channelOf(u, "100")["rate_limit_per_user"].asInt(), 30LL);
    u.click("mt.lock");
    u.idle();
    CHECK(channelOf(u, "100")["permission_overwrites"].size() >= 1u);
    u.click("mt.unlock");
    u.idle();
}

TEST(ui_mod_tools_emergency_buttons) {
    Ui u(false);
    u.modServer();
    u.go(Page::ModTools);
    u.idle();
    u.click("mt.lockdown");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    u.click("mt.lockdown");
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(u.r.call("guildInfo", jobj({{"gid", "1"}}))["lockdown"].asBool() || u.seen("locked") ||
          u.seen("Locked"));
    u.click("mt.unlockdown");
    u.idle();
    u.type("mt.slowall", "5");
    u.blur();
    u.click("mt.slowallgo");
    u.idle();
    CHECK_EQ(channelOf(u, "100")["rate_limit_per_user"].asInt(), 5LL);
    CHECK(u.seen("Raid mode is off"));
    u.click("mt.raid");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogOk();
    u.idle();
    u.idle();
    u.secs(0.5);
    CHECK(u.seen("Raid mode is ON"));
    u.click("mt.raid");
    u.idle();
    u.idle();
    CHECK(u.seen("Raid mode is off"));
}

TEST(ui_mod_tools_edit_ready_made_reasons) {
    Ui u(false);
    u.modServer();
    u.go(Page::ModTools);
    u.idle();
    u.click("mt.templates");
    u.idle();
    CHECK(u.dialogOpen());
    u.type("tpl.text", "Spam\nBe kind");
    u.dialogOk();
    u.idle();
    Json t = u.r.call("templates", jobj({{"gid", "1"}}));
    CHECK_EQ(t.size(), 2u);
    CHECK_EQ(t.at(0).asStr(), "Spam");
}

TEST(ui_cases_list_search_revoke_edit_and_csv) {
    Ui u(false);
    u.modServer();
    u.r.call("act", jobj({{"gid", "1"}, {"uid", "21"}, {"kind", "warn"}, {"reason", "first offence"}}));
    u.r.call("act", jobj({{"gid", "1"}, {"uid", "22"}, {"kind", "kick"}, {"reason", "too loud"}}));
    u.go(Page::Cases);
    u.idle();
    CHECK(u.seen("2 of 2 cases"));
    CHECK(u.seen("first offence"));
    CHECK(u.seen("too loud"));
    u.click("cs.kind");
    u.idle();
    u.click("cs.kind#1");
    u.idle();
    CHECK(u.seen("first offence"));
    CHECK(!u.seen("too loud"));
    CHECK(u.seen("1 of 2 cases"));
    u.click("cs.kind");
    u.idle();
    u.click("cs.kind#0");
    u.idle();
    u.type("cs.search", "loud");
    u.idle();
    CHECK(u.seen("too loud"));
    CHECK(!u.seen("first offence"));
    u.type("cs.search", "");
    u.idle();
    // newest first: row 0 is the kick. Revoke it, then bring it back
    CHECK(u.seen("Revoke"));
    u.click("cs.toggle#0");
    u.idle();
    u.idle();
    CHECK(u.seen("Reactivate"));
    u.click("cs.toggle#0");
    u.idle();
    u.idle();
    CHECK(!u.seen("Reactivate"));
    // edit the reason
    u.click("cs.edit#0");
    u.idle();
    CHECK(u.dialogOpen());
    u.type("cs.reason", "much too loud");
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(u.seen("much too loud"));
    // details
    u.click("cs.list#1");
    u.idle();
    CHECK(u.dialogOpen());
    CHECK(u.seen("Moderator"));
    u.dialogOk();
    CHECK(!u.dialogOpen());
    // csv
    std::string f = u.r.home() + "/cases.csv";
    u.picks["Save the cases"] = f;
    u.click("cs.csv");
    u.idle();
    u.secs(0.5);
    std::string csv;
    readFile(f, csv);
    CHECK(csv.find("first offence") != std::string::npos);
    CHECK(csv.find("much too loud") != std::string::npos);
    // cancelling the chooser does nothing
    u.picks.erase("Save the cases");
    u.click("cs.csv");
    u.idle();
}

TEST(ui_antiraid_save_and_ladder) {
    Ui u(false);
    u.modServer();
    u.go(Page::AntiRaid);
    u.idle();
    CHECK(u.has("ar.save"));
    CHECK(u.seen("Raid mode right now"));
    u.click("ar.welcome.enabled");
    u.click("ar.autorole.enabled");
    u.type("ar.welcome.message", "Welcome {mention} to {server}!");
    u.click("ar.welcome.channel");
    u.idle();
    u.click("ar.welcome.channel:#general");
    u.click("ar.autorole.role");
    u.idle();
    u.click("ar.autorole.role:Member");
    u.click("ar.autorole.role:Mod");
    u.key(ImGuiKey_Escape);
    u.type("ar.antiraid.joins", "7");
    u.blur();
    u.click("ar.antiraid.action");
    u.idle();
    u.click("ar.antiraid.action:Ban them");
    u.click("ar.escalation.enabled");
    u.click("ar.addstep");
    u.idle();
    CHECK(u.has("ar.step3.warns"));
    u.click("ar.save");
    u.idle();
    u.idle();
    Json c = u.r.call("modcfg", jobj({{"gid", "1"}}))["cfg"];
    CHECK(c["welcome"]["enabled"].asBool());
    CHECK(c["autorole"]["enabled"].asBool());
    CHECK_EQ(c["welcome"]["message"].asStr(), "Welcome {mention} to {server}!");
    CHECK_EQ(c["welcome"]["channel"].asStr(), "100");
    CHECK_EQ(c["autorole"]["role"].asStr(), "70, 50");
    CHECK_EQ(c["antiraid"]["joins"].asInt(), 7LL);
    CHECK_EQ(c["antiraid"]["action"].asStr(), "ban");
    // the three it came with + the one just added
    CHECK(c["escalation"]["enabled"].asBool());
    CHECK_EQ(c["escalation"]["steps"].size(), 4u);
    // the saved values come back after leaving and returning
    u.go(Page::Dashboard);
    u.go(Page::AntiRaid);
    u.idle();
    u.secs(0.5);
    CHECK(u.has("ar.step3.warns"));
    u.click("ar.step0.remove");
    u.idle();
    CHECK(!u.has("ar.step3.warns"));
    CHECK(u.has("ar.step2.warns"));
}

TEST(ui_antiraid_test_welcome_and_raid_button) {
    Ui u(false);
    u.modServer();
    u.go(Page::AntiRaid);
    u.idle();
    u.click("ar.welcome.enabled");
    u.click("ar.welcome.channel");
    u.idle();
    u.click("ar.welcome.channel:#general");
    u.type("ar.welcome.message", "hi {user}");
    u.click("ar.test");
    u.idle();
    u.idle();
    bool said = false;
    {
        std::lock_guard<std::recursive_mutex> l(u.r.d.mu);
        for (const Json& m : u.r.d.sent)
            if (m["channel_id"].asStr() == "100")
                said = true;
    }
    CHECK(said);
    CHECK(u.seen("All calm"));
    u.click("ar.raid");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(u.seen("Raid mode is ON"));
    u.click("ar.raid");
    u.idle();
    u.idle();
    CHECK(u.seen("All calm"));
}

TEST(ui_automod_switch_save_try_and_catch) {
    Ui u(false);
    u.modServer();
    u.go(Page::AutoMod);
    u.idle();
    CHECK(u.has("am.save"));
    // the master switch saves by itself
    u.click("am.enabled");
    u.idle();
    u.idle();
    CHECK(u.r.call("automod", jobj({{"gid", "1"}}))["settings"]["enabled"].asBool());
    u.click("am.links_on");
    u.type("am.badwords", "heck, darn");
    u.type("am.timeout_after", "3");
    u.blur();
    u.click("am.save");
    u.idle();
    u.idle();
    Json s = u.r.call("automod", jobj({{"gid", "1"}}))["settings"];
    CHECK(s["links_on"].asBool());
    CHECK(s["badwords"].asStr().find("heck") != std::string::npos);
    CHECK_EQ(s["timeout_after"].asInt(), 3LL);
    // "Try it" says what would happen without doing it
    u.type("am.test", "well heck");
    u.click("am.testgo");
    u.idle();
    u.idle();
    CHECK(u.seen("bad word") || u.seen("Bad word") || u.seen("would"));
    u.type("am.test", "hello friends");
    u.click("am.testgo");
    u.idle();
    u.idle();
    CHECK(u.seen("OK") || u.seen("fine") || u.seen("nothing") || u.seen("Nothing"));
    // and the real thing: a rule-breaking message is deleted
    Json m = u.say("21", "oh darn it");
    bool gone = true;
    {
        std::lock_guard<std::recursive_mutex> l(u.r.d.mu);
        for (const Json& x : u.r.d.messages["100"])
            if (x["id"].asStr() == m["id"].asStr())
                gone = false;
    }
    CHECK(gone);
    u.go(Page::Dashboard);
    u.go(Page::AutoMod);
    u.idle();
    u.secs(4.5);
    u.idle();
    // listed under "Recent catches"
    CHECK(u.seen("alice: Bad word"));
    CHECK(!u.seen("Nothing caught yet."));
}

TEST(ui_mod_buttons_post_and_who_can_press) {
    Ui u(false);
    u.modServer();
    u.go(Page::ModButtons);
    u.idle();
    u.click("mb.postgo");
    u.idle();
    CHECK(u.seen("Pick a channel first"));
    u.click("mb.channel");
    u.idle();
    u.click("mb.channel:#modlog");
    u.idle();
    u.click("mb.postgo");
    u.idle();
    u.idle();
    bool posted = false;
    {
        std::lock_guard<std::recursive_mutex> l(u.r.d.mu);
        for (const Json& m : u.r.d.sent)
            if (m["channel_id"].asStr() == "101")
                posted = true;
    }
    CHECK(posted);
    u.go(Page::Dashboard);
    u.go(Page::ModButtons);
    u.idle();
    CHECK(u.seen("A panel is already posted"));
    u.click("mb.roles");
    u.click("mb.roles:Mod");
    u.click("mb.roles:Member");
    CHECK(u.seen("2 picked: Mod, Member"));
    u.key(ImGuiKey_Escape);
    u.click("mb.save");
    u.idle();
    CHECK_EQ(u.r.call("buttons", jobj({{"gid", "1"}}))["roles"].asStr(), "50, 70");
}

TEST(ui_slash_commands_list_search_register) {
    Ui u(false);
    u.modServer();
    u.go(Page::Slash);
    u.idle();
    CHECK(u.seen("/warn") || u.seen("/ban"));
    CHECK(u.has("sl.list#0"));
    u.type("sl.search", "ban");
    u.idle();
    CHECK(u.seen("/ban"));
    CHECK(!u.seen("/warn"));
    // clicking copies the command
    u.click("sl.list#0");
    CHECK(std::string(ImGui::GetClipboardText()).rfind("/", 0) == 0);
    u.click("sl.register");
    u.idle();
    u.idle();
    u.secs(0.5);
    CHECK(u.seen("registered"));
}
