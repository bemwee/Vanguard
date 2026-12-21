#include "t.h"
#include "testutil.h"
#include "../src/core/oauth.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using namespace vg;

TEST(oauth_authorize_url) {
    std::string u = authorizeUrl("123", "http://localhost:8765/callback", "st4te");
    CHECK(startsWith(u, "https://discord.com/oauth2/authorize?"));
    CHECK(contains(u, "client_id=123"));
    CHECK(contains(u, "scope=identify+guilds.join") || contains(u, "scope=identify%20guilds.join"));
    CHECK(contains(u, "redirect_uri=http%3A%2F%2Flocalhost%3A8765%2Fcallback"));
    CHECK(contains(u, "state=st4te"));
    CHECK(!contains(authorizeUrl("1", "x"), "state="));
}

TEST(oauth_csv_line) {
    auto f = parseCsvLine("1,\"a,b\",\"say \"\"hi\"\"\",");
    CHECK_EQ(f.size(), (size_t)4);
    CHECK_EQ(f[1], "a,b");
    CHECK_EQ(f[2], "say \"hi\"");
    CHECK_EQ(f[3], "");
}

TEST(tokenstore_save_load_and_flags) {
    TempDir td;
    {
        TokenStore s(td.file("logins.json"));
        s.put("100", "acc", "ref", 3600, "alice");
        s.put("200", "acc2");
        CHECK_EQ(s.count(), (size_t)2);
        CHECK(s.usable("100"));
        s.markInvalid("200");
        CHECK_EQ(s.count(), (size_t)1);
        CHECK(!s.usable("200"));
        s.put("100", "acc-new", "", 0, "");
        Login l;
        CHECK(s.get("100", l));
        CHECK_EQ(l.username, "alice");
        CHECK_EQ(l.accessToken, "acc-new");
    }
    TokenStore again(td.file("logins.json"));
    Login l;
    CHECK(again.get("100", l));
    CHECK_EQ(l.accessToken, "acc-new");
    CHECK(!again.usable("200"));
    std::string raw;
    readFile(td.file("logins.json"), raw);
    Json outer = Json::parse(raw);
    CHECK_EQ(outer["v"].asInt(), 1);
    CHECK(startsWith(outer["data"].asStr(), "plain:"));
    again.remove("100");
    CHECK_EQ(TokenStore(td.file("logins.json")).ids().size(), (size_t)1);
}

TEST(tokenstore_reads_js_format_and_bad_file) {
    TempDir td;
    // what the JS/Python versions write: {"v":1,"data":"plain:<base64 of json>"}
    std::string inner =
        R"({"42":{"access_token":"a","refresh_token":"r","expires_at":0,"username":"u","saved_at":1,"invalid":false}})";
    writeFile(td.file("logins.json"), "{\"v\":1,\"data\":\"plain:" + base64Encode(inner) + "\"}");
    TokenStore s(td.file("logins.json"));
    Login l;
    CHECK(s.get("42", l));
    CHECK_EQ(l.refreshToken, "r");
    writeFile(td.file("bad.json"), "not json at all");
    TokenStore b(td.file("bad.json"));
    CHECK_EQ(b.count(), (size_t)0);
    CHECK(fileExists(td.file("bad.json.bad")));
}

TEST(tokenstore_import_formats) {
    TempDir td;
    TokenStore s(td.file("l.json"));
    CHECK_EQ(s.importText(
                 "user_id,access_token,refresh_token\n111,aaa,rrr\r\n222,bbb\nxyz,skip,me\n\"333\", ccc ,\n"),
             3);
    CHECK(s.usable("111") && s.usable("222") && s.usable("333"));
    CHECK_EQ(
        s.importText(
            R"({"444":{"access_token":"x","refresh_token":"y","expires_in":100,"username":"dan"},"abc":{"access_token":"q"}})"),
        1);
    CHECK_EQ(
        s.importText(R"([{"user_id":"555","access_token":"k"},{"id":"666","access_token":"m"},{"id":"7"}])"),
        2);
    CHECK_EQ(s.importText("garbage"), 0);
    CHECK_EQ(s.importText("\xEF\xBB\xBF"
                          "888,tok,ref"),
             1);
    // importing its own saved file works too
    TokenStore t(td.file("l2.json"));
    CHECK_EQ(t.importFile(td.file("l.json")), (int)s.ids().size());
}

TEST(oauth_exchange_verify_fresh) {
    fake::Discord d;
    d.mkUser("77", "bob");
    TempDir td;
    TokenStore store(td.file("l.json"));
    TestApi t(d);
    auto who = verifyCode(t.api, store, d.clientId, d.clientSecret, "http://x/callback", "code_77");
    CHECK_EQ(who.first, "77");
    CHECK_EQ(who.second, "bob");
    CHECK(store.usable("77"));
    bool threw = false;
    try {
        verifyCode(t.api, store, d.clientId, d.clientSecret, "http://x/callback", "bogus");
    } catch (const ApiError&) {
        threw = true;
    }
    CHECK(threw);
    // fresh when far from expiry: no refresh call
    int before = d.count("POST /oauth2/token");
    Login l;
    store.get("77", l);
    CHECK_EQ(freshToken(t.api, store, d.clientId, d.clientSecret, "77"), l.accessToken);
    CHECK_EQ(d.count("POST /oauth2/token"), before);
    // forced / nearly expired -> refreshed and saved
    std::string nt = freshToken(t.api, store, d.clientId, d.clientSecret, "77", true);
    CHECK(nt != l.accessToken);
    Login l2;
    store.get("77", l2);
    CHECK_EQ(l2.accessToken, nt);
    CHECK_EQ(l2.username, "bob");
    // expires in 100s < margin 300
    store.put("77", l2.accessToken, l2.refreshToken, 100, "bob");
    CHECK(freshToken(t.api, store, d.clientId, d.clientSecret, "77") != l2.accessToken);
    // refresh refused -> marked invalid, 50025
    store.put("77", "a", "dead-refresh", 10, "bob");
    try {
        freshToken(t.api, store, d.clientId, d.clientSecret, "77");
        CHECK(false);
    } catch (const ApiError& e) {
        CHECK_EQ(e.code, 50025);
    }
    CHECK(!store.usable("77"));
    try {
        freshToken(t.api, store, d.clientId, d.clientSecret, "nobody");
        CHECK(false);
    } catch (const ApiError& e) {
        CHECK_EQ(e.code, 50025);
    }
    // expired and no refresh token -> invalid (written the way the other versions save it)
    writeFile(
        td.file("old.json"),
        "{\"v\":1,\"data\":\"plain:" +
            base64Encode(
                R"({"88":{"access_token":"a","refresh_token":"","expires_at":1,"username":"","saved_at":1,"invalid":false}})") +
            "\"}");
    TokenStore old(td.file("old.json"));
    try {
        freshToken(t.api, old, d.clientId, d.clientSecret, "88");
        CHECK(false);
    } catch (const ApiError& e) {
        CHECK_EQ(e.code, 50025);
    }
    CHECK(!old.usable("88"));
}

TEST(callback_server_handle) {
    std::vector<std::string> events;
    CallbackServer srv(
        0, "S",
        [](const std::string& code) -> std::pair<std::string, std::string> {
            if (code == "bad")
                throw ApiError(400, 0, "invalid_grant", "/oauth2/token");
            if (code == "boom")
                throw std::runtime_error("kaboom");
            return {"5", "eve"};
        },
        [&](const std::string& k, const std::string& t) { events.push_back(k + ":" + t); });
    std::string html;
    CHECK_EQ(srv.handle("/", html), 200);
    CHECK(contains(html, "working"));
    CHECK_EQ(srv.handle("/callback?error=access_denied&state=S", html), 200);
    CHECK(contains(html, "Not verified"));
    CHECK_EQ(srv.handle("/callback?code=x&state=WRONG", html), 400);
    CHECK(contains(html, "doesn&#39;t match") || contains(html, "doesn't match"));
    CHECK_EQ(srv.handle("/callback?state=S", html), 400);
    CHECK(contains(html, "Nothing received"));
    CHECK_EQ(srv.handle("/callback?code=bad&state=S", html), 502);
    CHECK_EQ(srv.handle("/callback?code=boom&state=S", html), 500);
    CHECK_EQ(srv.handle("/callback/?code=ok%31&state=S", html), 200);
    CHECK(contains(html, "verified"));
    CHECK_EQ(events.size(), (size_t)3);
    CHECK_EQ(events.back(), "verified:eve verified");
    // the code is passed on, never printed
    CHECK_EQ(srv.handle("/callback?code=<script>&state=S", html), 200);
    CHECK(!contains(html, "<script>"));
}

static std::string httpGet(int port, const std::string& target) {
    int s = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)port);
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    if (::connect(s, (sockaddr*)&a, sizeof a) != 0) {
        ::close(s);
        return "CONNECT FAILED";
    }
    std::string req = "GET " + target + " HTTP/1.1\r\nHost: localhost\r\n\r\n";
    ::send(s, req.data(), req.size(), 0);
    std::string out;
    char buf[4096];
    for (;;) {
        ssize_t n = ::recv(s, buf, sizeof buf, 0);
        if (n <= 0)
            break;
        out.append(buf, (size_t)n);
    }
    ::close(s);
    return out;
}

TEST(callback_server_real_socket) {
    std::string got;
    CallbackServer srv(0, "ST", [&](const std::string& code) -> std::pair<std::string, std::string> {
        got = code;
        return {"9", "zed"};
    });
    std::string err;
    CHECK(srv.start(err));
    CHECK_EQ(err, "");
    CHECK(srv.running());
    CHECK(srv.port() > 0);
    std::string r = httpGet(srv.port(), "/callback?code=abc123&state=ST");
    CHECK(startsWith(r, "HTTP/1.1 200"));
    CHECK(contains(r, "You're verified") || contains(r, "You&#39;re verified"));
    CHECK_EQ(got, "abc123");
    CHECK(startsWith(httpGet(srv.port(), "/callback?code=1&state=nope"), "HTTP/1.1 400"));
    // a client that connects and says nothing must not block a real one
    int idle = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)srv.port());
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    CHECK(::connect(idle, (sockaddr*)&a, sizeof a) == 0);
    CHECK(startsWith(httpGet(srv.port(), "/"), "HTTP/1.1 200"));
    ::close(idle);
    // same port while busy -> a friendly error
    CallbackServer second(srv.port(), "x", nullptr);
    std::string err2;
    CHECK(!second.start(err2));
    CHECK(contains(err2, "already in use"));
    srv.stop();
    CHECK(!srv.running());
    CHECK(httpGet(srv.port(), "/") == "CONNECT FAILED");
    // stopping twice is fine
    srv.stop();
}
