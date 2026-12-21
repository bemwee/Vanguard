#include "t.h"
#include "testutil.h"
using namespace vg;

TEST(api_basic_calls) {
    fake::Discord d;
    d.addGuild("10", "Home");
    d.addChannel("10", "20", "general");
    d.addMember("10", "1", "alice");
    TestApi t(d);
    CHECK_EQ(t.api.me()["username"].asStr(), "RestoreBot");
    CHECK_EQ(t.api.myGuilds().size(), (size_t)1);
    CHECK_EQ(t.api.guild("10")["name"].asStr(), "Home");
    CHECK_EQ(t.api.channels("10").size(), (size_t)1);
    CHECK_EQ(t.api.roles("10").size(), (size_t)1);
    CHECK_EQ(t.api.members("10").size(), (size_t)1);
}

TEST(api_friendly_errors) {
    fake::Discord d;
    TestApi t(d);
    try {
        t.api.guild("999");
        CHECK(false);
    } catch (const ApiError& e) {
        CHECK_EQ(e.status, 404);
        CHECK_EQ(e.code, 10004);
        CHECK(contains(e.what(), "doesn't know that server"));
    }
    Api bad(&d, "wrong");
    bad.sleeper = [](double) {
    };
    try {
        bad.me();
        CHECK(false);
    } catch (const ApiError& e) {
        CHECK_EQ(e.status, 401);
        CHECK(contains(e.what(), "token"));
    }
    CHECK(contains(ApiError::friendlyFor(403, 50013, ""), "Missing permissions"));
    CHECK(contains(ApiError::friendlyFor(500, 0, ""), "HTTP 500"));
}

TEST(api_retries_429_and_500) {
    fake::Discord d;
    TestApi t(d);
    d.force429 = 2;
    CHECK_EQ(t.api.me()["id"].asStr(), "900");
    CHECK(t.slept >= 1.0);
    d.force500 = 2;
    CHECK_EQ(t.api.me()["id"].asStr(), "900");
    d.force500 = 10;
    try {
        t.api.me();
        CHECK(false);
    } catch (const ApiError& e) {
        CHECK_EQ(e.status, 500);
    }
    d.force500 = 0;
    d.force429 = 100;
    try {
        t.api.me();
        CHECK(false);
    } catch (const ApiError& e) {
        CHECK_EQ(e.status, 429);
    }
}

TEST(api_cancel) {
    fake::Discord d;
    TestApi t(d);
    Flag f;
    t.api.cancel = &f;
    d.force429 = 3;
    f.set();
    bool cancelled = false;
    try {
        t.api.me();
    } catch (const Cancelled&) {
        cancelled = true;
    }
    CHECK(cancelled);
    f.clear();
    d.force429 = 0;
    CHECK_EQ(t.api.me()["id"].asStr(), "900");
}

TEST(api_member_paging) {
    fake::Discord d;
    d.addGuild("10", "Big");
    for (int i = 1; i <= 2300; i++)
        d.addMember("10", std::to_string(100000 + i), "u" + std::to_string(i));
    TestApi t(d);
    size_t last = 0;
    auto m = t.api.members("10", [&](size_t n) { last = n; });
    CHECK_EQ(m.size(), (size_t)2300);
    CHECK_EQ(last, (size_t)2300);
    CHECK_EQ(d.count("GET /guilds/10/members"), 3);
}

TEST(api_oauth_and_form) {
    fake::Discord d;
    d.mkUser("77", "bob");
    d.addLogin("77", "acc1", "ref1");
    TestApi t(d);
    Json tok = t.api.oauthToken(d.clientId, d.clientSecret,
                                {{"grant_type", "refresh_token"}, {"refresh_token", "ref1"}});
    CHECK(startsWith(tok["access_token"].asStr(), "acc_"));
    try {
        t.api.oauthToken(d.clientId, "nope", {{"grant_type", "refresh_token"}, {"refresh_token", "x"}});
        CHECK(false);
    } catch (const ApiError& e) {
        CHECK_EQ(e.status, 401);
    }
    CHECK_EQ(t.api.userMe("acc1")["username"].asStr(), "bob");
}

TEST(api_audit_reason_header) {
    Headers h = reasonHeader("spam & bad words");
    CHECK_EQ(h.size(), (size_t)1);
    CHECK_EQ(h[0].first, "X-Audit-Log-Reason");
    CHECK(h[0].second.find(' ') == std::string::npos);
    CHECK(reasonHeader("").empty());
}
