// Bots, Profile, Presence, Modules and Customize, driven by clicks against the fake Discord.
#include <fstream>
#include "../t.h"
#include "uirig.h"
using namespace uirig;

static std::string clip2() {
    const char* c = ImGui::GetClipboardText();
    return c ? c : "";
}

TEST(ui_bots_add_rename_use_remove) {
    Ui u(false);
    u.modServer();
    u.r.d.altTokens.insert("SECOND_" + std::string(40, 'y'));
    u.go(Page::Bots);
    u.idle();
    CHECK(u.seen("No bots saved yet."));
    u.click("bots.add");
    u.idle();
    CHECK(u.dialogOpen());
    u.type("bots.token", "short");
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(u.dialogOpen());
    CHECK(u.seen("does not look like a bot token"));
    u.type("bots.token", std::string(60, 'w'));
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(u.seen("token is wrong"));
    u.type("bots.token", u.r.d.botToken);
    u.type("bots.nick", "Main bot");
    u.dialogOk();
    u.idle();
    u.idle();
    u.secs(0.3);
    CHECK(!u.dialogOpen());
    CHECK(u.seen("Main bot"));
    CHECK(u.seen("In use"));
    CHECK(!u.seen(u.r.d.botToken));
    u.click("bots.add");
    u.idle();
    u.type("bots.token", u.r.d.botToken);
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(u.seen("already in your list"));
    u.dialogCancel();
    u.click("bots.add");
    u.idle();
    u.type("bots.token", "SECOND_" + std::string(40, 'y'));
    u.type("bots.nick", "Spare");
    u.dialogOk();
    u.idle();
    u.idle();
    u.secs(0.3);
    // the one in use has no "Use" button
    CHECK(u.has("bots.1.rename"));
    CHECK(u.has("bots.1.use"));
    CHECK(!u.has("bots.0.use"));
    u.click("bots.1.rename");
    u.idle();
    u.type("bots.rename", "Backup bot");
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(u.seen("Backup bot"));
    u.click("bots.1.use");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    CHECK(u.has("bots.1.use"));
    u.click("bots.1.use");
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    u.secs(0.3);
    // now the other one is in use
    CHECK(u.has("bots.0.use"));
    CHECK(!u.has("bots.1.use"));
    u.click("bots.0.remove");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    CHECK(u.has("bots.1.rename"));
    u.click("bots.0.remove");
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(!u.has("bots.1.rename"));
    CHECK(u.has("bots.0.rename"));
    CHECK_EQ(u.r.call("bots")["bots"].size(), 1u);
    CHECK_EQ(u.r.call("bots")["bots"].at(0)["name"].asStr(), "Backup bot");
    // never written in the clear
    std::string raw;
    readFile(pathJoin(u.r.home(), "bots.json"), raw);
    CHECK(raw.find(u.r.d.botToken) == std::string::npos);
}

TEST(ui_profile_edit_name_about_and_picture) {
    Ui u(false);
    u.modServer();
    u.r.d.botProfile["avatar"] = "abc123";
    u.go(Page::Profile);
    u.idle();
    u.secs(0.3);
    CHECK(u.seen("Signed in as RestoreBot"));
    CHECK(u.seen("Keeping the current picture"));
    u.click("pf.save");
    u.idle();
    CHECK(u.seen("Nothing to change"));
    u.type("pf.name", "Guardian");
    u.type("pf.about", "I keep watch.");
    u.click("pf.save");
    u.idle();
    u.idle();
    u.secs(0.3);
    CHECK_EQ(u.r.d.botProfile["username"].asStr(), "Guardian");
    CHECK_EQ(u.r.d.appProfile["description"].asStr(), "I keep watch.");
    // Discord's own rule, explained
    u.type("pf.name", "x");
    u.click("pf.save");
    u.idle();
    u.idle();
    CHECK(u.seen("2 to 32"));
    // a picture: not a picture first, then a real PNG
    std::string txt = u.r.home() + "/not_a_picture.png";
    writeFile(txt, "hello, I am text");
    u.picks["Choose a picture"] = txt;
    u.click("pf.choose");
    u.idle();
    CHECK(u.seen("Pick a PNG, JPG or GIF"));
    CHECK(!u.has("pf.forget"));
    std::string png = u.r.home() + "/me.png";
    std::string bytes = "\x89PNG\r\n\x1a\n";
    bytes.append(std::string("\0\0\0\rIHDR", 8));
    bytes += std::string(200, 'p');
    writeFile(png, bytes);
    u.picks["Choose a picture"] = png;
    u.click("pf.choose");
    u.idle();
    CHECK(u.seen("New picture: me.png"));
    CHECK(u.has("pf.forget"));
    u.click("pf.forget");
    u.idle();
    CHECK(u.seen("Keeping the current picture"));
    u.click("pf.choose");
    u.idle();
    u.type("pf.name", "Guardian");
    u.click("pf.save");
    u.idle();
    u.idle();
    u.secs(0.3);
    // sent, and the choice is forgotten
    CHECK(u.r.d.botProfile["avatar"].isStr());
    CHECK(!u.has("pf.forget"));
}

TEST(ui_profile_banner_tags_status_and_one_server) {
    Ui u(false);
    u.modServer();
    u.r.d.addMember("1", "900", "RestoreBot", {});
    u.go(Page::Profile);
    u.idle();
    u.secs(0.3);
    CHECK(u.seen("No banner yet"));
    // the preview follows while typing
    u.type("pf.about", "I guard the gates.");
    u.type("pf.tags", "security, fun");
    u.idle();
    CHECK(u.seen("I guard the gates."));
    std::string gif = u.r.home() + "/wide.gif";
    writeFile(gif, "GIF89a" + std::string(100, 'g'));
    u.picks["Choose a banner"] = gif;
    u.click("pf.banner.choose");
    u.idle();
    CHECK(u.seen("New banner: wide.gif"));
    u.click("pf.save");
    u.idle();
    u.idle();
    u.secs(0.3);
    CHECK(startsWith(u.r.d.botProfile["banner"].asStr(), "data:image/gif;base64,"));
    CHECK_EQ(u.r.d.appProfile["tags"].size(), (size_t)2);
    CHECK(u.seen("Keeping the current banner"));
    // one click sets the dot
    u.click("pf.dot.dnd");
    u.idle();
    u.secs(0.3);
    CHECK_EQ(u.r.c->engine().statusCfg()["status"].asStr(), "dnd");
    // off again
    u.click("pf.banner.remove");
    u.idle();
    CHECK(u.seen("taken off when you save"));
    u.click("pf.save");
    u.idle();
    u.idle();
    u.secs(0.3);
    CHECK(u.r.d.botProfile["banner"].isNull());
}

TEST(ui_profile_in_one_server) {
    Ui u(false);
    u.H = 1700.f;
    ImGui::GetIO().DisplaySize.y = u.H;
    u.modServer();
    u.r.d.addMember("1", "900", "RestoreBot", {});
    u.go(Page::Profile);
    u.idle();
    u.secs(0.5);
    CHECK(u.seen("Same picture as everywhere"));
    u.type("pf.sv.nick", "Gatekeeper");
    u.click("pf.sv.save");
    u.idle();
    u.idle();
    u.secs(0.3);
    CHECK_EQ(u.r.d.guilds["1"].members["900"]["nick"].asStr(), "Gatekeeper");
    CHECK(u.r.d.botProfile["username"].isNull());
}

TEST(ui_profile_without_a_bot_points_to_connect) {
    Ui u(false);
    u.go(Page::Profile);
    u.idle();
    u.secs(0.3);
    CHECK(u.seen("Connect your bot first"));
    CHECK(u.has("pf.connect"));
    u.click("pf.connect");
    CHECK_EQ(std::string(PageKey(u.page())), "connect");
}

TEST(ui_presence_status_and_rich_presence) {
    Ui u(false);
    u.modServer();
    u.go(Page::Presence);
    u.idle();
    u.secs(0.3);
    CHECK(u.seen("Bot status"));
    CHECK(u.seen("Rich Presence"));
    u.click("pr.status");
    u.idle();
    u.click("pr.status:Idle");
    u.click("pr.type");
    u.idle();
    u.click("pr.type:Watching");
    u.type("pr.text", "the server");
    u.click("pr.apply");
    u.idle();
    u.idle();
    Json bs = u.r.call("botStatus")["cfg"];
    CHECK_EQ(bs["status"].asStr(), "idle");
    CHECK_EQ(bs["type"].asStr(), "watching");
    CHECK_EQ(bs["text"].asStr(), "the server");
    // Rich Presence: a bad Application ID is explained, a good one saves
    u.click("pr.enabled");
    u.type("pr.client_id", "nope");
    u.click("pr.saverich");
    u.idle();
    u.idle();
    u.secs(0.3);
    CHECK(u.seen("Application ID") &&
          (u.seen("number") || u.seen("digits") || u.seen("not accepted") || u.seen("Needs")));
    u.type("pr.client_id", "123456789012345678");
    u.type("pr.frames.0.details", "Guarding {server}");
    size_t before = u.r.call("rich")["cfg"]["frames"].size();
    CHECK_EQ(before, 2u);
    CHECK(!u.has("pr.frames.2.details"));
    u.click("pr.addframe");
    u.idle();
    CHECK(u.has("pr.frames.2.details"));
    u.type("pr.frames.2.details", "Third card");
    u.click("pr.removeframe0");
    u.idle();
    CHECK(!u.has("pr.frames.2.details"));
    CHECK(u.has("pr.frames.1.details"));
    u.click("pr.saverich");
    u.idle();
    u.idle();
    Json rc = u.r.call("rich")["cfg"];
    CHECK_EQ(rc["client_id"].asStr(), "123456789012345678");
    CHECK(rc["enabled"].asBool());
    CHECK_EQ(rc["frames"].size(), 2u);
    CHECK_EQ(rc["frames"].at(1)["details"].asStr(), "Third card");
    u.click("pr.preset.Private");
    u.idle();
    u.idle();
    u.click("pr.saverich");
    u.idle();
    u.idle();
    // the preset keeps the ID
    CHECK(u.r.call("rich")["cfg"]["privacy"].asBool());
    CHECK_EQ(u.r.call("rich")["cfg"]["client_id"].asStr(), "123456789012345678");
    u.click("pr.var.{version}");
    CHECK_EQ(clip2(), "{version}");
}

TEST(ui_presence_status_streaming_shows_the_link_box) {
    Ui u(false);
    u.modServer();
    u.go(Page::Presence);
    u.idle();
    u.secs(0.3);
    CHECK(!u.has("pr.url"));
    u.click("pr.type");
    u.idle();
    u.click("pr.type:Streaming");
    u.idle();
    CHECK(u.has("pr.url"));
}

TEST(ui_modules_overview_opens_each_module) {
    Ui u(false);
    u.modServer();
    u.go(Page::Modules);
    u.idle();
    u.secs(0.3);
    CHECK(u.has("md.moderation"));
    CHECK(u.has("md.music"));

    struct T {
        const char* id;
        const char* page;
    } t[] = {{"md.moderation", "moderation"},
             {"md.modtools", "modtools"},
             {"md.cases", "cases"},
             {"md.antiraid", "antiraid"},
             {"md.automod", "automod"},
             {"md.slash", "slash"},
             {"md.modbuttons", "modbuttons"},
             {"md.database", "database"},
             {"md.presence", "presence"},
             {"md.music", "music"},
             {"md.levels", "levels"},
             {"md.giveaways", "giveaways"},
             {"md.rooms", "rooms"}};

    for (const T& x : t) {
        u.go(Page::Modules);
        u.idle();
        u.click(x.id);
        u.idle();
        CHECK_EQ(std::string(PageKey(u.page())), std::string(x.page));
    }
}

TEST(ui_modules_reflect_what_is_switched_on) {
    Ui u(false);
    u.modServer();
    u.r.call("setAutomod", jobj({{"gid", "1"}, {"settings", jobj({{"enabled", true}})}}));
    u.go(Page::Modules);
    u.idle();
    u.secs(0.3);
    CHECK(u.seen("needs the bot online"));
    CHECK(u.seen("On"));
}

TEST(ui_customize_theme_motion_and_reset) {
    Ui u(false);
    u.go(Page::Customize);
    u.idle();
    CHECK_EQ(u.st()["cfg"]["ui"]["theme"].asStr(), "crimson");
    int n = 0;
    const ThemeDef* ts = Themes(&n);
    CHECK(n >= 4);
    std::string other = ts[1].key;
    if (other == "crimson")
        other = ts[2].key;
    u.click("cz.theme." + other);
    u.idle();
    u.idle();
    CHECK_EQ(u.st()["cfg"]["ui"]["theme"].asStr(), other);
    // every swatch is reachable and works
    for (int i = 0; i < n; i++) {
        u.click(std::string("cz.theme.") + ts[i].key);
        u.idle();
        CHECK_EQ(u.st()["cfg"]["ui"]["theme"].asStr(), std::string(ts[i].key));
    }
    // shapes
    CHECK_EQ(Corner(10.f), 10.f);
    u.click("cz.shape:Square");
    u.idle();
    CHECK_EQ(u.st()["cfg"]["ui"]["shape"].asStr(), "square");
    CHECK_EQ(Corner(10.f), 0.f);
    CHECK_EQ(ImGui::GetStyle().FrameRounding, 0.f);
    u.click("cz.shape:Round");
    u.idle();
    CHECK(Corner(10.f) > 10.f);
    // a theme keeps the shape
    u.click("cz.theme.gold");
    u.idle();
    CHECK(ImGui::GetStyle().FrameRounding > 8.f);
    u.click("cz.motion");
    u.idle();
    u.secs(1.2);
    CHECK(!u.st()["cfg"]["ui"]["motion"].asBool());
    u.click("cz.reset");
    u.idle();
    u.idle();
    u.secs(1.2);
    CHECK_EQ(u.st()["cfg"]["ui"]["theme"].asStr(), "crimson");
    CHECK_EQ(u.st()["cfg"]["ui"]["shape"].asStr(), "classic");
    CHECK_EQ(Corner(10.f), 10.f);
    CHECK(u.st()["cfg"]["ui"]["motion"].asBool());
}

TEST(ui_text_on_a_theme_can_be_read) {
    int n = 0;
    const ThemeDef* t = Themes(&n);
    auto light = [](ImU32 c) {
        return ((c >> IM_COL32_R_SHIFT) & 255) * 0.299f + ((c >> IM_COL32_G_SHIFT) & 255) * 0.587f +
               ((c >> IM_COL32_B_SHIFT) & 255) * 0.114f;
    };
    std::set<std::string> keys;
    for (int i = 0; i < n; i++) {
        keys.insert(t[i].key);
        CHECK(std::fabs(light(TextOn(t[i].accent)) - light(t[i].accent)) > 95.f);
        CHECK(light(t[i].card) < 40.f);
    }
    CHECK_EQ(keys.size(), (size_t)n);
}
