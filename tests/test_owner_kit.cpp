#include <set>
#include "t.h"
#include "ownerrig.h"
#include "../src/core/machineid.h"
using namespace vg;
using namespace orig;

// License keys the owner makes
TEST(kit_makes_keys) {
    KitRig k;
    CHECK(k.kit.keyMatchesApp());
    CHECK_EQ(k.kit.publicKey(), kPub);
    owner::KeySpec sp;
    sp.role = 2;
    sp.days = 7;
    sp.count = 3;
    std::vector<std::string> keys = k.kit.makeKeys(sp);
    CHECK_EQ(keys.size(), 3u);
    std::set<uint32_t> ids;
    for (const std::string& key : keys) {
        license::KeyInfo i = license::verify(key, 1000, 1000, kPub);
        CHECK_EQ(i.role, "founder");
        CHECK_EQ(i.duration, 604800);
        CHECK_EQ(i.expires, 1000 + 604800);
        CHECK_EQ(i.tier, "Premium");
        ids.insert(i.keyId);
    }
    CHECK_EQ(ids.size(), 3u);
    owner::KeySpec life;
    life.role = 0;
    life.days = 0;
    license::KeyInfo li = license::verify(k.kit.makeKeys(life)[0], 5, -1, kPub);
    CHECK(li.lifetime);
    CHECK_EQ(li.role, "member");
    owner::KeySpec half;
    half.role = 1;
    half.days = 0.5;
    CHECK_EQ(license::peek(k.kit.makeKeys(half)[0], kPub).duration, 43200);
    CHECK_EQ(license::peek(k.kit.makeKeys(half)[0], kPub).role, "cofounder");
    std::vector<std::string> log = k.kit.issuedKeys();
    CHECK_EQ(log.size(), 6u);
    CHECK(contains(log[0], keys[0]));
    CHECK(contains(log[0], "founder"));
    CHECK(contains(log[0], "7 days after activation"));
    CHECK(contains(log[5], "cofounder"));
    CHECK(contains(log[3], "lifetime"));
    CHECK_EQ(k.kit.issuedKeys(2).size(), 2u);
    CHECK(contains(k.kit.issuedKeys(2)[1], "cofounder"));
    // no log wanted, none written
    KitRig fresh;
    fresh.kit.issuedLog = "";
    CHECK(fresh.kit.issuedKeys().empty());
    fresh.kit.makeKeys(sp);
    CHECK(!fileExists(fresh.td.file("issued_keys.txt")));
}

TEST(kit_key_refusals) {
    KitRig k;
    owner::KeySpec sp;
    sp.role = 3;
    CHECK(contains(errOf([&] { k.kit.makeKeys(sp); }), "member, co-founder or founder"));
    sp.role = -1;
    CHECK(contains(errOf([&] { k.kit.makeKeys(sp); }), "member, co-founder or founder"));
    sp.role = 0;
    sp.count = 0;
    CHECK(contains(errOf([&] { k.kit.makeKeys(sp); }), "between 1 and 100"));
    sp.count = 101;
    CHECK(contains(errOf([&] { k.kit.makeKeys(sp); }), "between 1 and 100"));
    sp.count = 1;
    sp.days = -1;
    CHECK(contains(errOf([&] { k.kit.makeKeys(sp); }), "Days"));
    sp.days = 4000;
    CHECK(contains(errOf([&] { k.kit.makeKeys(sp); }), "Days"));
    sp.days = 1;
    CHECK_EQ(k.kit.makeKeys(sp).size(), 1u);
    // the app trusts another key
    k.kit.publicKeyHex = license::publicKeyOf(kOtherSeed);
    CHECK(contains(errOf([&] { k.kit.makeKeys(sp); }), "does not match"));
    // nothing was logged for the refused try
    CHECK_EQ(k.kit.issuedKeys().size(), 1u);
    k.kit.publicKeyHex = kPub;
    k.kit.cfg.privateKey = "oops";
    CHECK(!k.kit.keyMatchesApp());
    CHECK(contains(errOf([&] { k.kit.makeKeys(sp); }), "does not match"));
}

// GitHub access
TEST(kit_checks_github_access) {
    KitRig k;
    Json ok = k.kit.checkGithub();
    CHECK_EQ(ok["repo"].asStr(), "bemwee/Vanguard");
    CHECK(ok["canPush"].asBool());
    CHECK_EQ(ok["branch"].asStr(), "main");
    CHECK(!ok["empty"].asBool());
    k.gh.isEmpty = true;
    CHECK(k.kit.checkGithub()["empty"].asBool());
    k.gh.isEmpty = false;
    k.gh.canPush = false;
    CHECK(contains(errOf([&] { k.kit.checkGithub(); }), "can read"));
    k.gh.canPush = true;
    k.kit.cfg.githubToken = "ghp_WRONG";
    CHECK(contains(errOf([&] { k.kit.checkGithub(); }), "did not accept the token"));
    k.kit.cfg.githubToken = k.gh.token;
    k.gh.exists = false;
    CHECK(contains(errOf([&] { k.kit.checkGithub(); }), "Can't see the repo bemwee/Vanguard"));
    k.gh.exists = true;
    k.gh.offline = true;
    CHECK(contains(errOf([&] { k.kit.checkGithub(); }), "Couldn't reach GitHub"));
    k.gh.offline = false;
    k.gh.rateLimited = true;
    CHECK(contains(errOf([&] { k.kit.checkGithub(); }), "limiting requests"));
    k.gh.rateLimited = false;
    k.gh.failAlways = "/commits";
    CHECK(contains(errOf([&] { k.kit.checkGithub(); }), "GitHub said 500"));
    k.gh.failAlways.clear();
    k.kit.cfg.githubToken = "";
    CHECK(contains(errOf([&] { k.kit.checkGithub(); }), "No GitHub token"));
    k.kit.cfg.githubToken = k.gh.token;
    CHECK(k.kit.checkGithub()["canPush"].asBool());
}

// Broadcasts
TEST(kit_posts_broadcasts) {
    KitRig k;
    Json m = k.kit.postBroadcast("  Hello \xC3\xA9 \xF0\x9F\x98\x80  ", " World body \n", "update");
    CHECK_EQ(m["title"].asStr(), "Hello \xC3\xA9 \xF0\x9F\x98\x80");
    CHECK_EQ(m["body"].asStr(), "World body");
    CHECK_EQ(m["kind"].asStr(), "update");
    CHECK(k.gh.hasFile("news.json"));
    Json file = k.gh.fileJson("news.json");
    Json p = remote::verifyDoc(file, kPub);
    CHECK(p.isObj());
    CHECK_EQ(p["messages"].size(), 1u);
    // the real app key would not accept the test pair
    CHECK(remote::verifyDoc(file, license::kPublicKeyHex).isNull());
    // the app reads it back like any user would
    remote::Remote r(&k.gh, k.gh.repo, kPub);
    std::vector<Json> n = r.news();
    CHECK_EQ(n.size(), 1u);
    CHECK_EQ(n[0]["title"].asStr(), "Hello \xC3\xA9 \xF0\x9F\x98\x80");
    CHECK_EQ(n[0]["kind"].asStr(), "update");
    // a second one: newest first, ids never repeat even in the same second
    Json m2 = k.kit.postBroadcast("Second", "Another one", "evil-kind");
    CHECK_EQ(m2["kind"].asStr(), "info");
    CHECK(m2["id"].asInt() > m["id"].asInt());
    n = r.news();
    CHECK_EQ(n.size(), 2u);
    CHECK_EQ(n[0]["title"].asStr(), "Second");
    CHECK_EQ(n[1]["title"].asStr(), "Hello \xC3\xA9 \xF0\x9F\x98\x80");
    CHECK(k.gh.saw("PUT /repos/bemwee/Vanguard/contents/news.json"));
    for (const char* kind : {"info", "update", "warn", "alert"}) {
        CHECK_EQ(k.kit.postBroadcast("t", "b", kind)["kind"].asStr(), kind);
    }
    // limits
    CHECK_EQ(k.kit.postBroadcast(std::string(300, 'x'), std::string(5000, 'y'))["title"].asStr().size(),
             120u);
    CHECK_EQ(r.news()[0]["body"].asStr().size(), 2000u);
}

TEST(kit_keeps_only_the_latest_40_broadcasts) {
    KitRig k;
    for (int i = 0; i < 43; i++) {
        k.kit.postBroadcast("msg " + std::to_string(i), "body");
    }
    remote::Remote r(&k.gh, k.gh.repo, kPub);
    std::vector<Json> n = r.news();
    CHECK_EQ(n.size(), 40u);
    CHECK_EQ(n[0]["title"].asStr(), "msg 42");
    CHECK_EQ(n[39]["title"].asStr(), "msg 3");
    std::set<long long> ids;
    for (const Json& j : n) {
        ids.insert(j["id"].asInt());
    }
    CHECK_EQ(ids.size(), 40u);
}

TEST(kit_broadcast_refusals_and_recovery) {
    KitRig k;
    CHECK(contains(errOf([&] { k.kit.postBroadcast("", "body"); }), "title"));
    CHECK(contains(errOf([&] { k.kit.postBroadcast("   ", "body"); }), "title"));
    CHECK(contains(errOf([&] { k.kit.postBroadcast("title", "  \n "); }), "Write the message"));
    CHECK(!k.gh.hasFile("news.json"));
    // somebody else saved news.json in between: look again once, then give up cleanly
    k.gh.conflictOnNextPut = 1;
    CHECK_EQ(k.kit.postBroadcast("a", "b")["title"].asStr(), "a");
    k.gh.conflictOnNextPut = 2;
    CHECK(contains(errOf([&] { k.kit.postBroadcast("c", "d"); }), "GitHub said 409"));
    k.gh.conflictOnNextPut = 0;
    // old content that is not the owner's is never carried over
    k.gh.putRaw(
        "news.json",
        remote::signPayload(kOtherSeed, jobj({{"messages", jarr({jobj({{"title", "FAKE"}, {"time", 1}})})}}))
            .dump());
    k.kit.postBroadcast("real", "x");
    remote::Remote r(&k.gh, k.gh.repo, kPub);
    CHECK_EQ(r.news().size(), 1u);
    CHECK_EQ(r.news()[0]["title"].asStr(), "real");
    k.gh.putRaw("news.json", "}{ broken");
    k.kit.postBroadcast("again", "x");
    CHECK_EQ(r.news().size(), 1u);
    // GitHub problems explain themselves
    k.gh.canPush = false;
    CHECK(contains(errOf([&] { k.kit.postBroadcast("a", "b"); }), "isn't allowed"));
    k.gh.canPush = true;
    k.gh.rateLimited = true;
    CHECK(contains(errOf([&] { k.kit.postBroadcast("a", "b"); }), "limiting requests"));
    k.gh.rateLimited = false;
    k.gh.offline = true;
    CHECK(contains(errOf([&] { k.kit.postBroadcast("a", "b"); }), "Couldn't reach GitHub"));
    k.gh.offline = false;
    k.gh.exists = false;
    CHECK(contains(errOf([&] { k.kit.postBroadcast("a", "b"); }), "Can't see the repo"));
    k.gh.exists = true;
    k.kit.cfg.githubToken = "bad";
    CHECK(contains(errOf([&] { k.kit.postBroadcast("a", "b"); }), "did not accept the token"));
    k.kit.cfg.githubToken = k.gh.token;
    k.kit.cfg.githubToken.clear();
    CHECK(contains(errOf([&] { k.kit.postBroadcast("a", "b"); }), "No GitHub token"));
    k.kit.cfg.githubToken = k.gh.token;
    k.kit.publicKeyHex = license::publicKeyOf(kOtherSeed);
    CHECK(contains(errOf([&] { k.kit.postBroadcast("a", "b"); }), "does not match"));
    k.kit.publicKeyHex = kPub;
    k.gh.failAlways = "contents/news.json";
    CHECK(contains(errOf([&] { k.kit.postBroadcast("a", "b"); }), "GitHub said 500"));
    k.gh.failAlways.clear();
    CHECK_EQ(k.kit.postBroadcast("fine", "now")["title"].asStr(), "fine");
}

// Bans
TEST(kit_bans_and_unbans) {
    KitRig k;
    remote::Remote r(&k.gh, k.gh.repo, kPub);
    Json empty = k.kit.banlist();
    CHECK_EQ(empty["machines"].size(), 0u);
    CHECK_EQ(empty["keys"].size(), 0u);
    CHECK_EQ(empty["message"].asStr(), "Your access to Vanguard has been revoked.");
    Json bl = k.kit.ban(" vm-0123456789ab ", -1, "");
    CHECK_EQ(bl["machines"].size(), 1u);
    CHECK_EQ(bl["machines"].at(0).asStr(), "VM-0123456789AB");
    CHECK_EQ(r.checkBanned("VM-0123456789AB"), "Your access to Vanguard has been revoked.");
    CHECK(r.banlist().isObj());
    // twice is still once
    k.kit.ban("VM-0123456789AB", -1, "");
    CHECK_EQ(k.kit.banlist()["machines"].size(), 1u);
    k.kit.ban("", 12345, "Chargeback - key shared online");
    CHECK_EQ(r.checkBanned("VM-FFFFFFFFFFFF", 12345), "Chargeback - key shared online");
    // the message belongs to the whole list
    CHECK_EQ(r.checkBanned("VM-0123456789AB"), "Chargeback - key shared online");
    k.kit.ban("VM-AAAAAAAAAAAA", 4294967295LL, "");
    Json cur = k.kit.banlist();
    CHECK_EQ(cur["machines"].size(), 2u);
    CHECK_EQ(cur["keys"].size(), 2u);
    // no duplicate keys either
    k.kit.ban("", 12345, "");
    CHECK_EQ(k.kit.banlist()["keys"].size(), 2u);
    // un-ban
    Json after = k.kit.unban("vm-0123456789ab", -1);
    CHECK_EQ(after["machines"].size(), 1u);
    CHECK_EQ(after["keys"].size(), 2u);
    CHECK_EQ(r.checkBanned("VM-0123456789AB"), "");
    CHECK_EQ(r.checkBanned("VM-AAAAAAAAAAAA"), "Chargeback - key shared online");
    k.kit.unban("", 12345);
    CHECK_EQ(r.checkBanned("VM-FFFFFFFFFFFF", 12345), "");
    k.kit.unban("VM-AAAAAAAAAAAA", 4294967295LL);
    Json none = k.kit.banlist();
    CHECK_EQ(none["machines"].size(), 0u);
    CHECK_EQ(none["keys"].size(), 0u);
    // not on the list: nothing happens, no error
    k.kit.unban("VM-0000000000AA", -1);
    // a forged list on GitHub is not trusted and not extended
    k.gh.putRaw("banlist.json",
                remote::signPayload(kOtherSeed, jobj({{"machines", jarr({"VM-DEADDEADDEAD"})}})).dump());
    Json fresh = k.kit.ban("VM-BBBBBBBBBBBB", -1, "");
    CHECK_EQ(fresh["machines"].size(), 1u);
    CHECK_EQ(fresh["machines"].at(0).asStr(), "VM-BBBBBBBBBBBB");
}

TEST(kit_ban_refusals) {
    KitRig k;
    CHECK(contains(errOf([&] { k.kit.ban("VM-123", -1, ""); }), "VM-3F9A2C71B0D4"));
    CHECK(contains(errOf([&] { k.kit.ban("VM-0123456789AG", -1, ""); }), "VM-3F9A2C71B0D4"));
    CHECK(contains(errOf([&] { k.kit.ban("", -1, ""); }), "machine ID"));
    CHECK(contains(errOf([&] { k.kit.ban("", 4294967296LL, ""); }), "below 4294967296"));
    CHECK(contains(errOf([&] { k.kit.unban("", -1); }), "machine ID"));
    CHECK(contains(errOf([&] { k.kit.unban("nonsense", -1); }), "VM-3F9A2C71B0D4"));
    CHECK(!k.gh.hasFile("banlist.json"));
    // key number 0 is a valid number
    k.kit.ban("", 0, "");
    CHECK_EQ(k.kit.banlist()["keys"].size(), 1u);
    k.kit.publicKeyHex = license::publicKeyOf(kOtherSeed);
    CHECK(contains(errOf([&] { k.kit.ban("VM-0123456789AB", -1, ""); }), "does not match"));
    CHECK(contains(errOf([&] { k.kit.unban("VM-0123456789AB", -1); }), "does not match"));
    k.kit.publicKeyHex = kPub;
    k.gh.rateLimited = true;
    CHECK(contains(errOf([&] { k.kit.ban("VM-0123456789AB", -1, ""); }), "limiting"));
    CHECK(contains(errOf([&] { k.kit.banlist(); }), "limiting"));
    k.gh.rateLimited = false;
    k.gh.canPush = false;
    CHECK(contains(errOf([&] { k.kit.ban("VM-0123456789AB", -1, ""); }), "isn't allowed"));
    k.gh.canPush = true;
    // a clash is retried once
    k.gh.conflictOnNextPut = 1;
    CHECK_EQ(k.kit.ban("VM-0123456789AB", -1, "")["machines"].size(), 1u);
}

// Publishing
TEST(kit_publishes_a_release) {
    KitRig k;
    std::string exe = fakeExe("12.0.1");
    std::string path = k.writeExe(exe);
    std::vector<std::string> said;
    k.kit.progress = [&](const std::string& s) {
        said.push_back(s);
    };
    Json dry = k.kit.dryRun(path);
    CHECK(dry["ok"].asBool());
    CHECK_EQ(dry["version"].asStr(), "12.0.1");
    CHECK_EQ(dry["tag"].asStr(), "v12.0.1");
    CHECK_EQ(dry["size"].asInt(), (long long)exe.size());
    // a dry run changes nothing
    CHECK(k.gh.releases.empty());
    owner::Published p = k.kit.publish(path, "Fixes things");
    CHECK_EQ(p.tag, "v12.0.1");
    CHECK_EQ(p.version, "12.0.1");
    CHECK_EQ(p.size, (long long)exe.size());
    CHECK(endsWith(p.url, "/releases/tag/v12.0.1"));
    CHECK_EQ(k.gh.releases.size(), 1u);
    const fake::GitHub::Release& r = k.gh.releases[0];
    CHECK_EQ(r.tag, "v12.0.1");
    CHECK_EQ(r.name, "Vanguard 12.0.1");
    CHECK_EQ(r.body, "Fixes things");
    CHECK(!r.draft);
    CHECK_EQ(r.assets.size(), 2u);
    CHECK(r.assets.at("Vanguard.exe") == exe);
    CHECK(license::verifyFile(exe, r.assets.at("Vanguard.exe.sig"), kPub));
    CHECK_EQ(r.assets.at("Vanguard.exe.sig").size(), 64u);
    CHECK(!said.empty());
    bool uploading = false;
    for (const auto& s : said) {
        if (contains(s, "Uploading the program"))
            uploading = true;
    }
    CHECK(uploading);
    // empty notes get a plain default
    std::string path2 = k.writeExe(fakeExe("12.0.2"), "v2.exe");
    k.kit.publish(path2, "");
    CHECK_EQ(k.gh.releases[1].body, "Vanguard 12.0.2");
    // a brand-new empty repo gets a first file so releases can be made
    KitRig e;
    e.gh.isEmpty = true;
    e.kit.publish(e.writeExe(fakeExe("12.0.1")), "x");
    CHECK(e.gh.hasFile("README.md"));
    CHECK_EQ(e.gh.releases.size(), 1u);
}

TEST(kit_publish_refuses_wrong_versions) {
    KitRig k;
    std::string p1 = k.writeExe(fakeExe("12.0.5"), "a.exe");
    k.kit.publish(p1, "");
    // same tag
    CHECK(contains(errOf([&] { k.kit.publish(p1, ""); }), "already exists"));
    CHECK(contains(errOf([&] { k.kit.publish(p1, ""); }), "higher version number"));
    std::string lower = k.writeExe(fakeExe("12.0.4"), "b.exe");
    // older than the newest release
    CHECK(contains(errOf([&] { k.kit.publish(lower, ""); }), "already v12.0.5"));
    std::string higher = k.writeExe(fakeExe("12.1.0"), "c.exe");
    CHECK_EQ(k.kit.publish(higher, "").tag, "v12.1.0");
    // the refused ones left nothing behind
    CHECK_EQ(k.gh.releases.size(), 2u);
    std::string ten = k.writeExe(fakeExe("12.1.10"), "d.exe");
    k.kit.publish(ten, "");
    std::string nine = k.writeExe(fakeExe("12.1.9"), "e.exe");
    // 9 is lower than 10, as numbers
    CHECK(contains(errOf([&] { k.kit.publish(nine, ""); }), "already v12.1.10"));
}

TEST(kit_publish_refuses_bad_files) {
    KitRig k;
    CHECK(contains(errOf([&] { k.kit.publish(k.td.file("missing.exe"), ""); }), "Couldn't read"));
    CHECK(contains(errOf([&] { k.kit.dryRun(k.td.file("missing.exe")); }), "Couldn't read"));
    CHECK(contains(errOf([&] { k.kit.publish(k.writeExe("MZ" + mark("12.0.1")), ""); }), "far too small"));
    CHECK(contains(errOf([&] { k.kit.publish(k.writeExe(""), ""); }), "far too small"));
    std::string notExe = fakeExe("12.0.1");
    notExe[0] = 'X';
    CHECK(contains(errOf([&] { k.kit.publish(k.writeExe(notExe), ""); }), "isn't a Windows program"));
    std::string noMark = "MZ" + std::string(130000, 'q');
    CHECK(contains(errOf([&] { k.kit.publish(k.writeExe(noMark), ""); }), "version number"));
    std::string two = fakeExe("12.0.1") + mark("12.0.2");
    CHECK(contains(errOf([&] { k.kit.publish(k.writeExe(two), ""); }), "version number"));
    std::string leaky = fakeExe("12.0.1") + "key=" + kSeed;
    CHECK(contains(errOf([&] { k.kit.publish(k.writeExe(leaky), ""); }), "private signing key"));
    std::string leakyUpper = fakeExe("12.0.1") + upper(kSeed);
    CHECK(contains(errOf([&] { k.kit.publish(k.writeExe(leakyUpper), ""); }), "private signing key"));
    k.kit.maxExeBytes = 1000;
    CHECK(contains(errOf([&] { k.kit.publish(k.writeExe(fakeExe("12.0.1")), ""); }), "bigger than"));
    k.kit.maxExeBytes = 90LL * 1024 * 1024;
    // nothing was sent to GitHub for any of those
    CHECK(k.gh.releases.empty());
    CHECK(k.gh.log.empty());
    // allowed when the owner turns the Windows check off (a Linux build)
    std::string elf = fakeExe("12.0.1");
    elf[0] = 'E';
    elf[1] = 'L';
    k.kit.requireMz = false;
    CHECK_EQ(k.kit.publish(k.writeExe(elf), "").tag, "v12.0.1");
    owner::ExeInfo ei = k.kit.inspectExe(fakeExe("12.3.4") + mark("12.3.4"));
    CHECK_EQ(ei.version, "12.3.4");
    CHECK_EQ(ei.tag, "v12.3.4");
}

TEST(kit_publish_refuses_wrong_key_and_github_problems) {
    KitRig k;
    std::string path = k.writeExe(fakeExe("12.0.1"));
    k.kit.publicKeyHex = license::publicKeyOf(kOtherSeed);
    CHECK(contains(errOf([&] { k.kit.publish(path, ""); }), "nobody could install"));
    CHECK(contains(errOf([&] { k.kit.dryRun(path); }), "nobody could install"));
    k.kit.publicKeyHex = kPub;
    k.gh.canPush = false;
    CHECK(contains(errOf([&] { k.kit.publish(path, ""); }), "can read"));
    k.gh.canPush = true;
    k.gh.rateLimited = true;
    CHECK(contains(errOf([&] { k.kit.publish(path, ""); }), "limiting"));
    k.gh.rateLimited = false;
    k.gh.offline = true;
    CHECK(contains(errOf([&] { k.kit.publish(path, ""); }), "Couldn't reach GitHub"));
    k.gh.offline = false;
    k.kit.cfg.githubToken = "wrong";
    CHECK(contains(errOf([&] { k.kit.publish(path, ""); }), "did not accept the token"));
    k.kit.cfg.githubToken = k.gh.token;
    k.kit.cfg.githubToken.clear();
    CHECK(contains(errOf([&] { k.kit.publish(path, ""); }), "No GitHub token"));
    k.kit.cfg.githubToken = k.gh.token;
    k.gh.exists = false;
    CHECK(contains(errOf([&] { k.kit.publish(path, ""); }), "Can't see the repo"));
    k.gh.exists = true;
    CHECK(k.gh.releases.empty());
    // GitHub failing to make the release
    k.gh.failAlways = "POST /repos/bemwee/Vanguard/releases";
    CHECK(contains(errOf([&] { k.kit.publish(path, ""); }), "GitHub said 500"));
    k.gh.failAlways.clear();
    CHECK(k.gh.releases.empty());
    CHECK_EQ(k.kit.publish(path, "").tag, "v12.0.1");
}

TEST(kit_publish_cleans_up_a_failed_upload) {
    KitRig k;
    std::string path = k.writeExe(fakeExe("12.0.1"));
    k.gh.failUploads.insert("Vanguard.exe.sig");
    std::string e1 = errOf([&] { k.kit.publish(path, ""); });
    CHECK(contains(e1, "removed the half-made release"));
    CHECK(contains(e1, "GitHub said 500"));
    // the release is gone again ...
    CHECK(k.gh.releases.empty());
    // ... and so is its tag
    CHECK(k.gh.saw("DELETE /repos/bemwee/Vanguard/git/refs/tags/v12.0.1"));
    k.gh.failUploads.clear();
    k.gh.failUploads.insert("Vanguard.exe");
    CHECK(contains(errOf([&] { k.kit.publish(path, ""); }), "removed the half-made release"));
    CHECK(k.gh.releases.empty());
    k.gh.failUploads.clear();
    // the same version can be tried again
    CHECK_EQ(k.kit.publish(path, "").tag, "v12.0.1");
    CHECK_EQ(k.gh.releases.size(), 1u);
    CHECK_EQ(k.gh.releases[0].assets.size(), 2u);
    // an untrusted upload address is refused and cleaned up too
    KitRig u;
    u.kit.uploadsPrefix = "https://evil.example/";
    CHECK(
        contains(errOf([&] { u.kit.publish(u.writeExe(fakeExe("12.0.1")), ""); }), "trusted upload address"));
    CHECK(u.gh.releases.empty());
    // the connection dies halfway
    KitRig d;
    d.gh.failOnce = "[uploads.github.com]";
    d.gh.failOnceStatus = 502;
    CHECK(contains(errOf([&] { d.kit.publish(d.writeExe(fakeExe("12.0.1")), ""); }),
                   "removed the half-made release"));
    CHECK(d.gh.releases.empty());
}

// The app updating itself
struct UpRig {
    fake::GitHub gh;
    Updater up;
    TempDir td;

    UpRig() : up(&gh, "12.0.0", gh.repo) { up.publicKeyHex = kPub; }

    std::string release(const std::string& tag, const std::string& exeVersion,
                        const std::string& seed = kSeed) {
        std::string exe = fakeExe(exeVersion);
        gh.addRelease(tag, exe, signExe(exe, seed), "What's new");
        return exe;
    }
};

TEST(updater_finds_new_versions) {
    UpRig u;
    UpdateInfo none = u.up.check();
    CHECK(!none.available);
    CHECK(contains(none.reason, "No release"));
    CHECK_EQ(none.current, "12.0.0");
    u.release("v12.0.0", "12.0.0");
    UpdateInfo same = u.up.check();
    CHECK(!same.available);
    CHECK_EQ(same.version, "12.0.0");
    // older releases never matter
    u.release("v10.9.9", "10.9.9");
    CHECK(!u.up.check().available);
    std::string exe = u.release("v12.0.1", "12.0.1");
    UpdateInfo info = u.up.check();
    CHECK(info.available);
    CHECK_EQ(info.version, "12.0.1");
    CHECK_EQ(info.tag, "v12.0.1");
    CHECK_EQ(info.notes, "What's new");
    CHECK_EQ(info.size, (long long)exe.size());
    CHECK_EQ(info.exeUrl, u.gh.downloadUrl("v12.0.1", "Vanguard.exe"));
    CHECK_EQ(info.sigUrl, u.gh.downloadUrl("v12.0.1", "Vanguard.exe.sig"));
    CHECK(endsWith(info.url, "/releases/tag/v12.0.1"));
    CHECK(info.reason.empty());
    u.up.version = "12.0.1";
    CHECK(!u.up.check().available);
    // an unreadable own version never "updates"
    u.up.version = "garbage";
    CHECK(!u.up.check().available);
}

TEST(updater_odd_releases) {
    UpRig u;
    u.release("nightly", "12.0.1");
    UpdateInfo odd = u.up.check();
    CHECK(!odd.available);
    CHECK(contains(odd.reason, "odd version name"));
    // no signature file yet
    UpRig v;
    std::string exe = fakeExe("12.0.1");
    v.gh.addRelease("v12.0.1", exe, "");
    UpdateInfo nosig = v.up.check();
    CHECK(!nosig.available);
    CHECK(contains(nosig.reason, "not attached"));
    CHECK_EQ(nosig.version, "12.0.1");
    UpRig w;
    w.gh.addRelease("v12.0.1", "", signExe(exe));
    CHECK(contains(w.up.check().reason, "not attached"));
    // assets that live somewhere else
    UpRig x;
    x.release("v12.0.1", "12.0.1");
    x.gh.downloadBase = "https://evil.example/files";
    CHECK(contains(errOf([&] { x.up.check(); }), "does not trust"));
    UpRig y;
    y.release("v12.0.1", "12.0.1");
    y.gh.releases[0].draft = true;
    // drafts are invisible
    CHECK(contains(y.up.check().reason, "No release"));
}

TEST(updater_check_problems) {
    UpRig u;
    u.release("v12.0.1", "12.0.1");
    u.gh.offline = true;
    CHECK(contains(errOf([&] { u.up.check(); }), "Couldn't reach GitHub"));
    u.gh.offline = false;
    u.gh.rateLimited = true;
    CHECK(contains(errOf([&] { u.up.check(); }), "limiting"));
    u.gh.rateLimited = false;
    u.gh.failAlways = "releases/latest";
    u.gh.failAlwaysStatus = 500;
    CHECK(contains(errOf([&] { u.up.check(); }), "error (500)"));
    u.gh.failAlways.clear();
    CHECK(u.up.check().available);
    Updater other(&u.gh, "12.0.0", "someone/else");
    other.publicKeyHex = kPub;
    CHECK(!other.check().available);
    CHECK_EQ(u.up.releasePage(), "https://github.com/bemwee/Vanguard/releases");
}

TEST(updater_downloads_and_verifies) {
    UpRig u;
    std::string exe = u.release("v12.0.1", "12.0.1");
    UpdateInfo info = u.up.check();
    std::vector<std::string> said;
    std::string got = u.up.download(info, [&](const std::string& s) { said.push_back(s); });
    CHECK(got == exe);
    CHECK(said.size() >= 2);
    // nothing to download
    CHECK(contains(errOf([&] { u.up.download(UpdateInfo()); }), "no update to download"));
    UpdateInfo manual = info;
    manual.exeUrl = "https://evil.example/Vanguard.exe";
    CHECK(contains(errOf([&] { u.up.download(manual); }), "does not trust"));
    UpdateInfo tricky = info;
    tricky.sigUrl = "https://github.com/bemwee/Vanguard-evil/releases/download/x/y";
    CHECK(contains(errOf([&] { u.up.download(tricky); }), "does not trust"));
    UpdateInfo tricky2 = info;
    tricky2.exeUrl = "https://github.com.evil.example/bemwee/Vanguard/x";
    CHECK(contains(errOf([&] { u.up.download(tricky2); }), "does not trust"));
    // a damaged or swapped download
    std::string bad = exe;
    bad[5000] = (char)(bad[5000] ^ 1);
    u.gh.downloadOverride[info.exeUrl] = bad;
    CHECK(contains(errOf([&] { u.up.download(info); }), "signature is wrong"));
    u.gh.downloadOverride.clear();
    u.gh.downloadOverride[info.sigUrl] = std::string(64, 'x');
    CHECK(contains(errOf([&] { u.up.download(info); }), "signature is wrong"));
    u.gh.downloadOverride.clear();
    u.gh.downloadOverride[info.sigUrl] = "short";
    CHECK(contains(errOf([&] { u.up.download(info); }), "signature is wrong"));
    u.gh.downloadOverride.clear();
    u.gh.downloadOverride[info.sigUrl] = std::string(1000, 'x');
    CHECK(contains(errOf([&] { u.up.download(info); }), "far bigger"));
    u.gh.downloadOverride.clear();
    u.gh.downloadFail.insert(info.exeUrl);
    CHECK(contains(errOf([&] { u.up.download(info); }), "(404)"));
    u.gh.downloadFail.clear();
    u.gh.downloadFail.insert(info.sigUrl);
    CHECK(contains(errOf([&] { u.up.download(info); }), "(404)"));
    u.gh.downloadFail.clear();
    u.gh.offline = true;
    CHECK(contains(errOf([&] { u.up.download(info); }), "stopped"));
    u.gh.offline = false;
    u.up.maxBytes = 1000;
    CHECK(contains(errOf([&] { u.up.download(info); }), "far bigger"));
    u.up.maxBytes = 90LL * 1024 * 1024;
    CHECK(u.up.download(info) == exe);
}

TEST(updater_refuses_strangers_and_mismatches) {
    // uploaded by somebody without the owner's key
    UpRig a;
    a.release("v12.0.1", "12.0.1", kOtherSeed);
    CHECK(contains(errOf([&] { a.up.download(a.up.check()); }), "signature is wrong"));
    // signed, but not the version it announces
    UpRig b;
    b.release("v12.0.1", "12.0.2");
    CHECK(contains(errOf([&] { b.up.download(b.up.check()); }), "does not match"));
    UpRig c;
    std::string noMark = "MZ" + std::string(5000, 'z');
    c.gh.addRelease("v12.0.1", noMark, signExe(noMark));
    CHECK(contains(errOf([&] { c.up.download(c.up.check()); }), "does not match"));
    UpRig d;
    std::string two = fakeExe("12.0.1") + mark("12.0.3");
    d.gh.addRelease("v12.0.1", two, signExe(two));
    CHECK(contains(errOf([&] { d.up.download(d.up.check()); }), "does not match"));
    UpRig e;
    e.release("v12.0.1", "12.0.1");
    UpdateInfo info = e.up.check();
    // the app got updated meanwhile
    e.up.version = "12.0.1";
    CHECK(contains(errOf([&] { e.up.download(info); }), "not newer"));
    // the real key built into the app never trusts the test pair
    UpRig f;
    f.release("v12.0.1", "12.0.1");
    f.up.publicKeyHex = license::kPublicKeyHex;
    CHECK(contains(errOf([&] { f.up.download(f.up.check()); }), "signature is wrong"));
}

TEST(updater_installs_with_a_way_back) {
    UpRig u;
    std::string exePath = u.td.file("Vanguard.exe"), oldExe = fakeExe("12.0.0"),
                newExe = fakeExe("12.0.1", 140000, 'k');
    writeFile(exePath, oldExe);
    u.up.install(newExe, exePath, "12.0.1");
    std::string now, old;
    readFile(exePath, now);
    readFile(Updater::oldPath(exePath), old);
    // the old program is kept as Vanguard.old.exe
    CHECK(now == newExe);
    CHECK(old == oldExe);
    CHECK(!fileExists(Updater::newPath(exePath)));
    // a second update replaces the old backup
    u.up.version = "12.0.1";
    std::string third = fakeExe("12.0.2", 150000, 'm');
    // no expected version: the one inside counts
    u.up.install(third, exePath, "");
    readFile(exePath, now);
    readFile(Updater::oldPath(exePath), old);
    CHECK(now == third);
    CHECK(old == newExe);
    // start-up tidy-up
    writeFile(Updater::newPath(exePath), "half");
    Updater::cleanup(exePath);
    CHECK(!fileExists(Updater::newPath(exePath)));
    CHECK(!fileExists(Updater::oldPath(exePath)));
    CHECK(fileExists(exePath));
    // nothing to tidy: nothing happens
    Updater::cleanup("");
    Updater::cleanup(u.td.file("not-there.exe"));
    CHECK_EQ(Updater::oldPath("C:\\x\\Vanguard.exe"), "C:\\x\\Vanguard.old.exe");
    CHECK_EQ(Updater::newPath("C:\\x\\Vanguard.exe"), "C:\\x\\Vanguard.new.exe");
    CHECK_EQ(Updater::oldPath("/tmp/app"), "/tmp/app.old");
    CHECK_EQ(Updater::oldPath("X.EXE"), "X.old.exe");
}

TEST(updater_install_undoes_itself_when_something_fails) {
    UpRig u;
    std::string exePath = u.td.file("Vanguard.exe"), oldExe = fakeExe("12.0.0"),
                newExe = fakeExe("12.0.1", 140000, 'k');
    writeFile(exePath, oldExe);
    std::string now;
    int calls = 0;
    // Windows refuses to move the running program
    u.up.renamer = [&](const std::string&, const std::string&) {
        calls++;
        return false;
    };
    CHECK(contains(errOf([&] { u.up.install(newExe, exePath, "12.0.1"); }),
                   "won't let Vanguard replace itself"));
    readFile(exePath, now);
    CHECK(now == oldExe);
    CHECK(!fileExists(Updater::newPath(exePath)));
    CHECK(!fileExists(Updater::oldPath(exePath)));
    CHECK_EQ(calls, 1);
    calls = 0;
    // the second step fails
    u.up.renamer = [&](const std::string& a, const std::string& b) {
        calls++;
        if (calls == 2) {
            return false;
        }
        return renameFile(a, b);
    };
    CHECK(contains(errOf([&] { u.up.install(newExe, exePath, "12.0.1"); }), "undone"));
    // the old program is back in its place
    readFile(exePath, now);
    CHECK(now == oldExe);
    CHECK(!fileExists(Updater::newPath(exePath)));
    CHECK(!fileExists(Updater::oldPath(exePath)));
    u.up.renamer = nullptr;
    CHECK(contains(errOf([&] { u.up.install(newExe, exePath, "12.0.9"); }), "does not match"));
    CHECK(contains(errOf([&] { u.up.install("MZ no marker", exePath, ""); }), "does not match"));
    CHECK(contains(errOf([&] { u.up.install(fakeExe("12.0.0"), exePath, ""); }), "not newer"));
    CHECK(contains(errOf([&] { u.up.install(fakeExe("10.0.0"), exePath, ""); }), "not newer"));
    CHECK(contains(errOf([&] { u.up.install(newExe, u.td.file("missing.exe"), ""); }),
                   "can't find its own program"));
    CHECK(contains(errOf([&] { u.up.install(newExe, "", ""); }), "can't find its own program"));
    readFile(exePath, now);
    CHECK(now == oldExe);
    // the backup of an earlier update is still locked: stop before touching anything
    makeDirs(Updater::oldPath(exePath) + "/stuck");
    writeFile(Updater::oldPath(exePath) + "/stuck/f", "x");
    CHECK(contains(errOf([&] { u.up.install(newExe, exePath, ""); }), "still in use"));
    readFile(exePath, now);
    CHECK(now == oldExe);
    CHECK(!fileExists(Updater::newPath(exePath)));
}

// The licence on this computer
TEST(licensestate_activates_and_remembers) {
    LicRig l;
    const double now = 1800000000;
    Json free = l.st.status(now);
    CHECK(!free["active"].asBool());
    CHECK_EQ(free["badge"].asStr(), "FREE");
    CHECK_EQ(free["tier"].asStr(), "Free");
    CHECK_EQ(free["machine_id"].asStr(), "VM-AAAAAAAAAAAA");
    CHECK(!l.st.premium(now));
    std::string key = license::makeKey(kSeed, 1, 0, (long long)now + 5000, 77);
    Json st = l.st.activate("  " + key + " \n", now);
    CHECK(st["active"].asBool());
    CHECK_EQ(st["badge"].asStr(), "PREMIUM");
    CHECK_EQ(st["tier"].asStr(), "Premium");
    CHECK_EQ(st["key_id"].asInt(), 77);
    CHECK(!st["owner_role"].asBool());
    CHECK_EQ(st["left"].asStr(), "01h 23m 20s");
    CHECK(!st["lifetime"].asBool());
    CHECK_EQ(l.cfg.secretGet("license_key"), key);
    CHECK(l.st.premium(now));
    CHECK(!l.st.ownerRole(now));
    // a new start of the app: another Config / LicenseState on the same files
    Config cfg2(l.td.file("config.json"));
    LicenseState st2(&cfg2, l.td.file("data"), "VM-AAAAAAAAAAAA", l.td.file("legacy/activations.json"));
    st2.publicKeyHex = kPub;
    CHECK(st2.status(now + 10)["active"].asBool());
    // later the key runs out
    Json late = l.st.status(now + 5001);
    CHECK(!late["active"].asBool());
    CHECK(contains(late["error"].asStr(), "expired"));
    CHECK_EQ(late["badge"].asStr(), "FREE");
    CHECK(contains(l.st.lastNote, "expired"));
    l.st.deactivate();
    Json gone = l.st.status(now);
    CHECK(!gone["active"].asBool());
    CHECK_EQ(gone["error"].asStr(), "");
    CHECK_EQ(l.cfg.secretGet("license_key"), "");
    l.st.activate(license::makeKey(kSeed, 1, 0, 0, 78), now);
    CHECK(l.st.status(now)["lifetime"].asBool());
    CHECK_EQ(l.st.status(now)["left"].asStr(), "Lifetime");
}

TEST(licensestate_refuses_bad_keys) {
    LicRig l;
    const double now = 1800000000;
    CHECK(contains(errOf([&] { l.st.activate("", now); }), "Paste your key"));
    CHECK(contains(errOf([&] { l.st.activate("   ", now); }), "Paste your key"));
    CHECK(contains(errOf([&] { l.st.activate("hello", now); }), "VNGD-"));
    CHECK(
        contains(errOf([&] { l.st.activate(license::makeKey(kOtherSeed, 1, 0, 0, 1), now); }), "not valid"));
    CHECK(contains(errOf([&] { l.st.activate(license::makeKey(kSeed, 1, 0, (long long)now - 10, 1), now); }),
                   "expired"));
    // none of those got saved
    CHECK_EQ(l.cfg.secretGet("license_key"), "");
    CHECK(!l.st.premium(now));
    std::string good = license::makeKey(kSeed, 1, 0, (long long)now + 100, 2);
    l.st.activate(good, now);
    CHECK(contains(errOf([&] { l.st.activate("VNGD-AAAA-1111", now); }), "typo"));
    // a failed try keeps the working key
    CHECK_EQ(l.cfg.secretGet("license_key"), good);
    CHECK(l.st.premium(now));
    // a broken stored key (edited by hand) is just "not active", never a crash
    l.cfg.secretSet("license_key", "VNGD-BROKEN");
    Json st = l.st.status(now);
    CHECK(!st["active"].asBool());
    CHECK(!st["error"].asStr().empty());
    l.cfg.secretSet("license_key", std::string("VNGD-") + std::string(300, 'A'));
    CHECK(!l.st.status(now)["active"].asBool());
}

TEST(licensestate_duration_keys_keep_their_clock) {
    LicRig l;
    const double t0 = 1800000000;
    // one hour from first use
    std::string key = license::makeKey(kSeed, 1, 0, 0, 91, 3600);
    Json a = l.st.activate(key, t0);
    CHECK(a["active"].asBool());
    CHECK_EQ(a["expires"].asInt(), (long long)t0 + 3600);
    CHECK_EQ(l.st.activation(91), t0);
    CHECK_EQ(l.st.status(t0 + 3000)["left"].asStr(), "00h 10m 00s");
    CHECK(!l.st.status(t0 + 3601)["active"].asBool());
    // removing the app's settings does not give a new hour
    TempDir fresh;
    Config cfgB(fresh.file("config.json"));
    LicenseState b(&cfgB, l.td.file("data"), "VM-AAAAAAAAAAAA", l.td.file("legacy/activations.json"));
    b.publicKeyHex = kPub;
    CHECK(contains(errOf([&] { b.activate(key, t0 + 4000); }), "expired"));
    // ... even when only the old-style file survived
    removeFile(l.td.file("data/license.json"));
    Config cfgC(fresh.file("c.json"));
    LicenseState c(&cfgC, l.td.file("data"), "VM-AAAAAAAAAAAA", l.td.file("legacy/activations.json"));
    c.publicKeyHex = kPub;
    CHECK_EQ(c.activation(91), t0);
    CHECK(contains(errOf([&] { c.activate(key, t0 + 4000); }), "expired"));
    // ... and the earliest of the two records wins
    writeFile(l.td.file("data/license.json"), R"({"activations":{"91":1799999000}})");
    CHECK_EQ(c.activation(91), 1799999000.0);
    CHECK_EQ(c.activation(92), 0.0);
    // another computer, never used it: gets its own hour
    TempDir other;
    Config cfgD(other.file("config.json"));
    LicenseState d(&cfgD, other.file("data"), "VM-BBBBBBBBBBBB", "");
    d.publicKeyHex = kPub;
    CHECK(d.activate(key, t0 + 100000)["active"].asBool());
    CHECK(fileExists(other.file("data/license.json")));
    // a damaged state file is replaced, not fatal
    writeFile(other.file("data/license.json"), "{{{");
    CHECK_EQ(d.activation(91), 0.0);
    CHECK(d.status(t0 + 100100)["active"].asBool());
}

TEST(licensestate_owner_keys_stay_on_one_computer) {
    TempDir shared;
    const double now = 1800000000;
    Config cfgA(shared.file("a.json"));
    LicenseState a(&cfgA, shared.file("data"), "VM-AAAAAAAAAAAA", "");
    a.publicKeyHex = kPub;
    Config cfgB(shared.file("b.json"));
    LicenseState b(&cfgB, shared.file("data"), "VM-BBBBBBBBBBBB", "");
    b.publicKeyHex = kPub;
    std::string founder = license::makeKey(kSeed, 1, 2, 0, 500),
                cofounder = license::makeKey(kSeed, 1, 1, 0, 501);
    Json st = a.activate(founder, now);
    CHECK(st["owner_role"].asBool());
    CHECK_EQ(st["badge"].asStr(), "MAIN FOUNDER");
    CHECK(contains(st["title"].asStr(), "silenthill"));
    CHECK(a.ownerRole(now));
    CHECK(contains(errOf([&] { b.activate(founder, now); }), "another computer"));
    CHECK_EQ(cfgB.secretGet("license_key"), "");
    // the same computer may enter it again
    CHECK(a.activate(founder, now)["active"].asBool());
    CHECK(b.activate(cofounder, now)["owner_role"].asBool());
    CHECK_EQ(b.status(now)["badge"].asStr(), "CO-FOUNDER");
    CHECK(contains(errOf([&] { a.activate(cofounder, now); }), "another computer"));
    // somebody copies the founder key into the other computer's settings by hand: still locked out
    cfgB.secretSet("license_key", founder);
    Json blocked = b.status(now);
    CHECK(!blocked["active"].asBool());
    CHECK(contains(blocked["error"].asStr(), "another computer"));
    // a normal key has no such lock
    std::string member = license::makeKey(kSeed, 1, 0, 0, 502);
    CHECK(a.activate(member, now)["active"].asBool());
    CHECK(b.activate(member, now)["active"].asBool());
}

// Everything connected: publish -> update -> broadcast -> ban -> licence
TEST(licensestate_a_key_for_one_computer) {
    const double now = 1800000000;
    LicRig mine, theirs("VM-BBBBBBBBBBBB");
    std::string key = license::makeKey(kSeed, 1, 0, (long long)now + 5000, 900, 0, "vm-aaaaaaaaaaaa ");
    CHECK(mine.st.activate(key, now)["premium"].asBool());
    CHECK(contains(errOf([&] { theirs.st.activate(key, now); }), "another computer"));
    // pasted straight into the settings
    theirs.cfg.secretSet("license_key", key);
    CHECK(!theirs.st.premium(now));
    CHECK(!mine.st.premium(now + 5001));
    // nothing in it can be changed: not the version, the end, or the computer
    std::string raw = license::decodeKey(key);
    for (size_t at : {0, 1, 2, 5, 12, 18}) {
        std::string bad = raw;
        bad[at] = (char)(bad[at] ^ 1);
        CHECK(errOf([&] { mine.st.activate(license::formatKey(bad), now); }) != "");
    }
    // an ordinary key can't be dressed up as one either
    std::string plain = license::decodeKey(license::makeKey(kSeed, 1, 0, 0, 901));
    CHECK(errOf([&] {
              mine.st.activate(
                  license::formatKey(plain.substr(0, 11) + std::string(8, 'x') + plain.substr(11)), now);
          }) != "");
    // a signed key of the free tier is a key, but not Premium
    CHECK(!mine.st.activate(license::makeKey(kSeed, 0, 0, 0, 902), now)["premium"].asBool());
}

TEST(licensestate_the_clock_cannot_be_turned_back) {
    CHECK_EQ(httpDate("Sun, 06 Nov 1994 08:49:37 GMT"), 784111777.0);
    CHECK_EQ(httpDate("Thu, 29 Feb 2024 00:00:00 GMT"), 1709164800.0);
    CHECK_EQ(httpDate("yesterday"), 0.0);
    CHECK_EQ(httpDate(""), 0.0);
    LicRig l;
    const double now = (double)(long long)nowSec();
    l.st.activate(license::makeKey(kSeed, 1, 0, (long long)now + 86400, 910));
    CHECK(l.st.premium());
    // a server says it is next week, so this computer's clock is wrong
    l.st.serverTime(now + 7 * 86400);
    CHECK(!l.st.status()["active"].asBool());
    // the next start has no internet: it is still remembered
    LicenseState again(&l.cfg, l.td.file("data"), "VM-AAAAAAAAAAAA", l.td.file("legacy/activations.json"));
    again.publicKeyHex = kPub;
    CHECK(!again.premium());
    // and a server can also put it right
    again.serverTime(now);
    CHECK(again.status()["active"].asBool());
    // a start date in the future would make a key last for years
    std::string day = license::makeKey(kSeed, 1, 0, 0, 911, 86400);
    writeFile(l.td.file("data/license.json"), R"({"activations":{"911":4000000000}})");
    LicenseState edited(&l.cfg, l.td.file("data"), "VM-AAAAAAAAAAAA", "");
    edited.publicKeyHex = kPub;
    CHECK_EQ(edited.activate(day, now)["expires"].asInt(), (long long)now + 86400);
    CHECK_EQ(edited.activation(911), now);
}

TEST(owner_panel_end_to_end) {
    KitRig k;
    const double now = 1800000000;
    // 1. the owner sets themselves up (the file survives a restart)
    owner::OwnerConfig oc = cfgFor(k.gh);
    std::string err;
    CHECK(owner::saveConfig(k.td.file("Vanguard"), oc, &err));
    owner::OwnerConfig loaded;
    CHECK(owner::loadConfig({k.td.path, k.td.file("Vanguard")}, loaded));
    owner::Kit kit(&k.gh, loaded);
    kit.publicKeyHex = kPub;
    kit.issuedLog = k.td.file("issued.txt");
    CHECK(kit.checkGithub()["canPush"].asBool());

    // 2. a customer's app, running 12.0.0, sees nothing new
    std::string exePath = k.td.file("customer/Vanguard.exe");
    makeDirs(k.td.file("customer"));
    std::string v0 = fakeExe("12.0.0");
    writeFile(exePath, v0);
    Updater up(&k.gh, "12.0.0", k.gh.repo);
    up.publicKeyHex = kPub;
    CHECK(!up.check().available);

    // 3. the owner publishes 12.0.1; the customer's app finds, downloads, checks and installs it
    std::string v1 = fakeExe("12.0.1", 150000, 'k');
    owner::Published pub = kit.publish(k.writeExe(v1, "build.exe"), "Bug fixes");
    CHECK_EQ(pub.tag, "v12.0.1");
    UpdateInfo info = up.check();
    CHECK(info.available);
    CHECK_EQ(info.notes, "Bug fixes");
    std::string got = up.download(info);
    up.install(got, exePath, info.version);
    std::string installed;
    readFile(exePath, installed);
    CHECK(installed == v1);
    up.version = "12.0.1";
    CHECK(!up.check().available);

    // 4. a broadcast reaches every app; a forged one never does
    kit.postBroadcast("Welcome to 12.0.1", "Thanks for updating!", "update");
    remote::Remote customer(&k.gh, k.gh.repo, kPub);
    CHECK_EQ(customer.news().size(), 1u);
    CHECK_EQ(customer.news()[0]["title"].asStr(), "Welcome to 12.0.1");

    // 5. the owner bans a machine; that app is told, others are not; un-banning frees it
    std::string bad = machineIdFrom("some-pc"), good = machineIdFrom("other-pc");
    kit.ban(bad, -1, "Resold keys");
    CHECK_EQ(customer.checkBanned(bad), "Resold keys");
    CHECK_EQ(customer.checkBanned(good), "");
    kit.unban(bad, -1);
    CHECK_EQ(customer.checkBanned(bad), "");

    // 6. keys made by the owner panel work in the app, and the founder key unlocks the owner role on one
    // computer
    owner::KeySpec sp;
    sp.role = 2;
    sp.days = 0;
    std::string founderKey = kit.makeKeys(sp)[0];
    LicRig l;
    Json st = l.st.activate(founderKey, now);
    CHECK(st["owner_role"].asBool());
    CHECK(st["lifetime"].asBool());
    owner::KeySpec week;
    week.days = 7;
    std::string memberKey = kit.makeKeys(week)[0];
    CHECK(l.st.activate(memberKey, now)["active"].asBool());
    int issuedLines = (int)kit.issuedKeys().size();
    CHECK_EQ(issuedLines, 2);
    // 7. a banned key is caught by its number
    long long keyId = (long long)license::peek(memberKey, kPub).keyId;
    kit.ban("", keyId, "Chargeback");
    CHECK_EQ(customer.checkBanned(good, keyId), "Chargeback");
}

TEST(kit_makes_keys_for_one_computer) {
    fake::GitHub g;
    owner::Kit kit(&g, orig::cfgFor(g));
    kit.publicKeyHex = kPub;
    owner::KeySpec sp;
    sp.days = 30;
    sp.machine = " vm-3f9a2c71b0d4";
    std::string key = kit.makeKeys(sp).at(0);
    license::KeyInfo i = license::peek(key, kPub);
    CHECK(i.machine == license::machineTag("VM-3F9A2C71B0D4"));
    CHECK(std::abs((double)i.expires - nowSec() - 30 * 86400.0) < 60);
    sp.days = 0;
    CHECK(license::peek(kit.makeKeys(sp).at(0), kPub).lifetime);
    sp.machine = "my pc";
    CHECK(contains(errOf([&] { kit.makeKeys(sp); }), "looks like VM-"));
}
