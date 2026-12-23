// Settings, License, News, Updates and the Owner panel, driven by clicks - the owner and a customer, each
// with their own window.
#include <fstream>
#include "../t.h"
#include "uirig.h"
#include "../../src/ui/whatsnew.h"
#include "../../src/core/version.h"
using namespace uirig;
using orig::kPub;
using orig::kSeed;

static Json cfgOf(Ui& u) {
    return u.st()["cfg"];
}

TEST(ui_settings_switches_speed_and_reset) {
    Ui u(false);
    u.go(Page::Settings);
    u.idle();
    CHECK(cfgOf(u)["options"]["copy_roles"].asBool());
    u.click("set.opt.copy_roles");
    u.idle();
    u.secs(1.2);
    u.idle();
    // saved the moment it was clicked
    CHECK(!cfgOf(u)["options"]["copy_roles"].asBool());
    u.click("set.opt.dry_run");
    u.idle();
    CHECK(cfgOf(u)["options"]["dry_run"].asBool());
    u.click("set.speed#3");
    u.idle();
    CHECK(cfgOf(u)["options"]["delay_seconds"].asNum() > 3.9);
    u.click("set.speed#0");
    u.idle();
    CHECK(cfgOf(u)["options"]["delay_seconds"].asNum() < 0.6);
    // typed values save by themselves after a pause
    u.type("set.delay", "7");
    u.blur();
    u.secs(1.2);
    u.idle();
    CHECK_EQ((long long)cfgOf(u)["options"]["delay_seconds"].asNum(), 7LL);
    u.type("set.delay", "500");
    u.blur();
    u.secs(1.2);
    u.idle();
    // clamped to what is allowed
    CHECK(cfgOf(u)["options"]["delay_seconds"].asNum() <= 30.0);
    u.click("set.fullscreen");
    u.idle();
    CHECK(cfgOf(u)["window"]["fullscreen"].asBool());
    u.click("set.fullscreen");
    u.idle();
    CHECK(!cfgOf(u)["window"]["fullscreen"].asBool());
    u.click("set.opt.check_updates");
    u.idle();
    CHECK(!cfgOf(u)["options"]["check_updates"].asBool());
    u.click("set.reset");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    CHECK(cfgOf(u)["options"]["dry_run"].asBool());
    u.click("set.reset");
    u.idle();
    u.dialogOk();
    u.idle();
    u.secs(1.2);
    CHECK(!cfgOf(u)["options"]["dry_run"].asBool());
    CHECK(cfgOf(u)["options"]["copy_roles"].asBool());
    CHECK(cfgOf(u)["options"]["check_updates"].asBool());
}

TEST(ui_settings_data_folder_machine_id_quit_and_shortcut) {
    Ui u(false);
    u.go(Page::Settings);
    u.idle();
    u.click("set.openfolder");
    u.idle();
    CHECK(!u.r.openedPaths.empty());
    CHECK_EQ(u.r.openedPaths.back(), u.r.home());
    u.click("set.privacy");
    u.idle();
    CHECK(u.r.openedUrls.back().find("PRIVACY.md") != std::string::npos);
    u.click("set.terms");
    u.idle();
    CHECK(u.r.openedUrls.back().find("TERMS.md") != std::string::npos);
    u.click("set.copymachine");
    CHECK_EQ(std::string(ImGui::GetClipboardText()), "VM-AAAAAAAAAAAA");
    u.click("set.goupdates");
    CHECK_EQ(std::string(PageKey(u.page())), "updates");
    u.go(Page::Settings);
    CHECK(!u.app->QuitRequested());
    u.click("set.quit");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    CHECK(!u.app->QuitRequested());
    u.click("set.quit");
    u.idle();
    u.dialogOk();
    u.frame();
    CHECK(u.app->QuitRequested());
}

TEST(ui_license_activate_and_remove) {
    Ui u(false);
    u.go(Page::License);
    u.idle();
    CHECK(u.seen("Free plan"));
    CHECK(u.seen("FREE"));
    // nothing typed
    u.click("lic.activate");
    u.idle();
    CHECK(u.seen("Paste your key"));
    u.type("lic.key", "VNGD-AAAA-1111");
    u.click("lic.activate");
    u.idle();
    CHECK(!u.st()["license"]["active"].asBool());
    CHECK(u.seen("key"));
    std::string forged = license::makeKey(orig::kOtherSeed, 1, 0, 0, 5, 0);
    u.type("lic.key", forged);
    u.click("lic.activate");
    u.idle();
    CHECK(!u.st()["license"]["active"].asBool());
    std::string good = license::makeKey(kSeed, 1, 0, 0, 77, 0);
    u.type("lic.key", good);
    u.click("lic.activate");
    u.idle();
    u.idle();
    CHECK(u.st()["license"]["active"].asBool());
    CHECK(u.seen("Lifetime"));
    CHECK(u.seen("Key number: 77"));
    CHECK(u.seen("PREMIUM"));
    // the key text isn't kept on screen
    CHECK(!u.seen(good));
    // an ordinary key doesn't open the owner page
    CHECK(!u.st()["owner"]["visible"].asBool());
    CHECK(!u.has("nav.owner"));
    u.click("lic.copymachine");
    CHECK_EQ(std::string(ImGui::GetClipboardText()), "VM-AAAAAAAAAAAA");
    u.click("lic.remove");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    CHECK(u.st()["license"]["active"].asBool());
    u.click("lic.remove");
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(!u.st()["license"]["active"].asBool());
    CHECK(u.seen("Free plan"));
}

TEST(ui_license_enter_key_activates_and_founder_key_shows_owner_in_the_menu) {
    Ui u(false);
    u.go(Page::License);
    u.idle();
    CHECK(!u.has("nav.owner"));
    std::string founder = license::makeKey(kSeed, 1, 2, 0, 500, 0);
    // Enter works as well as the button
    u.type("lic.key", founder);
    u.enter();
    u.idle();
    u.idle();
    CHECK(u.st()["license"]["active"].asBool());
    CHECK(u.seen("MAIN FOUNDER"));
    u.secs(0.5);
    CHECK(u.has("nav.owner") || u.app->Current() == Page::License);
    u.reveal("nav.owner");
    CHECK(u.has("nav.owner"));
}

TEST(ui_news_list_read_and_refresh) {
    // the owner publishes two notes for everybody
    Ui u(false);
    u.r.call("app.activate", jobj({{"key", license::makeKey(kSeed, 1, 2, 0, 500, 0)}}));
    u.r.call("owner.save", jobj({{"key", kSeed}, {"token", u.r.g.token}, {"repo", u.r.g.repo}}));
    u.r.call("owner.broadcast",
             jobj({{"title", "Welcome back"}, {"body", "Version 11 is here."}, {"kind", "info"}}));
    u.r.call("owner.broadcast",
             jobj({{"title", "Careful!"}, {"body", "Do not share your token."}, {"kind", "warn"}}));
    u.go(Page::News);
    u.idle();
    CHECK(u.seen("Welcome back"));
    CHECK(u.seen("Careful!"));
    CHECK_EQ(u.st()["news"]["unread"].asInt(), 2LL);
    u.click("news.list#0");
    u.idle();
    u.idle();
    // the detail on the right
    CHECK(u.seen("Do not share your token.") || u.seen("Version 11 is here."));
    // opening one marks it read
    CHECK_EQ(u.st()["news"]["unread"].asInt(), 1LL);
    u.click("news.readall");
    u.idle();
    u.idle();
    CHECK_EQ(u.st()["news"]["unread"].asInt(), 0LL);
    u.click("news.refresh");
    u.idle();
    u.idle();
    CHECK_EQ(u.st()["news"]["count"].asInt(), 2LL);
}

TEST(ui_updates_check_install_restart) {
    Ui u(false);
    // the owner has published 12.3.0
    {
        owner::OwnerConfig oc = orig::cfgFor(u.r.g);
        owner::Kit kit(&u.r.g, oc);
        kit.publicKeyHex = kPub;
        kit.issuedLog = u.r.td.file("issued.txt");
        std::string exe = u.r.td.file("pub.exe");
        writeFile(exe, orig::fakeExe("12.3.0"));
        kit.publish(exe, "Shiny new things");
    }
    u.go(Page::Updates);
    u.idle();
    CHECK(u.seen("12.2.3"));
    u.click("up.check");
    u.idle();
    u.idle();
    u.secs(0.5);
    CHECK(u.st()["update"]["available"].asBool());
    CHECK(u.seen("12.3.0"));
    CHECK(u.seen("Shiny new things"));
    CHECK(u.has("up.install"));
    u.click("up.install");
    u.idle();
    u.idle();
    u.secs(0.5);
    CHECK_EQ(u.st()["update"]["installed"].asStr(), "12.3.0");
    CHECK(u.has("up.restart"));
    std::string now;
    readFile(u.r.plat.exePath, now);
    CHECK(now.find(orig::mark("12.3.0")) != std::string::npos);
    u.click("up.restart");
    u.idle();
    u.frame();
    CHECK_EQ(u.r.restarts.size(), 1u);
    CHECK(u.app->QuitRequested());
}

TEST(ui_updates_when_nothing_new_and_when_offline) {
    Ui u(false);
    u.go(Page::Updates);
    u.idle();
    u.click("up.check");
    u.idle();
    u.idle();
    u.secs(0.5);
    CHECK(!u.st()["update"]["available"].asBool());
    CHECK(u.seen("up to date") || u.seen("latest") || u.seen("Up to date"));
    u.click("up.autocheck");
    u.idle();
    CHECK(!cfgOf(u)["options"]["check_updates"].asBool());
}

// The owner panel
struct EnvGuard {
    std::string name, old;
    bool had;

    EnvGuard(const char* n, const std::string& v) : name(n) {
        const char* o = getenv(n);
        had = o != nullptr;
        if (o)
            old = o;
        setenv(n, v.c_str(), 1);
    }

    ~EnvGuard() {
        if (had)
            setenv(name.c_str(), old.c_str(), 1);
        else
            unsetenv(name.c_str());
    }
};

static void makeFounder(Ui& u) {
    u.r.call("app.activate", jobj({{"key", license::makeKey(kSeed, 1, 2, 0, 500, 0)}}));
}

static void setUpOwner(Ui& u) {
    makeFounder(u);
    u.r.call("owner.save", jobj({{"key", kSeed}, {"token", u.r.g.token}, {"repo", u.r.g.repo}}));
}

static std::string clip() {
    const char* c = ImGui::GetClipboardText();
    return c ? c : "";
}

TEST(ui_owner_page_is_hidden_from_everybody_else) {
    Ui u(false);
    u.go(Page::Owner);
    u.idle();
    CHECK(u.seen("only for the Vanguard owners"));
    CHECK(!u.has("ow.save"));
    CHECK(!u.has("nav.owner"));
}

TEST(ui_owner_setup_wizard_find_pick_save) {
    Ui u(false);
    std::string home = u.r.td.file("home");
    EnvGuard e("USERPROFILE", home);
    makeDirs(home + "/Desktop/owner_tools");
    std::string keyFile = home + "/Desktop/owner_tools/vanguard_private_key.txt";
    writeFile(keyFile, std::string(kSeed) + "\n");
    makeFounder(u);
    u.go(Page::Owner);
    u.idle();
    CHECK(u.seen("Set up the owner tools"));
    CHECK(u.seen("Your signing key"));
    CHECK(u.seen("No file chosen yet."));
    // greyed out until a key is chosen
    CHECK(u.has("ow.save!off"));
    CHECK(!u.has("ow.save"));
    u.click("ow.find");
    u.idle();
    u.idle();
    CHECK(u.seen("vanguard_private_key.txt"));
    u.click("ow.usekey#0");
    u.idle();
    CHECK(u.seen("Chosen:"));
    u.type("ow.token", u.r.g.token);
    u.click("ow.save");
    u.idle();
    u.idle();
    u.secs(0.5);
    Json o = u.st()["owner"];
    CHECK(o["loaded"].asBool());
    CHECK(o["key_ok"].asBool());
    CHECK(o["has_github"].asBool());
    CHECK_EQ(o["repo"].asStr(), u.r.g.repo);
    CHECK(u.has("ow.tab#0"));
    CHECK(u.seen("Signing key matches"));
    CHECK(u.seen("GitHub token saved"));
    // neither secret is ever drawn
    CHECK(!u.seen(kSeed));
    CHECK(!u.seen(u.r.g.token));
    CHECK(u.logs().find(kSeed) == std::string::npos);
}

TEST(ui_owner_setup_browse_wrong_things_and_zip_help) {
    Ui u(false);
    std::string home = u.r.td.file("home");
    EnvGuard e("USERPROFILE", home);
    makeDirs(home + "/Downloads");
    std::string zip = home + "/Downloads/owner_tools_2.zip";
    writeFile(zip, std::string("PK\x03\x04", 4) + std::string(100, 'z'));
    std::string notes = home + "/notes.txt";
    writeFile(notes, "just some words");
    makeFounder(u);
    u.go(Page::Owner);
    u.idle();
    u.click("ow.find");
    u.idle();
    u.idle();
    CHECK(u.seen("isn't unpacked yet"));
    u.click("ow.zip#0");
    u.idle();
    CHECK(!u.r.openedPaths.empty());
    // closed the chooser without a file
    u.click("ow.browse");
    u.idle();
    CHECK(!u.seen("Chosen:"));
    u.picks["Pick vanguard_private_key.txt"] = notes;
    u.click("ow.browse");
    u.idle();
    CHECK(u.seen("Chosen:"));
    u.click("ow.save");
    u.idle();
    u.idle();
    CHECK(u.seen("doesn't hold a Vanguard signing key"));
    CHECK(!u.st()["owner"]["loaded"].asBool());
    std::string good = home + "/vanguard_private_key.txt";
    writeFile(good, std::string(kSeed) + "\n");
    u.picks["Pick vanguard_private_key.txt"] = good;
    u.click("ow.browse");
    u.type("ow.token", "ghp bad token");
    u.click("ow.save");
    u.idle();
    u.idle();
    CHECK(u.seen("space"));
    CHECK(!u.st()["owner"]["loaded"].asBool());
    u.type("ow.token", "");
    u.type("ow.repo", "not a repo");
    u.click("ow.save");
    u.idle();
    u.idle();
    CHECK(u.seen("should look like"));
    CHECK(!fileExists(pathJoin(u.r.home(), "vanguard_owner.json")));
    // no token yet: still saved
    u.type("ow.repo", u.r.g.repo);
    u.click("ow.save");
    u.idle();
    u.idle();
    CHECK(u.st()["owner"]["loaded"].asBool());
    CHECK(u.seen("No GitHub token"));
}

TEST(ui_owner_keys_tab_makes_signed_keys) {
    Ui u(false);
    setUpOwner(u);
    u.go(Page::Owner);
    u.idle();
    u.click("ow.role");
    u.idle();
    u.click("ow.role:Co-founder");
    u.click("ow.days");
    u.idle();
    u.click("ow.days:30 days");
    u.type("ow.count", "3");
    u.blur();
    u.click("ow.makekeys");
    u.idle();
    u.idle();
    CHECK(u.seen("Made 3 keys."));
    CHECK(u.has("ow.madelist#2"));
    CHECK(!u.has("ow.madelist#3"));
    u.click("ow.madelist#1");
    std::string one = clip();
    CHECK(one.rfind("VNGD", 0) == 0 || one.size() > 20);
    license::KeyInfo ki = license::peek(one, kPub);
    CHECK_EQ(ki.role, "cofounder");
    CHECK_EQ(ki.duration, 30 * 86400);
    u.click("ow.copyall");
    std::string all = clip();
    CHECK_EQ(std::count(all.begin(), all.end(), '\n'), 3L);
    // "Recently made" lists them from issued_keys.txt
    CHECK(u.has("ow.issuedlist#0"));
    // too many: clamped to 100, not an error
    u.type("ow.count", "500");
    u.blur();
    u.click("ow.makekeys");
    u.idle();
    u.idle();
    CHECK_EQ(u.r.call("owner.issued", jobj({{"max", 500}}))["lines"].size(), 103u);
    // for one computer only
    // back at the top of the page
    u.go(Page::News);
    u.go(Page::Owner);
    u.idle();
    u.type("ow.count", "1");
    u.type("ow.machine", "VM-CCCCCCCCCCCC");
    u.blur();
    u.click("ow.makekeys");
    u.idle();
    u.idle();
    CHECK(u.seen("Made 1 key."));
    u.reveal("ow.madelist#0");
    u.idle();
    u.click("ow.madelist#0");
    CHECK(license::peek(clip(), kPub).machine == license::machineTag("VM-CCCCCCCCCCCC"));
    // the key really works for somebody else
    Customer cu(u.r, "cust", "VM-CCCCCCCCCCCC");
    CHECK(cu.call("app.activate", jobj({{"key", one}}))["active"].asBool());
    CHECK_EQ(cu.st()["license"]["badge"].asStr(), "CO-FOUNDER");
}

TEST(ui_owner_announce_tab_sends_news_everyone_can_read) {
    Ui u(false);
    setUpOwner(u);
    u.go(Page::Owner);
    u.idle();
    u.click("ow.tab#1");
    u.idle();
    // empty: the button is off
    CHECK(u.has("ow.send!off"));
    u.click("ow.kind#2");
    u.type("ow.btitle", "Maintenance tonight");
    u.type("ow.bbody", "Back in an hour.");
    u.click("ow.send");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    CHECK(!u.r.g.hasFile("news.json"));
    u.click("ow.send");
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(u.r.g.hasFile("news.json"));
    CHECK(u.seen("Sent."));
    Customer cu(u.r, "cust", "VM-CCCCCCCCCCCC");
    Json n = cu.call("app.news", jobj({{"refresh", true}}));
    CHECK_EQ(n["items"].size(), 1u);
    CHECK_EQ(n["items"].at(0)["title"].asStr(), "Maintenance tonight");
    CHECK_EQ(n["items"].at(0)["kind"].asStr(), "warn");
    CHECK_EQ(cu.st()["news"]["unread"].asInt(), 1LL);
}

TEST(ui_owner_bans_tab_bans_lists_and_lifts) {
    Ui u(false);
    setUpOwner(u);
    u.go(Page::Owner);
    u.idle();
    u.click("ow.tab#2");
    u.idle();
    u.idle();
    CHECK(u.seen("Nobody is banned."));
    u.type("ow.bkey", "12ab");
    u.type("ow.bmachine", "VM-CCCCCCCCCCCC");
    u.click("ow.ban");
    u.idle();
    CHECK(u.seen("just digits"));
    CHECK(!u.dialogOpen());
    u.type("ow.bkey", "");
    u.type("ow.breason", "Resold keys");
    u.click("ow.ban");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    CHECK_EQ(u.r.call("owner.banlist")["machines"].size(), 0u);
    u.click("ow.ban");
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    Json bl = u.r.call("owner.banlist");
    CHECK_EQ(bl["machines"].size(), 1u);
    CHECK_EQ(bl["machines"].at(0).asStr(), "VM-CCCCCCCCCCCC");
    CHECK_EQ(bl["message"].asStr(), "Resold keys");
    u.secs(0.3);
    CHECK(u.has("ow.banlist#0"));
    CHECK(u.seen("VM-CCCCCCCCCCCC"));
    // the banned customer is locked out the next time their copy checks
    Customer cu(u.r, "cust", "VM-CCCCCCCCCCCC");
    cu.c->pollNow(true);
    CHECK(!cu.st()["banned"].asStr().empty());
    CHECK(cu.st()["banned"].asStr().find("Resold keys") != std::string::npos);
    // lift it
    // nothing selected yet
    CHECK(u.has("ow.unban!off"));
    u.click("ow.banlist#0");
    u.click("ow.unban");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK_EQ(u.r.call("owner.banlist")["machines"].size(), 0u);
    cu.c->pollNow(true);
    CHECK(cu.st()["banned"].asStr().empty());
    // by key number
    u.type("ow.bmachine", "");
    u.type("ow.bkey", "4242");
    u.click("ow.ban");
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK_EQ(u.r.call("owner.banlist")["keys"].at(0).asInt(), 4242LL);
}

TEST(ui_owner_publish_tab_dry_run_publish_and_customer_update) {
    Ui u(false);
    setUpOwner(u);
    u.go(Page::Owner);
    u.idle();
    u.click("ow.tab#3");
    u.idle();
    std::string built = u.r.td.file("build/Vanguard.exe");
    makeDirs(u.r.td.file("build"));
    writeFile(built, orig::fakeExe("12.4.0", 150000, 'q'));
    // empty path = this very copy (12.2.3): fine to look at
    u.click("ow.dry");
    u.idle();
    u.idle();
    u.type("ow.exe", u.r.td.file("nothing.exe"));
    u.click("ow.dry");
    u.idle();
    u.idle();
    CHECK(u.seen("Couldn't read"));
    u.picks["Pick the Vanguard.exe to publish"] = built;
    u.click("ow.exebrowse");
    u.idle();
    // looking never uploads
    u.click("ow.dry");
    u.idle();
    u.idle();
    CHECK(u.seen("12.4.0"));
    CHECK(u.seen("v12.4.0"));
    CHECK_EQ(u.r.g.releases.size(), 0u);
    u.type("ow.notes", "Fixes and shiny things");
    u.click("ow.publishgo");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    CHECK_EQ(u.r.g.releases.size(), 0u);
    u.click("ow.publishgo");
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    u.secs(0.5);
    u.idle();
    CHECK_EQ(u.r.g.releases.size(), 1u);
    CHECK(u.seen("Published v12.4.0"));
    CHECK(u.has("ow.openrel"));
    CHECK_EQ(u.r.g.releases[0].assets.count("Vanguard.exe"), 1u);
    CHECK_EQ(u.r.g.releases[0].assets.count("Vanguard.exe.sig"), 1u);
    u.click("ow.openrel");
    u.idle();
    CHECK(!u.r.openedUrls.empty());
    CHECK(u.r.openedUrls.back().find("v12.4.0") != std::string::npos);
    u.click("ow.copyrel");
    CHECK(clip().find("v12.4.0") != std::string::npos);
    // publishing the same version again is refused with a reason, and the panel is free afterwards
    u.click("ow.publishgo");
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(u.seen("already"));
    CHECK_EQ(u.r.g.releases.size(), 1u);
    CHECK(!u.st()["owner"]["busy"].asBool());
    // a customer is offered it, verifies the signature, installs it
    Customer cu(u.r, "cust", "VM-CCCCCCCCCCCC");
    cu.call("app.updateCheck");
    cu.c->settle();
    CHECK(cu.st()["update"]["available"].asBool());
    CHECK_EQ(cu.st()["update"]["version"].asStr(), "12.4.0");
    cu.call("app.updateInstall");
    cu.c->settle();
    CHECK_EQ(cu.st()["update"]["installed"].asStr(), "12.4.0");
    std::string now;
    readFile(cu.exe, now);
    CHECK(now.find(orig::mark("12.4.0")) != std::string::npos);
}

TEST(ui_owner_publish_failure_is_explained_and_recoverable) {
    Ui u(false);
    setUpOwner(u);
    u.go(Page::Owner);
    u.idle();
    u.click("ow.tab#3");
    u.idle();
    std::string built = u.r.td.file("build/Vanguard.exe");
    makeDirs(u.r.td.file("build"));
    writeFile(built, orig::fakeExe("12.4.0", 150000, 'q'));
    u.type("ow.exe", built);
    u.r.g.failUploads.insert("Vanguard.exe.sig");
    u.click("ow.publishgo");
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    u.secs(0.5);
    CHECK(u.seen("Upload failed"));
    CHECK_EQ(u.r.g.releases.size(), 0u);
    CHECK(!u.st()["owner"]["busy"].asBool());
    u.r.g.failUploads.clear();
    u.click("ow.publishgo");
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    u.secs(0.5);
    // the second try works
    CHECK_EQ(u.r.g.releases.size(), 1u);
}

TEST(ui_owner_setup_tab_copy_check_change_remove) {
    Ui u(false);
    setUpOwner(u);
    u.go(Page::Owner);
    u.idle();
    u.click("ow.tab#4");
    u.idle();
    CHECK(u.seen(kPub));
    u.click("ow.copypub");
    CHECK_EQ(clip(), std::string(kPub));
    u.click("ow.checkgh");
    u.idle();
    u.idle();
    CHECK(u.seen("GitHub accepted the token"));
    // only the token changes
    u.type("ow.token", "ghp_WRONGTOKEN123");
    u.click("ow.save");
    u.idle();
    u.idle();
    u.secs(0.3);
    CHECK(u.st()["owner"]["loaded"].asBool());
    CHECK(u.st()["owner"]["key_ok"].asBool());
    CHECK(u.seen("did not accept the token"));
    u.type("ow.token", u.r.g.token);
    u.click("ow.save");
    u.idle();
    u.idle();
    CHECK(u.seen("Owner tools are ready."));
    u.click("ow.remove");
    u.idle();
    CHECK(u.dialogOpen());
    u.dialogCancel();
    CHECK(u.st()["owner"]["loaded"].asBool());
    u.click("ow.remove");
    u.idle();
    u.dialogOk();
    u.idle();
    u.idle();
    CHECK(!u.st()["owner"]["loaded"].asBool());
    CHECK(u.seen("Set up the owner tools"));
    CHECK(!fileExists(pathJoin(u.r.home(), "vanguard_owner.json")));
}

TEST(ui_info_page_says_who_made_it) {
    Ui u(false);
    u.go(Page::Info);
    u.idle();
    CHECK(u.seen("Version " + u.st()["version"].asStr()));
    CHECK(u.seen("bemweee"));
    CHECK(u.seen("{github.com/bemwee}"));
    // the list belongs to this version, not to the one before
    CHECK_EQ(std::string(kNewVersion), std::string(VG_VERSION));
    CHECK(u.seen("New in version " + std::string(VG_VERSION)));
    CHECK(u.seen(std::to_string(interactions::commands().size()) + " commands"));
    CHECK(!u.seen("doesn't play music"));
    CHECK(u.seen("What it doesn't have"));
    for (const NewThing& n : kNewThings) {
        u.click(std::string("in.open.") + PageKey(n.page));
        CHECK(u.page() == n.page);
        u.go(Page::Info);
        u.idle();
    }
    u.click("in.creator");
    CHECK_EQ(u.r.openedUrls.back(), "https://github.com/bemwee");
    u.click("in.privacy");
    CHECK(u.r.openedUrls.back().find("PRIVACY.md") != std::string::npos);
    CHECK(u.dups.empty());
}

TEST(ui_account_question_login_and_sign_out) {
    Ui u(false);
    CHECK(!u.dialogOpen());
    // like the real program: asks at the start
    u.app.reset();
    u.r.opt.askSignIn = true;
    u.r.opt.signIn.discord = "111";
    u.r.opt.signIn.google = "";
    u.r.opt.signIn.port = 0;
    u.r.boot();
    u.app.reset(new App(*u.r.c));
    u.app->Init();
    u.settle();
    CHECK(u.dialogOpen());
    CHECK(u.seen("Welcome to Vanguard"));
    CHECK(u.seen("Continue with Discord"));
    CHECK(u.seen("Continue with Google"));
    // Google isn't set up in this copy
    u.click("acc.in.google");
    CHECK_EQ(u.r.openedUrls.size(), (size_t)0);
    u.click("acc.in.discord");
    u.idle();
    CHECK_EQ(u.r.openedUrls.size(), (size_t)1);
    CHECK(u.seen("Finish the login in your browser"));
    u.click("acc.stop");
    u.idle();
    CHECK(u.seen("Continue with Discord"));
    u.click("acc.ask");
    u.idle();
    CHECK(!u.st()["cfg"]["options"]["ask_signin"].asBool());
    u.dialogOk();
    CHECK(!u.dialogOpen());
    CHECK(u.seen("Sign in"));
    // signed in: the name is at the top right on every page
    u.app.reset();
    writeFile(pathJoin(u.r.home(), "account.json"),
              jobj({{"discord", jobj({{"id", "5"}, {"name", "Bem W"}, {"handle", "bem"}})}}).dump());
    u.r.boot();
    u.app.reset(new App(*u.r.c));
    u.app->Init();
    u.settle();
    CHECK(!u.dialogOpen());
    CHECK(u.seen("Bem W"));
    u.click("acc.chip");
    CHECK(u.seen("Your account"));
    CHECK(u.seen("Discord  -  @bem"));
    u.click("acc.out.discord");
    u.idle();
    CHECK(u.seen("Continue with Discord"));
    u.dialogOk();
    CHECK(!u.st()["account"]["discord"].isObj());
}
