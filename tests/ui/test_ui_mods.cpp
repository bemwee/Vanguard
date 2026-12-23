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

template <class F>
static bool waitUntil(F f, int ms) {
    for (; ms > 0 && !f(); ms -= 10)
        sleepMs(10);
    return f();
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
    // no channel picked yet: it says so and saves nothing
    u.click("mo.eventlog.enabled");
    u.click("mo.eventlog.save");
    u.idle();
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
        {Page::Names, {"names", "watch"}},
        {Page::Streamer, {"streamer"}},
        {Page::Staff, {"staff"}},
        {Page::Music, {"music"}},
        {Page::Levels, {"levels"}},
        {Page::Rooms, {"rooms"}}};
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
    // a module without a page would show up here
    CHECK_EQ(n, modules::defs().size());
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
    // the right one was removed
    Json c = saved(u, "tags");
    CHECK(c["enabled"].asBool());
    CHECK_EQ(c["items"].size(), (size_t)2);
    CHECK_EQ(c["items"].at(0)["text"].asStr(), "changed");
    CHECK_EQ(c["items"].at(1)["name"].asStr(), "tag2");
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
    // asks first
    u.go(Page::Bulk);
    u.idle();
    u.click("bk.bango");
    CHECK(!u.dialogOpen());
    u.type("bk.ids", "400 23");
    u.click("bk.bango");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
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
    // in v11 every kind deleted everything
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

// Dropdowns and dialogs must fit the window
static void manyChannels(Ui& u, int n) {
    for (int i = 0; i < n; i++)
        u.r.d.addChannel("1", std::to_string(5000 + i), "room-" + std::to_string(i), 0, "", 10 + i);
}

/// opens a dropdown, turns the wheel over the open list until the entry can be seen, and picks it
static bool pickByWheel(Ui& u, const std::string& id, const std::string& label) {
    u.click(id);
    u.run(3);
    std::string at = id + ":" + label;
    ImVec2 top = u.at(id + ".top"), end = u.at(id + ".end");
    // the whole list is inside the window
    CHECK(top.y >= 0.f && end.y <= u.H && end.y - top.y >= 200.f);
    u.mouse = ImVec2((top.x + end.x) * .5f, (top.y + end.y) * .5f);
    for (int i = 0; i < 200 && u.has(at); i++) {
        ImVec2 p = u.at(at);
        if (p.y > top.y + 10.f && p.y < end.y - 10.f) {
            u.clickAt(p);
            return !u.has(at);
        }
        u.frame();
        ImGui::GetIO().AddMouseWheelEvent(0.f, p.y > end.y - 10.f ? -1.f : 1.f);
        u.run(3);
    }
    return false;
}

TEST(ui_mods_every_channel_can_be_picked_at_any_height) {
    for (float h : {600.f, 800.f}) {
        Ui u(false);
        u.H = h;
        u.W = 900.f;
        seedModGuild(u.r.d);
        manyChannels(u, 60);
        u.r.call("app.activate", jobj({{"key", license::makeKey(orig::kSeed, 1, 0, 0, 7, 0)}}));
        u.r.cfg.secretSet("bot_token", u.r.d.botToken);
        u.r.call("app.connect");
        u.settle();
        u.r.c->engine().ensureGuild("1");
        const std::pair<Page, const char*> all[] = {
            {Page::EventLog, "mo.eventlog.channel"}, {Page::AntiNuke, "mo.antinuke.channel"},
            {Page::Tickets, "mo.tickets.channel"},   {Page::Tickets, "mo.tickets.where"},
            {Page::Reports, "mo.reports.channel"},   {Page::SelfRoles, "mo.selfroles.where"},
            {Page::Names, "mo.watch.channel"},       {Page::Streamer, "mo.streamer.channel"},
            {Page::Streamer, "mo.streamer.where"},   {Page::Streamer, "st.link.where"}};
        for (const auto& x : all) {
            u.go(x.first);
            u.idle();
            // the last one, then back up to the first
            bool down = pickByWheel(u, x.second, "#room-59"), up = pickByWheel(u, x.second, "#general");
            if (!down || !up)
                std::printf("  %s at height %.0f: down %d, up %d\n", x.second, h, down, up);
            CHECK(down);
            CHECK(up);
        }
    }
}

TEST(ui_mods_tall_dialog_keeps_its_buttons) {
    Ui u(false);
    u.H = 600.f;
    ui::Dialog dg;
    dg.title = "Long";
    dg.body = [] {
        for (int i = 0; i < 80; i++)
            ui::Text("line " + std::to_string(i));
    };
    ui::OpenDialog(dg);
    u.secs(0.5);
    ImVec2 ok = u.at("dlg.ok");
    CHECK(ok.y > 0.f && ok.y < 600.f - 10.f);
    u.dialogOk();
    CHECK(!u.dialogOpen());
}

TEST(ui_mods_streamer_go_live_end_and_links) {
    Ui u(false);
    u.modServer();
    u.go(Page::Streamer);
    u.idle();
    // nothing filled in: it says what is missing
    u.click("st.golive");
    u.idle();
    CHECK(u.seen("Your stream"));
    CHECK_EQ(sentTo(u, "100"), (size_t)0);
    u.type("mo.streamer.url", "not a link");
    choose(u, "mo.streamer.channel", "#general");
    u.click("st.golive");
    u.idle();
    CHECK(u.seen("is not a link"));
    CHECK_EQ(sentTo(u, "100"), (size_t)0);
    u.type("mo.streamer.url", "twitch.tv/alice");
    u.type("mo.streamer.name", "Alice");
    u.type("mo.streamer.title", "Speedrun night");
    CHECK(u.seen("Alice is live!"));
    CHECK(u.seen("Watch on: Twitch"));
    u.click("st.golive");
    u.idle();
    CHECK_EQ(sentTo(u, "100"), (size_t)1);
    CHECK(saved(u, "streamer")["enabled"].asBool());
    CHECK_EQ(saved(u, "streamer")["url"].asStr(), "https://twitch.tv/alice");
    CHECK(u.seen("You are live since"));
    u.click("st.end");
    u.idle();
    CHECK(!u.seen("You are live since"));
    CHECK_EQ(sentTo(u, "100"), (size_t)1);
    // all links in one card
    u.click("mo.streamer.add");
    u.type("mo.streamer.items.0.name", "Shop");
    u.type("mo.streamer.items.0.url", "shop.example.com");
    u.click("mo.streamer.save");
    u.idle();
    choose(u, "mo.streamer.where", "#modlog");
    u.click("mo.streamer.post");
    u.idle();
    CHECK_EQ(sentTo(u, "101"), (size_t)1);
    // one link
    u.type("st.link.url", "https://youtu.be/dQw4w9WgXcQ");
    u.type("st.link.title", "New video");
    choose(u, "st.link.where", "#modlog");
    u.click("st.link.post");
    u.idle();
    CHECK_EQ(sentTo(u, "101"), (size_t)2);
    CHECK(u.dups.empty());
}

TEST(ui_mods_antinuke_shows_and_puts_back_what_was_deleted) {
    Ui u(false);
    u.modServer();
    u.go(Page::AntiNuke);
    u.idle();
    CHECK(u.seen("Nothing saved yet"));
    CHECK(u.seen("Nothing was deleted"));
    u.click("mo.antinuke.enabled");
    u.click("mo.antinuke.save");
    u.idle();
    u.click("an.save");
    u.idle();
    u.secs(2.5);
    u.idle();
    CHECK(u.seen("channels and"));
    // somebody deletes the voice channel
    Engine& e = u.r.c->engine();
    Json gone = e.cache.channel("1", "102");
    CHECK(gone.isObj());
    gone["guild_id"] = "1";
    e.dispatch("CHANNEL_DELETE", gone);
    e.dispatch("GUILD_AUDIT_LOG_ENTRY_CREATE",
               jobj({{"guild_id", "1"}, {"user_id", "11"}, {"action_type", 12}, {"target_id", "102"}}));
    u.secs(2.5);
    u.idle();
    CHECK(u.has("an.all"));
    size_t before = e.cache.channels("1").size();
    u.click("an.all");
    CHECK(u.dialogOpen());
    u.dialogOk();
    u.idle();
    // the engine's clock doesn't run in these tests
    e.guard.tick();
    CHECK(waitUntil([&] { return e.cache.channels("1").size() == before + 1; }, 6000));
    CHECK(waitUntil([&] { return !e.guard.state("1")["running"].asBool(); }, 6000));
    u.secs(2.5);
    u.idle();
    CHECK(u.seen("Is back"));
    CHECK(!u.has("an.all"));
    CHECK(u.dups.empty());
}

TEST(ui_mods_staff_levels_page) {
    Ui u(false);
    u.modServer();
    u.go(Page::Staff);
    u.idle();
    CHECK(u.seen("Senior moderator"));
    CHECK(u.seen("/massban"));
    u.click("mo.staff.enabled");
    u.click("mo.staff.save");
    u.idle();
    CHECK(u.seen("add at least one"));
    // several roles at once, each gets an entry
    u.click("mo.staff.roles");
    u.click("mo.staff.roles.all");
    CHECK(u.has("mo.staff.items.2.role"));
    u.click("mo.staff.roles.none");
    CHECK(!u.has("mo.staff.items.0.role"));
    u.key(ImGuiKey_Escape);
    u.click("mo.staff.add");
    choose(u, "mo.staff.items.0.role", "Mod");
    u.type("mo.staff.items.0.also", "purge");
    u.click("mo.staff.save");
    u.idle();
    Json c = saved(u, "staff");
    CHECK(c["enabled"].asBool());
    CHECK_EQ(c["items"].at(0)["role"].asStr(), "50");
    CHECK_EQ(c["items"].at(0)["level"].asStr(), "helper");
    // the Mod role may ban by hand, a helper shouldn't
    u.secs(5.5);
    u.idle();
    CHECK(u.seen("Mod can ban, kick"));
    CHECK(u.dups.empty());
}

TEST(ui_mods_private_things_are_hidden_while_streaming) {
    Ui u(false);
    u.modServer();
    std::string machine = u.st()["machine_id"].asStr();
    u.go(Page::Settings);
    CHECK(u.seen(machine));
    u.click("set.opt.hide_private");
    u.idle();
    CHECK(!u.seen(machine));
    CHECK(!u.seen(u.r.c->home()));
    u.go(Page::License);
    CHECK(!u.seen(machine));
    // copying still gives the real one
    u.click("lic.copymachine");
    CHECK_EQ(std::string(ImGui::GetClipboardText()), machine);
}

// Nothing may stick out of its card, however small the window is
static void checkCut(Ui& u, const std::string& where) {
    u.idle(2);
    for (const std::string& id : DebugPoints().cut) {
        std::printf("  cut off on %s: %s\n", where.c_str(), id.c_str());
        tt::failures()++;
    }
}

TEST(ui_nothing_is_cut_off_in_a_small_window_moderation) {
    Ui u(false);
    u.W = 900.f;
    u.H = 600.f;
    u.modServer();
    u.r.call("start");
    for (int i = 0; i < (int)Page::Count; i++) {
        u.go((Page)i);
        checkCut(u, PageKey((Page)i));
    }
    CHECK(u.dups.empty());
}

TEST(ui_nothing_is_cut_off_in_a_small_window_restore) {
    Ui u;
    u.W = 900.f;
    u.H = 600.f;
    u.r.ready();
    for (int i = 0; i < (int)Page::Count; i++) {
        u.go((Page)i);
        checkCut(u, PageKey((Page)i));
    }
}

TEST(ui_premium_pages_say_so_and_open_with_a_key) {
    Ui u(false);
    u.modServer(false);
    for (Page p : {Page::AntiNuke, Page::EventLog, Page::Bulk, Page::Insights, Page::Names}) {
        u.go(p);
        u.idle();
        CHECK(u.seen("is part of Premium"));
        CHECK(u.has("pr.key"));
        CHECK(u.dups.empty());
    }
    // the name filter beside the watchlist is free
    CHECK(u.has("mo.names.save"));
    CHECK(!u.has("mo.watch.save"));
    for (Page p : {Page::Music, Page::Levels, Page::Rooms, Page::Streamer, Page::Giveaways, Page::AutoMod,
                   Page::AntiRaid, Page::Tickets}) {
        u.go(p);
        u.idle();
        CHECK(!u.seen("is part of Premium"));
    }
    u.go(Page::Modules);
    u.idle();
    CHECK(u.seen("Premium"));
    CHECK(!u.seen("Not available"));
    // somebody who had Anti-Nuke on is told that it stopped
    u.r.c->engine().store.setGs("1", "module.antinuke", jobj({{"enabled", true}}));
    u.go(Page::Dashboard);
    u.idle();
    u.idle();
    CHECK(u.seen("Anti-Nuke is not protecting"));
    CHECK(u.has("dash.key"));
    u.go(Page::AntiNuke);
    u.idle();
    u.click("pr.key");
    u.idle();
    CHECK(u.page() == Page::License);
    CHECK(u.seen("What Premium adds"));
    u.type("lic.key", license::makeKey(orig::kSeed, 1, 0, 0, 77, 0));
    u.click("lic.activate");
    u.idle();
    u.idle();
    u.go(Page::AntiNuke);
    u.idle();
    CHECK(!u.seen("is part of Premium"));
    CHECK(u.seen("Your saved server"));
}
