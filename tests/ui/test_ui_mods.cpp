// The pages of the optional modules, Bulk Actions and Insights - driven by clicks and typing against the fake
// Discord.
#include "../t.h"
#include "uirig.h"
#include "../../src/core/modules.h"
using namespace uirig;

static void choose(Ui& u, const std::string& id, const std::string& label) {
    u.click(id);
    u.idle();
    u.click(id + ":" + label);
    u.idle();
}

static Json saved(Ui& u, const char* id) {
    return u.r.c->engine().modules.cfg("1", id);
}

static size_t sentTo(Ui& u, const std::string& cid) {
    std::lock_guard<std::recursive_mutex> l(u.r.d.mu);
    size_t n = 0;
    for (auto& m : u.r.d.sent)
        if (m["channel_id"].asStr() == cid)
            n++;
    return n;
}

TEST(ui_mods_event_log_saves_and_comes_back) {
    Ui u(false);
    u.modServer();
    u.go(Page::EventLog);
    u.idle();
    CHECK(u.seen("Event log on"));
    u.click("mo.eventlog.enabled");
    u.click("mo.eventlog.save");
    u.idle();
    // no channel picked yet: it says so and saves nothing
    CHECK(!saved(u, "eventlog")["enabled"].asBool());
    choose(u, "mo.eventlog.channel", "#modlog");
    u.type("mo.eventlog.ignore", "spam, bots");
    u.click("mo.eventlog.voice");
    u.click("mo.eventlog.save");
    u.idle();
    Json c = saved(u, "eventlog");
    CHECK(c["enabled"].asBool());
    CHECK_EQ(c["channel"].asStr(), "101");
    CHECK_EQ(c["ignore"].asStr(), "spam, bots");
    CHECK(c["voice"].asBool());
    CHECK(c["deletes"].asBool());
    u.go(Page::Dashboard);
    u.go(Page::EventLog);
    u.idle();
    CHECK(u.seen("#modlog"));
}

TEST(ui_mods_every_module_card_has_its_controls) {
    Ui u(false);
    u.modServer();
    const std::pair<Page, std::vector<const char*>> pages[] = {
        {Page::EventLog, {"eventlog"}},
        {Page::AntiNuke, {"antinuke"}},
        {Page::Tickets, {"tickets"}},
        {Page::Reports, {"reports", "suggestions"}},
        {Page::SelfRoles, {"verify", "selfroles", "rolekeep"}},
        {Page::Replies, {"autoreply", "tags"}},
        {Page::Schedule, {"schedule", "sticky", "autoclean"}},
        {Page::Names, {"names", "watch"}}};
    size_t n = 0;
    for (const auto& p : pages) {
        u.go(p.first);
        u.idle();
        for (const char* id : p.second) {
            n++;
            const ModDef& m = *modules::find(id);
            std::string at = std::string("mo.") + id;
            for (const auto& f : m.fields) {
                if (!u.has(at + "." + f.key))
                    std::printf("  no control for %s.%s\n", id, f.key.c_str());
                CHECK(u.has(at + "." + f.key));
            }
            CHECK(u.has(at + ".save"));
            CHECK_EQ(u.has(at + ".add"), !m.item.empty());
            if (!m.item.empty()) {
                u.click(at + ".add");
                for (const auto& f : m.item)
                    CHECK(u.has(at + ".items.0." + f.key));
            }
        }
    }
    CHECK_EQ(n, modules::defs().size());
    // a module without a page would show up here
    CHECK(u.dups.empty());
}

TEST(ui_mods_lists_add_edit_remove) {
    Ui u(false);
    u.modServer();
    u.go(Page::Replies);
    u.idle();
    for (int i = 0; i < 3; i++) {
        std::string at = "mo.tags.items." + std::to_string(i);
        u.click("mo.tags.add");
        u.type(at + ".name", "tag" + std::to_string(i));
        u.type(at + ".text", "text" + std::to_string(i));
    }
    u.click("mo.tags.del1");
    u.idle();
    u.type("mo.tags.items.0.text", "changed");
    u.click("mo.tags.enabled");
    u.click("mo.tags.save");
    u.idle();
    Json c = saved(u, "tags");
    CHECK(c["enabled"].asBool());
    CHECK_EQ(c["items"].size(), (size_t)2);
    CHECK_EQ(c["items"].at(0)["text"].asStr(), "changed");
    CHECK_EQ(c["items"].at(1)["name"].asStr(), "tag2");
    // the right one was removed
    CHECK_EQ(c["items"].at(1)["text"].asStr(), "text2");
}

TEST(ui_mods_tickets_post_list_close_read) {
    Ui u(false);
    u.modServer();
    u.go(Page::Tickets);
    u.idle();
    u.click("mo.tickets.enabled");
    choose(u, "mo.tickets.staff", "Mod");
    u.click("mo.tickets.save");
    u.idle();
    CHECK_EQ(saved(u, "tickets")["staff"].asStr(), "50");
    u.click("mo.tickets.post");
    u.idle();
    CHECK_EQ(sentTo(u, "100"), (size_t)0);
    choose(u, "mo.tickets.where", "#general");
    u.click("mo.tickets.post");
    u.idle();
    CHECK_EQ(sentTo(u, "100"), (size_t)1);
    Json m = u.member("21");
    m["permissions"] = "0";
    u.r.c->engine().modules.button(jobj({{"guild_id", "1"}, {"channel_id", "100"}, {"member", m}}),
                                   "vg:ticket:open");
    u.go(Page::Dashboard);
    u.go(Page::Tickets);
    u.idle();
    CHECK(u.seen("alice"));
    CHECK(u.seen("Open"));
    u.click("tk.rows#0");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(!u.r.c->engine().modules.tickets("1").at(0)["open"].asBool());
    CHECK(u.seen("Closed by"));
    u.click("tk.rows#0");
    u.idle();
    CHECK(u.dialogOpen());
    CHECK(u.seen("Ticket #1"));
    u.dialogCancel();
}

TEST(ui_mods_bulk_ban_cleanup_voice) {
    Ui u(false);
    u.modServer();
    for (int i = 0; i < 3; i++) {
        u.r.d.addMember("1", std::to_string(400 + i), "raider" + std::to_string(i));
        if (i) {
            std::lock_guard<std::recursive_mutex> l(u.r.d.mu);
            u.r.d.guilds["1"].members[std::to_string(400 + i)]["joined_at"] = isoUtc(nowSec() - 30);
        }
    }
    u.go(Page::Bulk);
    u.idle();
    u.click("bk.bango");
    CHECK(!u.dialogOpen());
    u.type("bk.ids", "400 23");
    u.click("bk.bango");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    // asks first
    CHECK(!u.banned("400"));
    u.click("bk.bango");
    u.idle();
    u.dialogOk();
    u.idle();
    CHECK(u.banned("400"));
    CHECK(!u.banned("23"));
    CHECK(u.seen("Banned 1 of 2"));
    u.click("bk.look");
    u.idle();
    CHECK(u.seen("2 people"));
    CHECK(u.seen("raider1"));
    u.click("bk.banall");
    u.idle();
    u.dialogOk();
    u.idle();
    CHECK(u.banned("401"));
    CHECK(u.banned("402"));
    CHECK(!u.banned("21"));
    u.r.d.inVoice.insert("21");
    u.type("bk.who", "alice");
    u.click("bk.voicego");
    u.idle();
    CHECK(u.member("21")["mute"].asBool());
}

TEST(ui_mods_insights_shows_the_team) {
    Ui u(false);
    u.modServer();
    for (int i = 0; i < 3; i++)
        u.r.call("act", jobj({{"gid", "1"}, {"uid", "21"}, {"kind", "warn"}, {"reason", "x"}}));
    u.go(Page::Insights);
    u.idle();
    CHECK(u.seen("3 actions in total"));
    CHECK(u.seen("alice  (3)"));
    CHECK(u.seen("3 x warn"));
    u.click("in.range#0");
    u.idle();
    CHECK(u.seen("3 actions in total"));
}

TEST(ui_mods_purge_kinds_really_filter) {
    Ui u(false);
    u.modServer();
    u.say("21", "hello");
    u.say("21", "see https://x.example");
    u.say("22", "bob here");
    u.go(Page::ModTools);
    u.idle();
    choose(u, "mt.channel", "#general");
    choose(u, "mt.mode", "Messages with links");
    u.click("mt.purge");
    u.idle();
    if (u.dialogOpen()) {
        u.dialogOk();
        u.idle();
    }
    // in v11 every kind deleted everything
    CHECK_EQ(u.history("100"), (size_t)2);
    choose(u, "mt.mode", "One person (type below)");
    u.type("mt.extra", "22");
    u.click("mt.purge");
    u.idle();
    if (u.dialogOpen()) {
        u.dialogOk();
        u.idle();
    }
    CHECK_EQ(u.history("100"), (size_t)1);
}
