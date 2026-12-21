#include "t.h"
#include "testutil.h"
#include "../src/core/config.h"
using namespace vg;

TEST(config_defaults_and_set) {
    TempDir td;
    Config c(td.file("config.json"));
    CHECK(c.flag("options.copy_roles"));
    CHECK_EQ(c.num("callback_port"), 8765);
    CHECK(c.set("options.dry_run", Json(true)));
    CHECK(c.flag("options.dry_run"));
    CHECK(c.set("source", Json("123")));
    Config again(td.file("config.json"));
    CHECK(again.flag("options.dry_run"));
    CHECK_EQ(again.str("source"), "123");
}

TEST(config_type_and_clamp) {
    TempDir td;
    Config c(td.file("config.json"));
    // wrong type -> default (false)
    c.set("options.dry_run", Json("yes please"));
    CHECK(!c.flag("options.dry_run"));
    c.set("window.width", Json(5));
    CHECK_EQ(c.num("window.width"), 640);
    c.set("window.scale", Json(9.0));
    CHECK(c.num("window.scale") <= 2.5);
    c.set("options.delay_seconds", Json(0.0));
    CHECK(c.num("options.delay_seconds") >= 0.3);
    c.set("callback_port", Json(80));
    CHECK_EQ(c.num("callback_port"), 8765);
    CHECK(!c.set("nothing.here", Json(1)));
}

TEST(config_damaged_file_recovers) {
    TempDir td;
    writeFile(td.file("config.json"), "{ this is not json");
    Config c(td.file("config.json"));
    CHECK(c.recovered);
    CHECK(fileExists(td.file("config.json.bad")));
    CHECK_EQ(c.num("callback_port"), 8765);
}

TEST(config_merges_unknown_and_missing) {
    TempDir td;
    writeFile(td.file("config.json"),
              R"({"options":{"dry_run":true,"alien":1},"callback_port":9000,"junk":5,"window":"oops"})");
    Config c(td.file("config.json"));
    CHECK(c.flag("options.dry_run"));
    CHECK_EQ(c.num("callback_port"), 9000);
    CHECK(c.get("junk").isNull());
    CHECK(c.get("options.alien").isNull());
    // window was not an object -> defaults
    CHECK_EQ(c.num("window.width"), 1180);
    // missing key -> default
    CHECK(c.flag("options.copy_roles"));
}

TEST(config_secrets_and_backend) {
    TempDir td;
    Config c(td.file("config.json"));
    CHECK(c.secretSet("bot_token", "  tok123  "));
    CHECK_EQ(c.secretGet("bot_token"), "tok123");
    CHECK(startsWith(c.snapshot()["secrets"]["bot_token"].asStr(), "plain:"));
    CHECK(!c.secretSet("other", "x"));
    // a fake "DPAPI": reverses the text
    SecretBackend b;
    b.protect = [](const std::string& p, std::string& o) {
        o = std::string(p.rbegin(), p.rend());
        return true;
    };
    b.unprotect = [](const std::string& s, std::string& o) {
        o = std::string(s.rbegin(), s.rend());
        return true;
    };
    setSecretBackend(b);
    CHECK(c.secretSet("client_secret", "abc"));
    CHECK(startsWith(c.snapshot()["secrets"]["client_secret"].asStr(), "dpapi:"));
    CHECK_EQ(c.secretGet("client_secret"), "abc");
    // the older plain value still readable
    CHECK_EQ(c.secretGet("bot_token"), "tok123");
    SecretBackend broken;
    broken.protect = [](const std::string&, std::string& o) {
        o = "x";
        return true;
    };
    broken.unprotect = [](const std::string&, std::string&) {
        return false;
    };
    setSecretBackend(broken);
    // never store what can't be read back
    CHECK(startsWith(secretProtect("zzz"), "plain:"));
    // other PC / account -> unreadable, not a crash
    CHECK_EQ(c.secretGet("client_secret"), "");
    setSecretBackend(SecretBackend());
}

TEST(config_excluded_and_reset) {
    TempDir td;
    Config c(td.file("config.json"));
    c.toggleExcluded("channels_excluded", "10", "5", false);
    c.toggleExcluded("channels_excluded", "10", "6", false);
    CHECK_EQ(c.excluded("channels_excluded", "10").size(), (size_t)2);
    c.toggleExcluded("channels_excluded", "10", "5", true);
    CHECK_EQ(c.excluded("channels_excluded", "10").size(), (size_t)1);
    Config again(td.file("config.json"));
    CHECK(again.excluded("channels_excluded", "10").count("6") == 1);
    c.set("options.dry_run", Json(true));
    c.set("client_id", Json("42"));
    CHECK(c.reset());
    CHECK(!c.flag("options.dry_run"));
    // logins/servers kept
    CHECK_EQ(c.str("client_id"), "42");
}
