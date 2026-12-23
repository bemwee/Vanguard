// The server pages (Chat, Channels, Server Members, Logs, Database), driven by clicks against the fake
// Discord.
#include <fstream>
#include "../t.h"
#include "uirig.h"
using namespace uirig;

static Json chanByName(Ui& u, const std::string& name) {
    std::lock_guard<std::recursive_mutex> l(u.r.d.mu);
    for (const Json& c : u.r.d.guilds["1"].channels)
        if (c["name"].asStr() == name)
            return c;
    return Json();
}

TEST(ui_chat_reads_and_speaks_as_the_bot) {
    Ui u(false);
    u.modServer();
    u.say("21", "hello from alice");
    u.go(Page::Chat);
    u.idle();
    CHECK(u.seen("Pick a channel above."));
    u.click("ch.sendbtn");
    u.idle();
    CHECK(u.seen("Pick a channel first"));
    u.click("ch.channel");
    u.idle();
    u.click("ch.channel:#general");
    u.idle();
    u.secs(0.3);
    CHECK(u.seen("hello from alice"));
    u.type("ch.text", "I am the bot");
    u.click("ch.sendbtn");
    u.idle();
    u.idle();
    bool said = false;
    {
        std::lock_guard<std::recursive_mutex> l(u.r.d.mu);
        for (const Json& m : u.r.d.sent)
            if (m["content"].asStr() == "I am the bot")
                said = true;
    }
    CHECK(said);
    // the list reloaded and shows it
    u.secs(0.3);
    CHECK(u.seen("I am the bot"));
    // roles: tick as many as you like, the list stays open
    u.click("ch.roles");
    u.click("ch.roles:Mod");
    u.click("ch.roles:Member");
    CHECK(u.has("ch.roles:Boss"));
    CHECK(u.seen("2 picked: Mod, Member"));
    u.click("ch.roles:Mod");
    u.click("ch.roles:Boss");
    u.key(ImGuiKey_Escape);
    u.type("ch.text", "meeting now");
    u.click("ch.sendbtn");
    u.idle();
    {
        std::lock_guard<std::recursive_mutex> l(u.r.d.mu);
        CHECK_EQ(u.r.d.sent.back()["content"].asStr(), "<@&70> <@&80>\nmeeting now");
    }
    // shown by name, and nobody is picked for the next message
    u.secs(0.3);
    CHECK(u.seen("@Member @Boss meeting now"));
    CHECK(u.seen("Nobody - click to pick roles"));
    // a message that could ping everybody needs the switch AND a confirmation
    u.type("ch.text", "hey @everyone");
    u.click("ch.ping");
    u.click("ch.sendbtn");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    // embeds
    u.click("ch.tab#1");
    u.idle();
    u.type("ch.etitle", "Rules");
    u.type("ch.edesc", "Be kind");
    u.click("ch.embedbtn");
    u.idle();
    u.idle();
    bool embed = false;
    {
        std::lock_guard<std::recursive_mutex> l(u.r.d.mu);
        for (const Json& m : u.r.d.sent)
            if (m["embeds"].size() && m["embeds"].at(0)["title"].asStr() == "Rules")
                embed = true;
    }
    CHECK(embed);
}

TEST(ui_server_channels_create_rename_slow_lock_delete) {
    Ui u(false);
    u.modServer();
    u.go(Page::SrvChannels);
    u.idle();
    CHECK(u.seen("4 channels"));
    CHECK(u.seen("general"));
    u.click("sc.newtext");
    u.idle();
    CHECK(u.dialogOpen());
    u.type("sc.name", "My New Room");
    u.dialogOk();
    u.idle();
    u.idle();
    // spaces became dashes
    CHECK(chanByName(u, "my-new-room").isObj());
    CHECK(u.seen("5 channels"));
    u.click("sc.newcat");
    u.idle();
    u.type("sc.name", "Games");
    u.dialogOk();
    u.idle();
    u.idle();
    // categories are written in capitals
    CHECK(chanByName(u, "GAMES").isObj());
    u.click("sc.newvoice");
    u.idle();
    u.type("sc.name", "Chill");
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(chanByName(u, "Chill").isObj() || chanByName(u, "chill").isObj());
    // find the row of "general" (rows with no category come first, in order)
    int row = -1;
    for (int i = 0; i < 12; i++)
        if (u.has("sc.ren#" + std::to_string(i))) {
            row = i;
            break;
        }
    CHECK(row >= 0);
    // rename the first text channel
    u.click("sc.ren#" + std::to_string(row));
    u.idle();
    CHECK(u.dialogOpen());
    u.type("sc.rename", "renamed");
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(chanByName(u, "renamed").isObj());
    std::string id = chanByName(u, "renamed")["id"].asStr();
    u.click("sc.slow#" + std::to_string(row));
    u.idle();
    u.type("sc.slowsec", "20");
    u.blur();
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK_EQ(chanByName(u, "renamed")["rate_limit_per_user"].asInt(), 20LL);
    CHECK(u.seen("Slowmode 20s"));
    auto locked = [&]() {
        Json l = u.r.call("channelList", jobj({{"gid", "1"}}));
        for (const Json& c : l.arr())
            if (c["id"].asStr() == id)
                return c["locked"].asBool();
        return false;
    };
    u.click("sc.lock#" + std::to_string(row));
    u.idle();
    u.idle();
    CHECK(locked());
    u.click("sc.lock#" + std::to_string(row));
    u.idle();
    u.idle();
    CHECK(!locked());
    u.click("sc.del#" + std::to_string(row));
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    CHECK(chanByName(u, "renamed").isObj());
    u.click("sc.del#" + std::to_string(row));
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(!chanByName(u, "renamed").isObj());
}

TEST(ui_server_members_search_moderate_and_unban) {
    Ui u(false);
    u.modServer();
    u.go(Page::SrvMembers);
    u.idle();
    CHECK(u.seen("6 members"));
    CHECK(u.seen("Bobby") || u.seen("bob"));
    u.type("sm.search", "alice");
    u.idle();
    CHECK(u.seen("1 shown"));
    u.type("sm.search", "");
    u.idle();
    u.type("sm.search", "boss");
    u.idle();
    CHECK(u.seen("@boss"));
    u.click("sm.act#0");
    u.idle();
    CHECK(u.dialogOpen());
    CHECK(u.seen("Moderate boss"));
    u.type("ac.reason", "just a warning");
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK_EQ(u.r.call("cases", jobj({{"gid", "1"}, {"userId", "23"}}))["rows"].size(), 1u);
    // ban somebody from the Discord side, then unban from the Banned view
    u.r.call("act", jobj({{"gid", "1"}, {"uid", "22"}, {"kind", "ban"}, {"reason", "spam"}}));
    CHECK(u.banned("22"));
    u.type("sm.search", "");
    u.click("sm.view#1");
    u.idle();
    u.idle();
    CHECK(u.seen("1 banned"));
    CHECK(u.seen("spam"));
    u.click("sm.act#0");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    CHECK(u.banned("22"));
    u.click("sm.act#0");
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(!u.banned("22"));
    CHECK(u.seen("Nobody is banned."));
}

TEST(ui_logs_filter_scope_save_and_clear) {
    Ui u(false);
    u.modServer();
    u.r.call("act", jobj({{"gid", "1"}, {"uid", "21"}, {"kind", "warn"}, {"reason", "one"}}));
    u.r.call("act", jobj({{"gid", "1"}, {"uid", "22"}, {"kind", "kick"}, {"reason", "two"}}));
    u.go(Page::Logs);
    u.idle();
    CHECK(u.seen("alice") || u.seen("Warned") || u.seen("warn"));
    std::string all = u.r.call("actions", jobj({{"gid", "1"}, {"limit", 50}})).dump();
    CHECK(all.find("KICK bob") != std::string::npos);
    u.type("lg.search", "zzzz-nothing");
    u.idle();
    CHECK(u.seen("Nothing has been done yet.") && u.seen("0 entries"));
    u.type("lg.search", "");
    u.idle();
    CHECK(!u.seen("0 entries"));
    u.click("lg.scope#1");
    u.idle();
    u.click("lg.scope#0");
    u.idle();
    std::string f = u.r.home() + "/log.txt";
    u.picks["Save the log"] = f;
    u.click("lg.save");
    u.idle();
    std::string txt;
    readFile(f, txt);
    CHECK(txt.find("Test Server") != std::string::npos);
    u.click("lg.clear");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    CHECK(u.r.call("actions", jobj({{"gid", "1"}, {"limit", 50}}))["rows"].size() > 0u);
    u.click("lg.clear");
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK_EQ(u.r.call("actions", jobj({{"gid", "1"}, {"limit", 50}}))["rows"].size(), 0u);
    CHECK(u.seen("Nothing has been done yet."));
}

TEST(ui_database_stats_archive_cleanup_backup) {
    Ui u(false);
    u.modServer();
    for (int i = 0; i < 4; i++)
        u.say("21", "saved message " + std::to_string(i));
    u.go(Page::Database);
    u.idle();
    CHECK(u.has("db.messages"));
    CHECK(u.seen("Saved messages"));
    CHECK_EQ(u.r.call("dbStats", jobj({{"gid", "1"}}))["messages"].asInt(), 4LL);
    u.click("db.archive");
    u.idle();
    u.idle();
    CHECK(!u.r.call("dbStats", jobj({{"gid", "1"}}))["archive"].asBool());
    u.click("db.archive");
    u.idle();
    u.idle();
    CHECK(u.r.call("dbStats", jobj({{"gid", "1"}}))["archive"].asBool());
    u.click("db.deleteold");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    // nothing is 30 days old yet
    u.click("db.deleteold");
    u.idle();
    u.dialogOk();
    u.idle();
    CHECK_EQ(u.r.call("dbStats", jobj({{"gid", "1"}}))["messages"].asInt(), 4LL);
    u.click("db.backup");
    u.idle();
    u.idle();
    CHECK(u.seen(".json") || u.seen("backup") || u.seen("Backup"));
    u.click("db.vacuum");
    u.idle();
    u.click("db.clearserver");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK_EQ(u.r.call("dbStats", jobj({{"gid", "1"}}))["messages"].asInt(), 0LL);
}
