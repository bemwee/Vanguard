#include <fstream>
#include <set>
#include <unistd.h>
#include "t.h"
#include "ownerrig.h"
#include "../src/core/machineid.h"
using namespace vg;
using namespace orig;

// ---- compared with what Python (cryptography + json.dumps) produced for the same inputs ---------------------------------------
TEST(owner_matches_python_keys) {
    CHECK_EQ(license::publicKeyOf(kSeed), kPub);
    std::string k2 = license::makeKey(kSeed, 1, 2, 0, 0xDEADBEEFu, 604800);
    std::string k1 = license::makeKey(kSeed, 1, 0, 2000000000, 7, 0);
    std::string k0 = license::makeKey(kSeed, 1, 1, 0, 4294967295u, 0);
    CHECK_EQ(k2, "VNGD-AIAQEA-AJHKAN-5LN654-DWXMRS-ROXQ3A-N6ULNB-YMCCYW-7TOLX7-LCTSXY-OZUQ46-BFUAGW-WP63FB-IDO5A4-LAV3XD-7DLK57-Q253GU-NUF62V-HATJRM-UHQAAR-2UQJQI");
    CHECK_EQ(k1, "VNGD-AEAQA5-ZVSQAA-AAAAA7-SVAH3Y-4CHCJ6-K6C6U7-DQOTJR-4BGH4Y-ZSUPUH-TNWTJB-J2EQIY-V3J4IO-FBTGJI-3RCFC5-4UUOKV-HOCIBA-FNFHWL-RZVNXE-FIKNS2-UXFVYP");
    CHECK_EQ(k0, "VNGD-AEAQCA-AAAAAP-777777-2C3J3E-W7RJ2I-74VK54-KQF7PT-5ULAH3-4QPGJD-GFW6DW-FUDPD7-EEVNMR-YDH4TS-CQWKYV-PJKIU3-E47N3O-UE35XT-3WP7WJ-7O7JJW-UGAXIM");

    license::KeyInfo a = license::verify(k2, 1000, 500, kPub);
    CHECK_EQ(a.role, "founder"); CHECK_EQ(a.tier, "Premium"); CHECK_EQ(a.keyId, 0xDEADBEEFu); CHECK_EQ(a.duration, 604800);
    CHECK_EQ(a.expires, 500 + 604800); CHECK(!a.lifetime);
    CHECK(contains(a.title, "silenthill"));
    license::KeyInfo b = license::verify(k1, 1700000000, -1, kPub);
    CHECK_EQ(b.role, "member"); CHECK_EQ(b.expires, 2000000000); CHECK_EQ(b.keyId, 7u); CHECK_EQ(b.title, "");
    CHECK(contains(errOf([&] { license::verify(k1, 2000000001.0, -1, kPub); }), "expired"));
    license::KeyInfo c = license::verify(k0, 1700000000, -1, kPub);
    CHECK_EQ(c.role, "cofounder"); CHECK(c.lifetime); CHECK_EQ(c.keyId, 4294967295u); CHECK(contains(c.title, "Berry"));
    // the real public key built into the app does not accept keys of the test pair
    CHECK(contains(errOf([&] { license::verify(k0); }), "not valid"));
    CHECK(contains(errOf([&] { license::peek(k0); }), "not valid"));
}

TEST(owner_matches_python_signed_docs) {
    Json m1 = jobj({{"id", 1700000000LL}, {"title", "H\xC3\xA9llo \"w\xC3\xB6rld\" \xF0\x9F\x98\x80"}, {"body", std::string("line1\nline2\ttab \\ / \x7f \x01")}, {"kind", "info"}, {"time", 1700000000LL}});
    Json m2 = jobj({{"id", 2}, {"title", "b"}, {"body", ""}, {"kind", "warn"}, {"time", 5}});
    Json payload = jobj({{"messages", jarr({m1, m2})}});
    CHECK_EQ(remote::canonicalJson(payload), R"JSON({"messages":[{"body":"line1\nline2\ttab \\ / \u007f \u0001","id":1700000000,"kind":"info","time":1700000000,"title":"H\u00e9llo \"w\u00f6rld\" \ud83d\ude00"},{"body":"","id":2,"kind":"warn","time":5,"title":"b"}]})JSON");
    Json doc = remote::signPayload(kSeed, payload);
    CHECK_EQ(doc["sig"].asStr(), "0segke+5E+zl/NxfWo8yesjwS8LN3ObCjSzVg3sUEZwm3sY1DihuWtbA5LpsX/LPPjcS/2o2zVipjSJGggJ3BA==");
    CHECK(remote::verifyDoc(doc, kPub).isObj());

    Json bl = jobj({{"machines", jarr({"VM-0123456789AB"})}, {"keys", jarr({12345, 4294967295LL})}, {"message", "Revoked \xE2\x9C\x93"}});
    CHECK_EQ(remote::canonicalJson(bl), R"JSON({"keys":[12345,4294967295],"machines":["VM-0123456789AB"],"message":"Revoked \u2713"})JSON");
    Json bdoc = remote::signPayload(kSeed, bl);
    CHECK_EQ(bdoc["sig"].asStr(), "WqDjzlybfGaodiyrU/xaB0CGhcdgKjVqyykIavSmFlFaSkNlBnEJ/yJ32jHz899ArrI4GG762sNIGHKS/g1CBA==");

    // what is written to GitHub and read back (pretty-printed, re-parsed) must still verify
    Json again = Json::parse(doc.dump(2));
    CHECK(remote::verifyDoc(again, kPub).isObj());
    Json again2 = Json::parse(bdoc.dump());
    CHECK(remote::verifyDoc(again2, kPub).isObj());
}

TEST(owner_signed_docs_reject_forgery) {
    Json payload = jobj({{"messages", jarr({jobj({{"id", 1}, {"title", "hi"}, {"body", "there"}, {"kind", "info"}, {"time", 10}})})}});
    Json doc = remote::signPayload(kSeed, payload);
    CHECK(remote::verifyDoc(doc, kPub).isObj());
    Json bad = doc; bad["payload"]["messages"].arrMut()[0]["title"] = "evil";
    CHECK(remote::verifyDoc(bad, kPub).isNull());
    Json bad2 = doc; bad2["payload"]["extra"] = 1;
    CHECK(remote::verifyDoc(bad2, kPub).isNull());
    CHECK(remote::verifyDoc(remote::signPayload(kOtherSeed, payload), kPub).isNull());     // signed by somebody else
    CHECK(remote::verifyDoc(doc, license::publicKeyOf(kOtherSeed)).isNull());               // checked with another public key
    CHECK(remote::verifyDoc(doc, kPub).isObj());
    Json nosig = doc; nosig.erase("sig"); CHECK(remote::verifyDoc(nosig, kPub).isNull());
    Json shortsig = doc; shortsig["sig"] = "AAAA"; CHECK(remote::verifyDoc(shortsig, kPub).isNull());
    Json junkSig = doc; junkSig["sig"] = "!!!not base64!!!"; CHECK(remote::verifyDoc(junkSig, kPub).isNull());
    Json numSig = doc; numSig["sig"] = 5; CHECK(remote::verifyDoc(numSig, kPub).isNull());
    CHECK(remote::verifyDoc(Json(), kPub).isNull());
    CHECK(remote::verifyDoc(Json("text"), kPub).isNull());
    CHECK(remote::verifyDoc(Json::array(), kPub).isNull());
    CHECK(remote::verifyDoc(doc, "").isNull());                                             // no / broken public key
    CHECK(remote::verifyDoc(doc, "zz").isNull());
    CHECK(contains(errOf([&] { remote::signPayload("short", payload); }), "64"));
}

TEST(owner_canonical_json_details) {
    CHECK_EQ(remote::canonicalJson(Json()), "null");
    CHECK_EQ(remote::canonicalJson(Json(true)), "true");
    CHECK_EQ(remote::canonicalJson(Json(-5)), "-5");
    CHECK_EQ(remote::canonicalJson(Json::array()), "[]");
    CHECK_EQ(remote::canonicalJson(Json::object()), "{}");
    Json o = jobj({{"b", 1}, {"a", jobj({{"z", Json()}, {"y", jarr({1, "x", false})}})}, {"B", 2}});
    CHECK_EQ(remote::canonicalJson(o), R"({"B":2,"a":{"y":[1,"x",false],"z":null},"b":1})");     // sorted by code point: capitals first
    CHECK_EQ(remote::canonicalJson(Json("a/b")), R"("a/b")");                                    // a slash is not escaped
    CHECK_EQ(remote::canonicalJson(Json("\b\f\r")), R"("\b\f\r")");
    CHECK_EQ(remote::canonicalJson(Json("\xC3\xA9")), R"("\u00e9")");
    CHECK_EQ(remote::canonicalJson(Json("\xF0\x9F\x98\x80")), R"("\ud83d\ude00")");               // outside the BMP: a surrogate pair
    CHECK_EQ(remote::canonicalJson(Json("\xE2\x82\xAC")), R"("\u20ac")");
    CHECK_EQ(remote::canonicalJson(Json("\xC0\xAF")), R"("\ufffd")");                              // damaged UTF-8 never crashes
    CHECK_EQ(remote::canonicalJson(Json("\xFF")), R"("\ufffd")");
    CHECK_EQ(remote::canonicalJson(Json(std::string("a\0b", 3))), R"("a\u0000b")");
}

TEST(owner_news_normalizing) {
    Json payload = jobj({{"messages", jarr({
        jobj({{"id", 1}, {"title", "old"}, {"time", 100}}),
        Json("not an object"),
        jobj({{"title", 5}, {"body", Json()}, {"kind", 7}, {"time", 300}}),
        jobj({{"id", "x"}, {"title", "same time A"}, {"time", 200}}),
        jobj({{"id", "y"}, {"title", "same time B"}, {"time", 200}})})}});
    std::vector<Json> n = remote::normalizeNews(payload);
    CHECK_EQ(n.size(), 4u);
    CHECK_EQ(n[0]["title"].asStr(), "5");                 // numbers become text
    CHECK_EQ(n[0]["kind"].asStr(), "info");               // an odd kind -> info
    CHECK_EQ(n[0]["body"].asStr(), "");
    CHECK_EQ(n[1]["title"].asStr(), "same time A");       // equal times keep their order
    CHECK_EQ(n[2]["title"].asStr(), "same time B");
    CHECK_EQ(n[3]["title"].asStr(), "old");
    CHECK(remote::normalizeNews(Json()).empty());
    CHECK(remote::normalizeNews(jobj({{"messages", "nope"}})).empty());
}

// ---- keys ----------------------------------------------------------------------------------------------------------------------
TEST(license_key_checks) {
    long long now = 1800000000;
    std::string k = license::makeKey(kSeed, 1, 0, now + 1000, 55);
    CHECK_EQ(license::verify(k, (double)now, -1, kPub).keyId, 55u);
    CHECK(contains(errOf([&] { license::verify(k, (double)now + 1001, -1, kPub); }), "expired"));
    CHECK_EQ(license::peek(k, kPub).expires, now + 1000);                              // peek never checks the date
    std::string spaced = " " + lower(k.substr(0, 20)) + "\n  " + k.substr(20) + " ";
    CHECK_EQ(license::verify(spaced, (double)now, -1, kPub).keyId, 55u);               // case, spaces and line breaks don't matter
    CHECK(contains(errOf([&] { license::verify(""); }), "VNGD-"));
    CHECK(contains(errOf([&] { license::verify("hello world"); }), "VNGD-"));
    CHECK(contains(errOf([&] { license::verify("VNGD-AAAA-1111", (double)now, -1, kPub); }), "typo"));
    CHECK(contains(errOf([&] { license::verify("VNGD-AAAAAA-BBBBBB", (double)now, -1, kPub); }), "incomplete"));
    CHECK(contains(errOf([&] { license::verify(k.substr(0, k.size() - 8), (double)now, -1, kPub); }), "incomplete"));
    std::string flipped = k; flipped[12] = flipped[12] == 'A' ? 'B' : 'A';
    CHECK(contains(errOf([&] { license::verify(flipped, (double)now, -1, kPub); }), "not valid"));
    std::string other = license::makeKey(kOtherSeed, 1, 0, now + 1000, 55);
    CHECK(contains(errOf([&] { license::verify(other, (double)now, -1, kPub); }), "not valid"));
    // a duration key counts from its first use
    std::string d = license::makeKey(kSeed, 1, 0, 0, 9, 3600);
    CHECK_EQ(license::verify(d, 5000, 5000, kPub).expires, 8600);
    CHECK_EQ(license::verify(d, 8600, 5000, kPub).expires, 8600);
    CHECK(contains(errOf([&] { license::verify(d, 8601, 5000, kPub); }), "expired"));
    CHECK_EQ(license::verify(d, 100000, 99000, kPub).expires, 102600);                  // started later -> ends later
    // lifetime
    std::string life = license::makeKey(kSeed, 1, 0, 0, 3);
    CHECK(license::verify(life, 4e9, -1, kPub).lifetime);
    CHECK_EQ(license::timeLeft(0, 5), "Lifetime");
    CHECK_EQ(license::timeLeft(100 + 86400 + 3600 + 60 + 9, 100), "1d 01h 01m 09s");
    CHECK_EQ(license::timeLeft(100 + 59, 100), "00h 00m 59s");
    CHECK_EQ(license::timeLeft(50, 100), "00h 00m 00s");                                // already over: never negative
}

TEST(license_make_and_format_validation) {
    CHECK(contains(errOf([&] { license::makeKey(kSeed, 1, 3); }), "isn't known"));
    CHECK(contains(errOf([&] { license::makeKey(kSeed, 1, -1); }), "isn't known"));
    CHECK(contains(errOf([&] { license::makeKey(kSeed, 300, 0); }), "isn't known"));
    CHECK(contains(errOf([&] { license::makeKey(kSeed, 1, 0, 0, 1, 5000000000LL); }), "too long"));
    CHECK(contains(errOf([&] { license::makeKey(kSeed, 1, 0, -1); }), "too long"));
    CHECK(contains(errOf([&] { license::makeKey("zzzz", 1, 0); }), "64"));
    CHECK(contains(errOf([&] { license::publicKeyOf(std::string(63, 'a')); }), "64"));
    CHECK(license::isHex64(std::string(64, 'f')));
    CHECK(license::isHex64(std::string(64, 'A')));
    CHECK(!license::isHex64(std::string(63, 'f')));
    CHECK(!license::isHex64(std::string(63, 'f') + "g"));
    CHECK(!license::isHex64(""));
    std::string raw; for (int i = 0; i < 75; i++) raw += (char)(i * 7);
    CHECK_EQ(license::decodeKey(license::formatKey(raw)), raw);
    CHECK(startsWith(license::formatKey(raw), "VNGD-"));
    CHECK(license::verifyFile("data", std::string(63, 'x'), kPub) == false);
    CHECK(license::verifyFile("data", std::string(64, 'x'), "bad") == false);
    std::string sig = signExe("data");
    CHECK(license::verifyFile("data", sig, kPub));
    CHECK(!license::verifyFile("datb", sig, kPub));
    CHECK_EQ(license::roleTitle("member"), "");
    CHECK(contains(license::roleTitle("founder"), "Main Founder"));
    CHECK(contains(license::roleTitle("cofounder"), "Co-Founder"));
}

// ---- version numbers -----------------------------------------------------------------------------------------------------------
TEST(version_parse_and_compare) {
    int v[3] = {0, 0, 0};
    CHECK(parseVersion("v12.0.1", v)); CHECK_EQ(v[0], 12); CHECK_EQ(v[1], 0); CHECK_EQ(v[2], 1);
    CHECK(parseVersion("V1.22.333", v)); CHECK_EQ(v[1], 22); CHECK_EQ(v[2], 333);
    CHECK(parseVersion("0.0.0", v));
    for (const char* bad : {"", "v", "1", "1.2", "1.2.3.4", "1.2.x", "a.b.c", "1..2", "1.2.3-beta", " 1.2.3", "1.2.3 ", "123456.0.0", "v-1.0.0", "1.2.3\n"}) {
        CHECK(!parseVersion(bad, v));
    }
    CHECK_EQ(compareVersions("12.0.1", "12.0.0"), 1);
    CHECK_EQ(compareVersions("12.0.0", "12.0.1"), -1);
    CHECK_EQ(compareVersions("12.0.0", "v12.0.0"), 0);
    CHECK_EQ(compareVersions("9.9.9", "10.0.0"), -1);                       // numbers, not text
    CHECK_EQ(compareVersions("12.0.10", "12.0.9"), 1);
    CHECK_EQ(compareVersions("12.2.0", "12.10.0"), -1);
    CHECK_EQ(compareVersions("nonsense", "12.0.0"), 0);
    CHECK_EQ(std::string(kVersion), VG_VERSION);
    CHECK_EQ(std::string(versionMarker()), mark(VG_VERSION));
}

TEST(version_marker_in_files) {
    CHECK_EQ(findVersionMarker(""), "");
    CHECK_EQ(findVersionMarker("nothing here"), "");
    CHECK_EQ(findVersionMarker("xx" + mark("12.0.1") + "yy"), "12.0.1");
    CHECK_EQ(findVersionMarker(mark("12.0.1") + std::string(100, 'z') + mark("12.0.1")), "12.0.1");        // the same version twice is fine
    CHECK_EQ(findVersionMarker(mark("12.0.1") + mark("12.0.2")), "");                                       // two different: don't guess
    std::string prefix = mark("1.0.0").substr(0, 12);
    CHECK_EQ(findVersionMarker(prefix), "");                                                               // just the beginning
    CHECK_EQ(findVersionMarker(prefix + std::string(1, '\0') + "12.0.1>"), "");                            // text in program code is followed by a 0 byte
    CHECK_EQ(findVersionMarker(prefix + "abc>"), "");
    CHECK_EQ(findVersionMarker(prefix + "11.0>"), "");
    CHECK_EQ(findVersionMarker(prefix + "12.0.1"), "");                                                    // no closing >
    CHECK_EQ(findVersionMarker(prefix + "1.2.3.4>"), "");
    CHECK_EQ(findVersionMarker(prefix + "abc>" + mark("2.0.0")), "2.0.0");                                  // junk is skipped, a real one still counts
    // the real thing: THIS test program was built with the marker inside it
    std::string self; std::ifstream f("/proc/self/exe", std::ios::binary);
    if (f) {
        self.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        CHECK(self.size() > 100000);
        CHECK_EQ(findVersionMarker(self), VG_VERSION);
    }
}

// ---- machine id ------------------------------------------------------------------------------------------------------------------
TEST(machine_id_format_and_stability) {
    CHECK_EQ(machineIdFrom("abc|def"), "VM-CDB39F443BFA");                        // same as Python: sha256("vanguard-salt-v11|abc|def")
    CHECK(validMachineId("VM-CDB39F443BFA"));
    CHECK(validMachineId("VM-0123456789AB"));
    for (const char* bad : {"", "VM-", "VM-CDB39F443BF", "VM-CDB39F443BFAA", "vm-CDB39F443BFA", "VM-cdb39f443bfa", "VM-CDB39F443BFG", "XX-CDB39F443BFA", "VM CDB39F443BFA", " VM-CDB39F443BFA"}) {
        CHECK(!validMachineId(bad));
    }
    CHECK(machineIdFrom("a") != machineIdFrom("b"));
    CHECK(validMachineId(machineIdFrom("")));
    TempDir td; setenv("VANGUARD_RESTORE_HOME", td.path.c_str(), 1);
    std::string a = machineId(), b = machineId();
    CHECK(validMachineId(a)); CHECK_EQ(a, b);
    unsetenv("VANGUARD_RESTORE_HOME");
}

// ---- Remote: what the app reads from GitHub -------------------------------------------------------------------------------------
static Json twoNews() {
    return remote::signPayload(kSeed, jobj({{"messages", jarr({jobj({{"id", 1}, {"title", "old"}, {"body", "b"}, {"kind", "info"}, {"time", 100}}), jobj({{"id", 2}, {"title", "new"}, {"body", "c"}, {"kind", "warn"}, {"time", 200}})})}}));
}

TEST(remote_reads_signed_news) {
    fake::GitHub gh;
    remote::Remote r(&gh, gh.repo, kPub);
    CHECK(r.news().empty()); CHECK(r.reachable);                                  // nothing published yet
    gh.putRaw("news.json", twoNews().dump(2));
    std::vector<Json> n = r.news();
    CHECK_EQ(n.size(), 2u); CHECK_EQ(n[0]["title"].asStr(), "new"); CHECK_EQ(n[0]["kind"].asStr(), "warn"); CHECK_EQ(n[1]["title"].asStr(), "old");
    CHECK(gh.saw("GET [raw.githubusercontent.com]/bemwee/Vanguard/main/news.json"));
    gh.putRaw("news.json", remote::signPayload(kOtherSeed, jobj({{"messages", jarr({jobj({{"title", "fake"}, {"time", 1}})})}})).dump());
    CHECK(r.news().empty());                                                      // signed by a stranger
    gh.putRaw("news.json", "{ not json at all");
    CHECK(r.news().empty());
    gh.putRaw("news.json", "[1,2,3]");
    CHECK(r.news().empty());
    gh.putRaw("news.json", twoNews().dump());
    gh.offline = true;
    CHECK(r.news().empty()); CHECK(!r.reachable);
    gh.offline = false;
    CHECK_EQ(r.news().size(), 2u); CHECK(r.reachable);
    remote::Remote builtin(&gh, gh.repo);                                         // the app's own public key: the test pair is a stranger to it
    CHECK(builtin.news().empty());
    remote::Remote nowhere(&gh, "");
    CHECK(nowhere.news().empty());
    remote::Remote wrongRepo(&gh, "someone/else", kPub);
    CHECK(wrongRepo.news().empty()); CHECK(wrongRepo.reachable);                  // a 404 is "nothing yet", not "offline"
}

TEST(remote_ban_checks) {
    fake::GitHub gh;
    remote::Remote r(&gh, gh.repo, kPub);
    CHECK_EQ(r.checkBanned("VM-0123456789AB", 5), "");                            // no list at all: everybody is fine
    Json bl = jobj({{"machines", jarr({"VM-0123456789AB"})}, {"keys", jarr({12345, 4294967295LL})}, {"message", "Revoked"}});
    gh.putRaw("banlist.json", remote::signPayload(kSeed, bl).dump());
    CHECK_EQ(r.checkBanned("VM-0123456789AB"), "Revoked");
    CHECK_EQ(r.checkBanned("VM-AAAAAAAAAAAA"), "");
    CHECK_EQ(r.checkBanned("VM-AAAAAAAAAAAA", 12345), "Revoked");                  // the key is banned even on another computer
    CHECK_EQ(r.checkBanned("VM-AAAAAAAAAAAA", 4294967295LL), "Revoked");
    CHECK_EQ(r.checkBanned("VM-AAAAAAAAAAAA", 999), "");
    CHECK_EQ(r.checkBanned("VM-AAAAAAAAAAAA", -1), "");
    CHECK_EQ(r.checkBanned("", -1), "");
    CHECK_EQ(r.checkBanned("", 12345), "Revoked");
    CHECK_EQ(r.checkBanned("vm-0123456789ab"), "");                               // ids are compared exactly (the app always writes upper case)
    gh.putRaw("banlist.json", remote::signPayload(kSeed, jobj({{"machines", jarr({"VM-0123456789AB"})}})).dump());
    CHECK_EQ(r.checkBanned("VM-0123456789AB"), "Your access to Vanguard has been revoked.");   // no message -> the default
    gh.putRaw("banlist.json", remote::signPayload(kOtherSeed, bl).dump());
    CHECK_EQ(r.checkBanned("VM-0123456789AB"), "");                               // a forged list does not lock anyone out
    gh.putRaw("banlist.json", "garbage");
    CHECK_EQ(r.checkBanned("VM-0123456789AB"), "");
    gh.putRaw("banlist.json", remote::signPayload(kSeed, jobj({{"machines", "VM-0123456789AB"}, {"keys", jarr({"12345", Json()})}})).dump());
    CHECK_EQ(r.checkBanned("VM-0123456789AB", 12345), "");                        // wrong shapes are ignored, never crash
    gh.putRaw("banlist.json", twoNews().dump());
    gh.offline = true;
    CHECK_EQ(r.checkBanned("VM-0123456789AB"), "");                               // offline: never lock out because of no internet
}

// ---- the owner's files ----------------------------------------------------------------------------------------------------------
TEST(owner_key_text_and_config_files) {
    std::string hex;
    CHECK(owner::keyFromText(kSeed, hex)); CHECK_EQ(hex, kSeed);
    CHECK(owner::keyFromText(std::string("  ") + kSeed + "\r\n", hex));
    CHECK(owner::keyFromText(std::string("\xEF\xBB\xBF") + kSeed + "\n", hex)); CHECK_EQ(hex, kSeed);     // Notepad's byte-order mark
    CHECK(owner::keyFromText(std::string("{\"private_key\": \"") + kSeed + "\"}", hex));
    CHECK(!owner::keyFromText("", hex));
    CHECK(!owner::keyFromText("hello", hex));
    CHECK(!owner::keyFromText(std::string(63, 'a'), hex));
    CHECK(!owner::keyFromText("{\"private_key\": 5}", hex));
    CHECK(!owner::keyFromText("{ broken", hex));
    CHECK(owner::validRepo("bemwee/Vanguard")); CHECK(owner::validRepo("a-b/c_d.e"));
    for (const char* bad : {"", "bemwee", "/x", "x/", "a/b/c", "a b/c", "a/b c", "https://github.com/a/b", "a/b?x=1"}) { CHECK(!owner::validRepo(bad)); }

    TempDir td; owner::OwnerConfig c; std::string problem;
    CHECK(!owner::loadConfig({td.path}, c, &problem)); CHECK(problem.empty());                 // not there is not a problem
    CHECK(!owner::loadConfig({}, c, &problem)); CHECK(!owner::loadConfig({""}, c, &problem));
    c.privateKey = kSeed; c.githubToken = "ghp_abc"; c.repo = "me/repo";
    std::string err; CHECK(owner::saveConfig(td.file("a/b"), c, &err)); CHECK(err.empty());
    owner::OwnerConfig back; CHECK(owner::loadConfig({td.file("nothing"), td.file("a/b")}, back, &problem));
    CHECK_EQ(back.privateKey, kSeed); CHECK_EQ(back.githubToken, "ghp_abc"); CHECK_EQ(back.repo, "me/repo"); CHECK(endsWith(back.path, owner::kOwnerFile)); CHECK(back.hasGithub());
    owner::OwnerConfig noRepo; noRepo.privateKey = kSeed;
    CHECK(owner::saveConfig(td.file("c"), noRepo));
    owner::OwnerConfig d; CHECK(owner::loadConfig({td.file("c")}, d)); CHECK_EQ(d.repo, owner::kDefaultRepo); CHECK_EQ(d.githubToken, ""); CHECK(!d.hasGithub());
    // the first folder that has the file wins
    owner::OwnerConfig other = c; other.repo = "x/y"; CHECK(owner::saveConfig(td.file("first"), other));
    owner::OwnerConfig e; CHECK(owner::loadConfig({td.file("first"), td.file("a/b")}, e)); CHECK_EQ(e.repo, "x/y");
    // refusals
    CHECK(!owner::saveConfig(td.file("d"), owner::OwnerConfig(), &err)); CHECK(contains(err, "64"));
    owner::OwnerConfig badRepo = c; badRepo.repo = "nope"; CHECK(!owner::saveConfig(td.file("d"), badRepo, &err)); CHECK(contains(err, "bemwee/Vanguard"));
    CHECK(!fileExists(td.file("d/vanguard_owner.json")));
    // damaged files explain themselves
    makeDirs(td.file("bad1"));
    writeFile(td.file("bad1/vanguard_owner.json"), "{ nope");
    CHECK(!owner::loadConfig({td.file("bad1")}, e, &problem)); CHECK(contains(problem, "damaged"));
    makeDirs(td.file("bad2")); writeFile(td.file("bad2/vanguard_owner.json"), R"({"private_key":"12345"})");
    CHECK(!owner::loadConfig({td.file("bad2")}, e, &problem)); CHECK(contains(problem, "64"));
    makeDirs(td.file("bad3")); writeFile(td.file("bad3/vanguard_owner.json"), std::string("{\"private_key\":\"") + kSeed + "\",\"repo\":\"a b\"}");
    CHECK(!owner::loadConfig({td.file("bad3")}, e, &problem)); CHECK(contains(problem, "bemwee/Vanguard"));
    makeDirs(td.file("bad4")); writeFile(td.file("bad4/vanguard_owner.json"), "[1]");
    CHECK(!owner::loadConfig({td.file("bad4")}, e, &problem)); CHECK(contains(problem, "damaged"));
}

TEST(owner_finds_the_key_file_and_zips) {
    TempDir td;
    makeDirs(td.file("Desktop/discord bot/owner")); writeFile(td.file("Desktop/discord bot/owner/vanguard_private_key.txt"), std::string(kSeed) + "\n");
    makeDirs(td.file("Downloads/node_modules/x")); writeFile(td.file("Downloads/node_modules/x/vanguard_private_key.txt"), kSeed);         // skipped folder
    makeDirs(td.file("Documents")); writeFile(td.file("Documents/vanguard_private_key.txt"), "this is not a key");                           // wrong content
    makeDirs(td.file("Documents/json")); writeFile(td.file("Documents/json/vanguard_private_key.txt"), std::string("{\"private_key\":\"") + kOtherSeed + "\"}");
    makeDirs(td.file("deep/1/2/3/4/5")); writeFile(td.file("deep/1/2/3/4/5/vanguard_private_key.txt"), kSeed);                                // too deep
    makeDirs(td.file("big")); writeFile(td.file("big/vanguard_private_key.txt"), std::string(10000, 'a'));
    writeFile(td.file("Desktop/other.txt"), kSeed);
    std::vector<std::string> found = owner::findKeyFiles({td.path}, 3);
    CHECK_EQ(found.size(), 2u);
    std::set<std::string> s; for (const auto& f : found) s.insert(slashes(f));
    CHECK(s.count(slashes(td.file("Desktop/discord bot/owner/vanguard_private_key.txt"))) == 1);
    CHECK(s.count(slashes(td.file("Documents/json/vanguard_private_key.txt"))) == 1);
    CHECK_EQ(owner::findKeyFiles({td.path}, 8).size(), 3u);                                             // looking deeper finds the deep one
    CHECK_EQ(owner::findKeyFiles({td.path, td.path}, 3).size(), 2u);                                      // no duplicates
    CHECK(owner::findKeyFiles({td.file("nope")}, 3).empty());
    CHECK(owner::findKeyFiles({}, 3).empty());

    TempDir z;
    writeFile(z.file("owner_tools_v11.zip"), "PK"); writeFile(z.file("Owner_Tools (1).ZIP"), "PK"); writeFile(z.file("vanguard-owner-only.zip"), "PK");
    writeFile(z.file("holiday.zip"), "PK"); writeFile(z.file("owner_tools.txt"), "x"); makeDirs(z.file("sub")); writeFile(z.file("sub/owner_tools_old.zip"), "PK");
    makeDirs(z.file("a/b/c")); writeFile(z.file("a/b/c/owner_tools_deep.zip"), "PK");
    CHECK_EQ(owner::findOwnerZips({z.path}, 2).size(), 4u);
    CHECK_EQ(owner::findOwnerZips({z.path}, 5).size(), 5u);
    CHECK(owner::findOwnerZips({z.file("missing")}, 2).empty());

    std::vector<std::string> roots = owner::defaultSearchRoots(td.file("Desktop"));
    bool hasExeDir = false; for (const auto& r : roots) { if (slashes(r) == slashes(td.file("Desktop"))) hasExeDir = true; }
    CHECK(hasExeDir);
    CHECK(owner::defaultSearchRoots("").size() <= 8);
    std::set<std::string> uniq(roots.begin(), roots.end()); CHECK_EQ(uniq.size(), roots.size());       // no folder twice
}
