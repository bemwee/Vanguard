// test_controller_owner.cpp - the licence, news, ban, update and owner-panel actions of the whole app, owner
// and customer side by side.
#include <cstdlib>
#include "t.h"
#include "ctlrig.h"
using namespace vg;
using crig::Rig;
using orig::kOtherSeed;
using orig::kPub;
using orig::kSeed;

static std::string errOf(Controller& c, const std::string& name, const Json& p = Json::object()) {
    try {
        c.call(name, p);
    } catch (const UserError& e) {
        return e.what();
    } catch (const ApiError& e) {
        return e.what();
    }
    return "<no error>";
}

static std::string errOf(Rig& r, const std::string& name, const Json& p = Json::object()) {
    return errOf(*r.c, name, p);
}

/// a second computer: a customer's copy of Vanguard talking to the same fake GitHub
struct Customer {
    Config cfg;
    Platform plat;
    ControllerOptions opt;
    std::string dir, home, exe;
    std::unique_ptr<Controller> c;
    std::vector<std::string> restarts;

    Customer(Rig& r, const std::string& name, const std::string& machine) : cfg(r.td.file(name + ".json")) {
        dir = r.td.file(name + "_app");
        home = r.td.file(name + "_data");
        makeDirs(dir);
        exe = pathJoin(dir, "Vanguard.exe");
        writeFile(exe, orig::fakeExe("12.2.0"));
        plat.exeDir = dir;
        plat.exePath = exe;
        plat.restart = [this](const std::string& p) {
            restarts.push_back(p);
            return true;
        };
        opt = r.opt;
        opt.machineId = machine;
        opt.legacyActivations = r.td.file(name + "_legacy.json");
        opt.threads = false;
        c.reset(new Controller(&r.net, &cfg, home, plat, opt));
    }

    Json call(const std::string& n, const Json& p = Json::object()) { return c->call(n, p); }

    Json st() { return c->state(); }
};

// points the "home folder" somewhere harmless for one test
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

// Licence
TEST(ctl_license_activate_and_deactivate) {
    Rig r(false);
    CHECK(contains(errOf(r, "app.activate", jobj({{"key", "  "}})), "Paste your key"));
    CHECK(errOf(r, "app.activate", jobj({{"key", "VNGD-AAAA-1111"}})) != "<no error>");
    // not signed by the owner
    std::string forged = license::makeKey(kOtherSeed, 1, 0, 0, 5, 0);
    CHECK(errOf(r, "app.activate", jobj({{"key", forged}})) != "<no error>");
    CHECK(!r.st()["license"]["active"].asBool());
    std::string key = license::makeKey(kSeed, 1, 0, 0, 77, 0);
    Json s = r.call("app.activate", jobj({{"key", " " + key + " "}}));
    CHECK(s["active"].asBool());
    CHECK_EQ(s["key_id"].asInt(), 77);
    CHECK(s["lifetime"].asBool());
    CHECK(r.st()["license"]["active"].asBool());
    CHECK(r.logHas("Key accepted"));
    // a normal key doesn't open the owner page
    CHECK(!r.st()["owner"]["visible"].asBool());
    // remembered after a restart
    r.boot();
    CHECK(r.st()["license"]["active"].asBool());
    CHECK(!r.call("app.deactivate")["active"].asBool());
    CHECK(!r.st()["license"]["active"].asBool());
    r.boot();
    CHECK(!r.st()["license"]["active"].asBool());
}

TEST(ctl_duration_key_counts_from_first_use) {
    Rig r(false);
    std::string week = license::makeKey(kSeed, 1, 0, 0, 78, 7 * 86400);
    Json s = r.call("app.activate", jobj({{"key", week}}));
    CHECK(s["active"].asBool());
    CHECK(!s["lifetime"].asBool());
    CHECK(!s["left"].asStr().empty());
    CHECK(fileExists(pathJoin(r.home(), "license.json")));
}

TEST(ctl_founder_key_opens_the_owner_page_only_on_one_computer) {
    Rig r(false);
    CHECK(!r.st()["owner"]["visible"].asBool());
    std::string founder = license::makeKey(kSeed, 1, 2, 0, 500, 0);
    r.call("app.activate", jobj({{"key", founder}}));
    // visible so they can set up; not loaded yet
    Json o = r.st()["owner"];
    CHECK(o["visible"].asBool());
    CHECK(!o["loaded"].asBool());
    CHECK_EQ(r.st()["license"]["badge"].asStr(), "MAIN FOUNDER");
    // the data folder copied onto another computer: the key stops working there
    r.opt.machineId = "VM-BBBBBBBBBBBB";
    r.boot();
    Json l = r.st()["license"];
    CHECK(!l["active"].asBool());
    CHECK(contains(l["error"].asStr(), "another computer"));
    CHECK(!r.st()["owner"]["visible"].asBool());
    r.opt.machineId = "VM-AAAAAAAAAAAA";
    r.boot();
    CHECK(r.st()["license"]["active"].asBool());
    CHECK(r.st()["owner"]["visible"].asBool());
}

// News
TEST(ctl_news_unread_read_and_persist) {
    Rig r(false);
    r.writeOwnerFile();
    r.boot();
    CHECK_EQ(r.call("app.news")["items"].size(), 0u);
    r.call("owner.broadcast", jobj({{"title", "Hello"}, {"body", "World"}, {"kind", "info"}}));
    Json n = r.call("app.news");
    CHECK_EQ(n["items"].size(), 1u);
    CHECK_EQ(n["unread"].asInt(), 1);
    CHECK(!n["items"].at(0)["read"].asBool());
    CHECK_EQ(n["items"].at(0)["title"].asStr(), "Hello");
    CHECK_EQ(r.st()["news"]["unread"].asInt(), 1);
    r.call("app.newsRead", jobj({{"id", n["items"].at(0)["id"].text()}}));
    CHECK_EQ(r.st()["news"]["unread"].asInt(), 0);
    CHECK(r.call("app.news")["items"].at(0)["read"].asBool());
    // "read" is remembered
    r.boot();
    r.c->pollNow();
    CHECK_EQ(r.st()["news"]["count"].asInt(), 1);
    CHECK_EQ(r.st()["news"]["unread"].asInt(), 0);
    r.call("owner.broadcast", jobj({{"title", "Second"}, {"body", "b"}}));
    // newest first
    CHECK_EQ(r.st()["news"]["unread"].asInt(), 1);
    CHECK_EQ(r.call("app.news")["items"].at(0)["title"].asStr(), "Second");
    r.call("owner.broadcast", jobj({{"title", "Third"}, {"body", "c"}}));
    CHECK_EQ(r.st()["news"]["unread"].asInt(), 2);
    r.call("app.newsRead", jobj({{"all", true}}));
    CHECK_EQ(r.st()["news"]["unread"].asInt(), 0);
}

TEST(ctl_news_forged_and_offline) {
    Rig r(false);
    r.writeOwnerFile();
    r.boot();
    r.call("owner.broadcast", jobj({{"title", "Real"}, {"body", "b"}}));
    CHECK_EQ(r.st()["news"]["count"].asInt(), 1);
    // offline keeps what was there
    r.g.offline = true;
    r.c->pollNow();
    CHECK(!r.st()["news"]["reachable"].asBool());
    CHECK_EQ(r.st()["news"]["count"].asInt(), 1);
    CHECK_EQ(r.call("app.news")["items"].size(), 1u);
    r.g.offline = false;
    r.c->pollNow();
    CHECK(r.st()["news"]["reachable"].asBool());
    Json payload = jobj({{"items", jarr({jobj({{"id", "x1"},
                                               {"title", "Free money"},
                                               {"body", "click here"},
                                               {"kind", "info"},
                                               {"time", 1}})})}});
    // signed with somebody else's key
    r.g.putRaw("news.json", remote::signPayload(kOtherSeed, payload).dump());
    r.c->pollNow();
    CHECK_EQ(r.st()["news"]["count"].asInt(), 0);
    CHECK_EQ(r.st()["news"]["unread"].asInt(), 0);
}

// Bans
TEST(ctl_machine_ban_blocks_and_lifts) {
    Rig r;
    r.writeOwnerFile();
    r.boot();
    r.connect();
    CHECK_EQ(r.st()["banned"].asStr(), "");
    // the owner (using a separate kit, since banning your own machine locks you out too) bans this computer
    owner::Kit kit(&r.g, orig::cfgFor(r.g));
    kit.publicKeyHex = kPub;
    kit.ban("vm-aaaaaaaaaaaa", -1, "Resold keys");
    r.c->pollNow();
    CHECK_EQ(r.st()["banned"].asStr(), "Resold keys");
    CHECK(r.logHas("revoked"));
    for (const char* n : {"app.connect", "app.copyChannels", "app.pullMembers", "app.setCfg",
                          "app.startVerify", "owner.keys", "status", "start", "guilds"})
        CHECK_EQ(errOf(r, n, jobj({{"key", "ui.theme"}, {"value", "x"}})), "Resold keys");
    CHECK(r.call("app.state")["banned"].asStr() == "Resold keys");
    // the few things a banned person may still do
    r.call("app.license");
    r.call("app.news");
    r.call("app.deactivate");
    CHECK(fileExists(pathJoin(r.home(), "ban_state.json")));
    // it stays after a restart, even with no internet (so unplugging the cable doesn't help)
    r.g.offline = true;
    r.boot();
    CHECK_EQ(r.st()["banned"].asStr(), "Resold keys");
    r.c->pollNow();
    CHECK_EQ(r.st()["banned"].asStr(), "Resold keys");
    // someone else's ban list that isn't signed by the owner does nothing, and neither does another machine's
    // ban
    r.g.offline = false;
    kit.unban("VM-AAAAAAAAAAAA", -1);
    kit.ban("VM-DDDDDDDDDDDD", -1, "other pc");
    r.c->pollNow();
    CHECK_EQ(r.st()["banned"].asStr(), "");
    CHECK(!fileExists(pathJoin(r.home(), "ban_state.json")));
    CHECK(r.logHas("restored"));
    r.call("app.connect");
    r.c->settle();
    CHECK(r.st()["connected"].asBool());
    Json bl = jobj({{"machines", jarr({"VM-AAAAAAAAAAAA"})}, {"keys", Json::array()}, {"message", "forged"}});
    r.g.putRaw("banlist.json", remote::signPayload(kOtherSeed, bl).dump());
    r.c->pollNow();
    CHECK_EQ(r.st()["banned"].asStr(), "");
    r.g.putRaw("banlist.json", "{broken");
    r.c->pollNow();
    CHECK_EQ(r.st()["banned"].asStr(), "");
}

TEST(ctl_ban_by_key_survives_removing_the_key) {
    Rig r(false);
    std::string key = license::makeKey(kSeed, 1, 0, 0, 77, 0);
    r.call("app.activate", jobj({{"key", key}}));
    owner::Kit kit(&r.g, orig::cfgFor(r.g));
    kit.publicKeyHex = kPub;
    kit.ban("", 77, "Chargeback");
    r.c->pollNow();
    CHECK_EQ(r.st()["banned"].asStr(), "Chargeback");
    // throwing the key away doesn't lift it
    r.call("app.deactivate");
    r.c->pollNow();
    CHECK_EQ(r.st()["banned"].asStr(), "Chargeback");
    r.boot();
    r.c->pollNow();
    CHECK_EQ(r.st()["banned"].asStr(), "Chargeback");
    kit.unban("", 77);
    r.c->pollNow();
    CHECK_EQ(r.st()["banned"].asStr(), "");
    // activating a key that is already banned is refused straight away
    kit.ban("", 77, "Chargeback again");
    r.call("app.activate", jobj({{"key", key}}));
    CHECK_EQ(r.st()["banned"].asStr(), "Chargeback again");
}

TEST(ctl_ban_stops_the_bot_and_the_verify_page) {
    Rig r;
    r.ready();
    r.call("app.setSecret", jobj({{"name", "client_secret"}, {"value", r.d.clientSecret}}));
    int port = crig::freePort();
    r.call("app.setCfg", jobj({{"key", "callback_port"}, {"value", port}}));
    r.call("app.setCfg", jobj({{"key", "redirect_uri"},
                               {"value", "http://localhost:" + std::to_string(port) + "/callback"}}));
    CHECK(r.call("app.startVerify")["running"].asBool());
    owner::Kit kit(&r.g, orig::cfgFor(r.g));
    kit.publicKeyHex = kPub;
    kit.ban("VM-AAAAAAAAAAAA", -1, "");
    r.c->pollNow();
    // the default wording when the owner wrote none
    CHECK_EQ(r.st()["banned"].asStr(), "Your access to Vanguard has been revoked.");
    CHECK(!r.st()["verify"]["running"].asBool());
    CHECK(crig::httpGet(port, "/") == "CONNECT FAILED");
}

// Updates
TEST(ctl_update_check_install_and_restart) {
    Rig r(false);
    Json u = r.call("app.updateCheck");
    CHECK(!u["available"].asBool());
    CHECK_EQ(u["current"].asStr(), VG_VERSION);
    CHECK(contains(errOf(r, "app.updateInstall"), "no update to install"));
    std::string oldExe;
    readFile(r.plat.exePath, oldExe);
    std::string exe = orig::fakeExe("12.3.0", 150000, 'k');
    r.g.addRelease("v12.3.0", exe, orig::signExe(exe), "New stuff");
    u = r.call("app.updateCheck");
    CHECK(u["available"].asBool());
    CHECK_EQ(u["version"].asStr(), "12.3.0");
    CHECK_EQ(u["notes"].asStr(), "New stuff");
    CHECK(r.st()["update"]["available"].asBool());
    // a tampered download is refused and nothing on disk changes
    std::string url = r.g.downloadUrl("v12.3.0", "Vanguard.exe");
    r.g.downloadOverride[url] = exe + "tampered";
    CHECK(errOf(r, "app.updateInstall") != "<no error>");
    CHECK(!r.st()["update"]["error"].asStr().empty());
    CHECK(!r.st()["update"]["installing"].asBool());
    std::string now;
    readFile(r.plat.exePath, now);
    CHECK(now == oldExe);
    CHECK(!fileExists(Updater::oldPath(r.plat.exePath)));
    r.g.downloadOverride.clear();
    Json done = r.call("app.updateInstall");
    CHECK_EQ(done["installed"].asStr(), "12.3.0");
    CHECK(done["error"].asStr().empty());
    readFile(r.plat.exePath, now);
    CHECK(now == exe);
    // the way back
    std::string old;
    readFile(Updater::oldPath(r.plat.exePath), old);
    CHECK(old == oldExe);
    CHECK(r.logHas("12.3.0 is installed"));
    CHECK(r.call("app.restart")["ok"].asBool());
    CHECK_EQ(r.restarts.size(), 1u);
    CHECK_EQ(r.restarts[0], r.plat.exePath);
    r.restartOk = false;
    CHECK(contains(errOf(r, "app.restart"), "Couldn't start Vanguard again"));
    // the next start tidies up
    r.boot();
    CHECK(!fileExists(Updater::oldPath(r.plat.exePath)));
}

TEST(ctl_update_problems_are_friendly) {
    Rig r(false);
    r.g.offline = true;
    std::string e = errOf(r, "app.updateCheck");
    CHECK(e != "<no error>");
    CHECK(!r.st()["update"]["error"].asStr().empty());
    CHECK(!r.st()["update"]["checking"].asBool());
    r.g.offline = false;
    // signed by somebody else
    std::string exe = orig::fakeExe("12.3.0", 150000, 'k');
    r.g.addRelease("v12.3.0", exe, orig::signExe(exe, kOtherSeed));
    r.call("app.updateCheck");
    CHECK(errOf(r, "app.updateInstall") != "<no error>");
    std::string now;
    readFile(r.plat.exePath, now);
    CHECK(now == orig::fakeExe("12.2.0"));
    r.plat.exePath = "";
    r.boot();
    r.call("app.updateCheck");
    CHECK(contains(errOf(r, "app.updateInstall"), "can't tell where Vanguard.exe is"));
    CHECK(contains(errOf(r, "app.restart"), "can't restart"));
}

TEST(ctl_background_update_check_is_polite) {
    Rig r(false);
    std::string exe = orig::fakeExe("12.3.0", 150000, 'k');
    r.g.addRelease("v12.3.0", exe, orig::signExe(exe));
    r.call("app.setCfg", jobj({{"key", "options.check_updates"}, {"value", false}}));
    // switched off: never looks
    r.c->pollNow(false);
    CHECK(!r.st()["update"]["available"].asBool());
    CHECK_EQ(r.g.count("GET /repos/"), 0);
    // the button still works
    r.c->pollNow(true);
    CHECK(r.st()["update"]["available"].asBool());
    r.call("app.setCfg", jobj({{"key", "options.check_updates"}, {"value", true}}));
    // checked a moment ago: not again for hours
    int before = r.g.count("GET /repos/");
    r.c->pollNow(false);
    CHECK_EQ(r.g.count("GET /repos/"), before);
}

// The owner panel
TEST(ctl_owner_setup_wizard) {
    Rig r(false);
    std::string fakeHome = r.td.file("home");
    EnvGuard e("USERPROFILE", fakeHome);
    makeDirs(fakeHome + "/Desktop/owner_tools");
    makeDirs(fakeHome + "/Downloads");
    std::string keyFile = fakeHome + "/Desktop/owner_tools/vanguard_private_key.txt";
    writeFile(keyFile, std::string(kSeed) + "\n");
    std::string zip = fakeHome + "/Downloads/owner_tools_2.zip";
    writeFile(zip, std::string("PK\x03\x04", 4) + std::string(100, 'z'));
    CHECK(!r.call("owner.state")["loaded"].asBool());
    Json f = r.call("owner.find");
    CHECK_EQ(f["keys"].size(), 1u);
    CHECK_EQ(slashes(f["keys"].at(0).asStr()), slashes(keyFile));
    CHECK_EQ(f["zips"].size(), 1u);
    CHECK_EQ(slashes(f["zips"].at(0).asStr()), slashes(zip));
    r.call("owner.openFolder", jobj({{"path", zip}}));
    CHECK_EQ(r.openedPaths.back(), fakeHome + "/Downloads");
    CHECK(contains(errOf(r, "owner.openFolder", jobj({{"path", fakeHome + "/nothing.zip"}})),
                   "can't find that file"));
    writeFile(fakeHome + "/Downloads/notes.txt", "x");
    CHECK(contains(errOf(r, "owner.openFolder", jobj({{"path", fakeHome + "/Downloads/notes.txt"}})),
                   "isn't one of the owner files"));
    // wrong things first, each with an answer a normal person can follow
    CHECK(contains(errOf(r, "owner.save", Json::object()), "Pick your vanguard_private_key.txt"));
    CHECK(contains(errOf(r, "owner.save", jobj({{"keyPath", fakeHome + "/nope.txt"}})),
                   "couldn't open that file"));
    CHECK(contains(errOf(r, "owner.save", jobj({{"keyPath", fakeHome + "/Downloads/notes.txt"}})),
                   "doesn't hold a Vanguard signing key"));
    CHECK(contains(errOf(r, "owner.save", jobj({{"key", "hello"}})), "isn't a Vanguard signing key"));
    // a real-looking key that isn't the owner's
    CHECK(contains(errOf(r, "owner.save", jobj({{"key", kOtherSeed}})), "doesn't belong to this copy"));
    CHECK(contains(errOf(r, "owner.save", jobj({{"keyPath", keyFile}, {"repo", "not a repo"}})),
                   "should look like"));
    CHECK(
        contains(errOf(r, "owner.save", jobj({{"keyPath", keyFile}, {"token", "ghp bad token"}})), "space"));
    // nothing half-saved
    CHECK(!fileExists(pathJoin(r.home(), "vanguard_owner.json")));
    Json s = r.call("owner.save", jobj({{"keyPath", keyFile}, {"token", r.g.token}, {"repo", r.g.repo}}));
    CHECK(s["loaded"].asBool());
    CHECK(s["key_ok"].asBool());
    CHECK_EQ(s["public_key"].asStr(), kPub);
    CHECK(s["has_github"].asBool());
    CHECK(s["visible"].asBool());
    CHECK_EQ(s["repo"].asStr(), r.g.repo);
    CHECK(fileExists(pathJoin(r.home(), "vanguard_owner.json")));
    // the private key and token never reach the screen
    CHECK(!contains(s.dump(), kSeed));
    CHECK(!contains(r.st().dump(), kSeed));
    CHECK(!contains(r.st().dump(), r.g.token));
    CHECK(!contains(r.c->logLines().back().text, kSeed));
    // found again at the next start
    r.boot();
    CHECK(r.st()["owner"]["loaded"].asBool());
    CHECK(r.st()["owner"]["key_ok"].asBool());
    // only the token changes; the key is kept
    s = r.call("owner.save", jobj({{"token", "ghp_WRONGTOKEN123"}}));
    CHECK(s["loaded"].asBool());
    CHECK(s["key_ok"].asBool());
    CHECK(contains(errOf(r, "owner.checkGithub"), "did not accept the token"));
    r.call("owner.save", jobj({{"token", r.g.token}}));
    CHECK(r.call("owner.checkGithub")["canPush"].asBool());
    s = r.call("owner.remove");
    CHECK(!s["loaded"].asBool());
    CHECK(!fileExists(pathJoin(r.home(), "vanguard_owner.json")));
    CHECK(contains(errOf(r, "owner.remove"), "aren't set up"));
    CHECK(contains(errOf(r, "owner.keys"), "aren't set up"));
}

TEST(ctl_owner_file_next_to_the_exe_is_updated_in_place) {
    Rig r(false);
    writeFile(pathJoin(r.plat.exeDir, "vanguard_owner.json"), "{broken");
    r.boot();
    Json o = r.st()["owner"];
    CHECK(!o["loaded"].asBool());
    CHECK(contains(o["problem"].asStr(), "damaged"));
    // overwrites the broken one instead of hiding behind it
    r.call("owner.save", jobj({{"key", kSeed}, {"token", r.g.token}}));
    CHECK(r.st()["owner"]["loaded"].asBool());
    CHECK(fileExists(pathJoin(r.plat.exeDir, "vanguard_owner.json")));
    CHECK_EQ(r.st()["owner"]["config_path"].asStr(), pathJoin(r.plat.exeDir, "vanguard_owner.json"));
    r.call("owner.remove");
    CHECK(!r.st()["owner"]["loaded"].asBool());
    CHECK(!fileExists(pathJoin(r.plat.exeDir, "vanguard_owner.json")));
}

TEST(ctl_owner_key_that_does_not_match_is_explained) {
    Rig r(false);
    r.writeOwnerFile(kOtherSeed);
    r.boot();
    Json o = r.st()["owner"];
    CHECK(o["loaded"].asBool());
    CHECK(!o["key_ok"].asBool());
    CHECK(contains(o["problem"].asStr(), "does not belong to this copy"));
    CHECK(contains(errOf(r, "owner.keys"), "does not match"));
    CHECK(contains(errOf(r, "owner.broadcast", jobj({{"title", "a"}, {"body", "b"}})), "does not match"));
    CHECK(contains(errOf(r, "owner.ban", jobj({{"machine", "VM-AAAAAAAAAAAA"}})), "does not match"));
    // nothing signed with the wrong key ever left
    CHECK_EQ(r.g.releases.size(), 0u);
    CHECK(!r.g.hasFile("banlist.json"));
    CHECK(!r.g.hasFile("news.json"));
}

TEST(ctl_owner_keys_broadcast_bans) {
    Rig r(false);
    r.writeOwnerFile();
    r.boot();
    Json o = r.st()["owner"];
    CHECK(o["loaded"].asBool());
    CHECK(o["key_ok"].asBool());
    CHECK(o["visible"].asBool());
    CHECK(o["has_github"].asBool());
    Json gh = r.call("owner.checkGithub");
    CHECK_EQ(gh["repo"].asStr(), r.g.repo);
    CHECK(gh["canPush"].asBool());
    CHECK(r.logHas("GitHub accepted") || r.st()["owner"]["log"].size() > 0);
    r.g.canPush = false;
    CHECK(contains(errOf(r, "owner.checkGithub"), "can read"));
    r.g.canPush = true;
    Json ks = r.call("owner.keys", jobj({{"role", 0}, {"days", 7}, {"count", 3}}));
    CHECK_EQ(ks["keys"].size(), 3u);
    for (const Json& k : ks["keys"].arr()) {
        license::KeyInfo i = license::peek(k.asStr(), kPub);
        CHECK_EQ(i.role, "member");
        CHECK_EQ(i.duration, 7 * 86400);
    }
    Json fk = r.call("owner.keys", jobj({{"role", 2}, {"days", 0}, {"count", 1}}));
    CHECK_EQ(license::peek(fk["keys"].at(0).asStr(), kPub).role, "founder");
    CHECK(contains(errOf(r, "owner.keys", jobj({{"count", 0}})), "between 1 and 100"));
    CHECK(contains(errOf(r, "owner.keys", jobj({{"role", 5}})), "member, co-founder or founder"));
    CHECK(contains(errOf(r, "owner.keys", jobj({{"days", 99999}})), "between 0"));
    CHECK_EQ(r.call("owner.issued")["lines"].size(), 4u);
    CHECK(contains(r.call("owner.issued", jobj({{"max", 1}}))["lines"].at(0).asStr(), "founder"));
    // the keys the owner just made work in the app
    CHECK(r.call("app.activate", jobj({{"key", ks["keys"].at(0).asStr()}}))["active"].asBool());
    // broadcasts
    CHECK(contains(errOf(r, "owner.broadcast", jobj({{"title", ""}, {"body", ""}})), "<no error>") == false);
    r.call("owner.broadcast", jobj({{"title", "Maintenance"}, {"body", "Back soon"}, {"kind", "warn"}}));
    CHECK(r.g.hasFile("news.json"));
    CHECK_EQ(r.call("app.news")["items"].at(0)["kind"].asStr(), "warn");
    // bans
    CHECK(contains(errOf(r, "owner.ban", Json::object()), "<no error>") == false);
    r.call("owner.ban", jobj({{"machine", "vm-bbbbbbbbbbbb"}, {"reason", "Resold keys"}}));
    r.call("owner.ban", jobj({{"key_id", 4242}}));
    Json bl = r.call("owner.banlist");
    CHECK_EQ(bl["machines"].size(), 1u);
    CHECK_EQ(bl["machines"].at(0).asStr(), "VM-BBBBBBBBBBBB");
    CHECK_EQ(bl["keys"].at(0).asInt(), 4242);
    CHECK_EQ(bl["message"].asStr(), "Resold keys");
    r.call("owner.unban", jobj({{"machine", "VM-BBBBBBBBBBBB"}}));
    r.call("owner.unban", jobj({{"key_id", 4242}}));
    bl = r.call("owner.banlist");
    CHECK_EQ(bl["machines"].size(), 0u);
    CHECK_EQ(bl["keys"].size(), 0u);
    CHECK(r.st()["owner"]["log"].size() >= 4u);
}

TEST(ctl_owner_publish_and_failures) {
    Rig r(false);
    r.writeOwnerFile();
    r.boot();
    std::string built = r.td.file("build/Vanguard.exe");
    makeDirs(r.td.file("build"));
    writeFile(built, orig::fakeExe("12.4.0", 150000, 'q'));
    // looks, never uploads
    Json dr = r.call("owner.dryRun", jobj({{"path", built}}));
    CHECK(dr["ok"].asBool());
    CHECK_EQ(dr["version"].asStr(), "12.4.0");
    CHECK_EQ(r.g.releases.size(), 0u);
    CHECK(contains(errOf(r, "owner.dryRun", jobj({{"path", r.td.file("missing.exe")}})), "Couldn't read"));
    writeFile(r.td.file("build/small.exe"), "MZ tiny");
    CHECK(errOf(r, "owner.dryRun", jobj({{"path", r.td.file("build/small.exe")}})) != "<no error>");
    // the upload breaks half-way: the half-made release is taken back, the panel is free again, and the log
    // says what happened
    r.g.failUploads.insert("Vanguard.exe.sig");
    CHECK(contains(errOf(r, "owner.publish", jobj({{"path", built}, {"notes", "n"}})), "Upload failed"));
    CHECK_EQ(r.g.releases.size(), 0u);
    CHECK(!r.st()["owner"]["busy"].asBool());
    CHECK(r.logHas("Publish failed"));
    r.g.failUploads.clear();
    // only one publish at a time
    r.im().ownerBusy = true;
    CHECK(contains(errOf(r, "owner.publish", jobj({{"path", built}})), "already being published"));
    r.im().ownerBusy = false;
    Json pub = r.call("owner.publish", jobj({{"path", built}, {"notes", "Fixes"}}));
    CHECK_EQ(pub["tag"].asStr(), "v12.4.0");
    CHECK_EQ(pub["version"].asStr(), "12.4.0");
    CHECK_EQ(r.g.releases.size(), 1u);
    CHECK_EQ(r.g.releases[0].assets.count("Vanguard.exe"), 1u);
    CHECK_EQ(r.g.releases[0].assets.count("Vanguard.exe.sig"), 1u);
    CHECK(r.logHas("Published v12.4.0"));
    // the same version twice is refused
    CHECK(contains(errOf(r, "owner.publish", jobj({{"path", built}})), "already"));
    CHECK_EQ(r.g.releases.size(), 1u);
    // no path given: the running Vanguard.exe itself (the default); here that is the 12.2.0 test exe, which
    // the app is already on
    CHECK(errOf(r, "owner.publish") != "<no error>");
    r.plat.exePath = "";
    r.boot();
    CHECK(contains(errOf(r, "owner.publish"), "Pick the Vanguard.exe"));
}

TEST(ctl_owner_to_customer_end_to_end) {
    // the owner's computer
    Rig r(false);
    r.writeOwnerFile();
    r.boot();
    // a customer's computer
    Customer cu(r, "cust", "VM-CCCCCCCCCCCC");
    // 1. nothing yet
    cu.c->pollNow(true);
    CHECK(!cu.st()["update"]["available"].asBool());
    CHECK_EQ(cu.st()["news"]["unread"].asInt(), 0);
    CHECK_EQ(cu.st()["banned"].asStr(), "");
    CHECK(!cu.st()["owner"]["visible"].asBool());
    CHECK(contains(errOf(*cu.c, "owner.keys"), "aren't set up"));
    CHECK(contains(errOf(*cu.c, "owner.publish", jobj({{"path", cu.exe}})), "aren't set up"));
    // 2. the owner publishes 12.5.0 from the build folder; the customer's app finds it, checks the signature,
    // installs it
    std::string built = r.td.file("Vanguard_build.exe");
    std::string bytes = orig::fakeExe("12.5.0", 160000, 'm');
    writeFile(built, bytes);
    r.call("owner.publish", jobj({{"path", built}, {"notes", "Everything works now"}}));
    cu.c->pollNow(true);
    Json u = cu.st()["update"];
    CHECK(u["available"].asBool());
    CHECK_EQ(u["version"].asStr(), "12.5.0");
    CHECK_EQ(u["notes"].asStr(), "Everything works now");
    cu.call("app.updateInstall");
    std::string now;
    readFile(cu.exe, now);
    CHECK(now == bytes);
    CHECK_EQ(cu.st()["update"]["installed"].asStr(), "12.5.0");
    cu.call("app.restart");
    CHECK_EQ(cu.restarts.size(), 1u);
    // 3. a broadcast reaches the customer's inbox
    r.call("owner.broadcast",
           jobj({{"title", "Welcome to 12.5.0"}, {"body", "Thanks for updating"}, {"kind", "update"}}));
    cu.c->pollNow();
    CHECK_EQ(cu.st()["news"]["unread"].asInt(), 1);
    CHECK_EQ(cu.call("app.news")["items"].at(0)["title"].asStr(), "Welcome to 12.5.0");
    // 4. a key the owner made unlocks the customer's app; banning that key locks it, un-banning frees it
    std::string key =
        r.call("owner.keys", jobj({{"role", 0}, {"days", 30}, {"count", 1}}))["keys"].at(0).asStr();
    long long id = (long long)license::peek(key, kPub).keyId;
    CHECK(cu.call("app.activate", jobj({{"key", key}}))["active"].asBool());
    r.call("owner.ban", jobj({{"key_id", id}, {"reason", "Chargeback"}}));
    cu.c->pollNow();
    CHECK_EQ(cu.st()["banned"].asStr(), "Chargeback");
    CHECK_EQ(errOf(*cu.c, "app.connect"), "Chargeback");
    r.call("owner.unban", jobj({{"key_id", id}}));
    cu.c->pollNow();
    CHECK_EQ(cu.st()["banned"].asStr(), "");
    CHECK(cu.st()["license"]["active"].asBool());
    // 5. banning the machine itself, then letting it back in
    r.call("owner.ban", jobj({{"machine", "VM-CCCCCCCCCCCC"}, {"reason", "Shared the app"}}));
    cu.c->pollNow();
    CHECK_EQ(cu.st()["banned"].asStr(), "Shared the app");
    // the owner's own computer is not on the list
    CHECK_EQ(r.st()["banned"].asStr(), "");
    r.call("owner.unban", jobj({{"machine", "VM-CCCCCCCCCCCC"}}));
    cu.c->pollNow();
    CHECK_EQ(cu.st()["banned"].asStr(), "");
    // 6. the customer can never become the owner by editing files: a copied owner file with the wrong key
    // does nothing
    writeFile(pathJoin(cu.home, "vanguard_owner.json"),
              jobj({{"private_key", kOtherSeed}, {"github_token", "ghp_x"}, {"repo", r.g.repo}}).dump());
    cu.c.reset(new Controller(&r.net, &cu.cfg, cu.home, cu.plat, cu.opt));
    CHECK(!cu.st()["owner"]["key_ok"].asBool());
    CHECK(contains(errOf(*cu.c, "owner.ban", jobj({{"machine", "VM-AAAAAAAAAAAA"}})), "does not match"));
}

// Background work
TEST(ctl_background_thread_connects_polls_and_shuts_down) {
    Rig r(true, false);
    {
        owner::Kit kit(&r.g, orig::cfgFor(r.g));
        kit.publicKeyHex = kPub;
        kit.postBroadcast("From the owner", "hello");
    }
    std::string exe = orig::fakeExe("12.3.0", 150000, 'k');
    r.g.addRelease("v12.3.0", exe, orig::signExe(exe));
    r.cfg.secretSet("bot_token", r.d.botToken);
    r.opt.threads = true;
    r.opt.pollSeconds = 0.2;
    r.opt.engine.threads = true;
    r.opt.engine.tickMs = 30;
    r.opt.engine.backoffMs = {10, 20};
    r.opt.engine.gatewayRecvMs = 10;
    r.boot();
    bool ok = false;
    for (int i = 0; i < 600 && !ok; i++) {
        sleepMs(10);
        r.c->pump();
        Json s = r.st();
        ok = s["connected"].asBool() && s["news"]["count"].asInt() == 1 && s["update"]["available"].asBool();
    }
    // connected by itself, found the news and the update
    CHECK(ok);
    CHECK(r.c->settle());
    // closing the app doesn't hang
    auto t0 = nowMs();
    r.c.reset();
    CHECK(nowMs() - t0 < 5000);
}
