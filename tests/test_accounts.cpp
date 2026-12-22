// "Continue with Discord / Google": a pretend browser follows the link, and pretend servers answer.
#include "t.h"
#include "ctlrig.h"
#include "../src/core/crypto.h"
using namespace vg;
using crig::httpGet;

namespace {
struct LoginNet : Net {
    std::mutex mu;
    std::vector<HttpRequest> log;
    std::string challenge, picture = "PICTURE";
    std::string googlePicture = "https://lh3.googleusercontent.com/a/me=s96-c";
    Json discordUser = jobj(
        {{"id", "80351110224678912"}, {"username", "bem"}, {"global_name", "Bem W"}, {"avatar", "a_1f2e"}});
    int tokenStatus = 200, slowMs = 0;

    static std::map<std::string, std::string> form(const std::string& body) {
        std::map<std::string, std::string> f;
        for (const std::string& x : split(body, '&')) {
            size_t e = x.find('=');
            f[urlDecode(x.substr(0, e))] = e == std::string::npos ? "" : urlDecode(x.substr(e + 1));
        }
        return f;
    }

    HttpResponse http(const HttpRequest& r) override {
        if (slowMs)
            sleepMs(slowMs);
        std::lock_guard<std::mutex> l(mu);
        log.push_back(r);
        HttpResponse o;
        o.status = 200;
        bool token = r.url == "https://discord.com/api/v10/oauth2/token" ||
                     r.url == "https://oauth2.googleapis.com/token";
        if (token) {
            auto f = form(r.body);
            std::string c = base64Encode(sha256(f["code_verifier"]));
            for (char& ch : c)
                ch = ch == '+' ? '-' : ch == '/' ? '_' : ch;
            while (!c.empty() && c.back() == '=')
                c.pop_back();
            o.status = tokenStatus;
            if (c != challenge || f["code"] != "good" || f["grant_type"] != "authorization_code")
                o.status = 400;
            o.body = o.status == 200 ? "{\"access_token\":\"TOKEN\"}" : "{\"error\":\"invalid_grant\"}";
        } else if (r.url == "https://discord.com/api/v10/users/@me")
            o.body = discordUser.dump();
        else if (r.url == "https://openidconnect.googleapis.com/v1/userinfo")
            o.body = jobj({{"sub", "1234"}, {"name", "Bem Google"}, {"picture", googlePicture}}).dump();
        else if (contains(r.url, "revoke"))
            o.body = "{}";
        else
            o.body = picture;
        return o;
    }

    std::unique_ptr<WebSocket> openSocket(const std::string&, std::string&) override { return nullptr; }

    const HttpRequest* find(const std::string& url) {
        for (const HttpRequest& r : log)
            if (contains(r.url, url))
                return &r;
        return nullptr;
    }
};

struct SignInRig {
    TempDir td;
    LoginNet net;
    SignInIds ids;
    std::unique_ptr<Accounts> a;
    std::map<std::string, std::string> asked;
    std::string url;

    SignInRig() {
        ids.discord = "111";
        ids.google = "222.apps.googleusercontent.com";
        ids.googleSecret = "not-a-real-one";
        ids.port = 0;
        open();
    }

    void open() {
        a.reset();
        a.reset(new Accounts(&net, td.path, ids));
        a->openUrl = [this](const std::string& u) {
            url = u;
            asked = LoginNet::form(u.substr(u.find('?') + 1));
            net.challenge = asked["code_challenge"];
            return true;
        };
    }

    int port() {
        return std::atoi(asked["redirect_uri"].substr(std::string("http://127.0.0.1:").size()).c_str());
    }

    std::string back(const std::string& query) { return httpGet(port(), "/callback?" + query); }

    bool done() {
        for (int i = 0; i < 300 && !a->state()["waiting"].asStr().empty(); i++)
            sleepMs(10);
        return a->state()["waiting"].asStr().empty();
    }
};
}  // namespace

TEST(account_discord_login_shows_name_and_picture) {
    SignInRig l;
    CHECK(!l.a->signedIn());
    l.a->signIn("discord");
    CHECK_EQ(l.a->state()["waiting"].asStr(), "discord");
    CHECK(startsWith(l.url, "https://discord.com/oauth2/authorize?"));
    CHECK_EQ(l.asked["scope"], "identify");
    CHECK_EQ(l.asked["client_id"], "111");
    CHECK_EQ(l.asked["code_challenge_method"], "S256");
    CHECK(startsWith(l.asked["redirect_uri"], "http://127.0.0.1:"));
    CHECK(contains(l.back("code=good&state=" + l.asked["state"]), "signed in"));
    CHECK(l.done());
    Json p = l.a->state()["discord"];
    CHECK_EQ(p["name"].asStr(), "Bem W");
    CHECK_EQ(p["handle"].asStr(), "bem");
    CHECK(l.net.find("/avatars/80351110224678912/a_1f2e.png") != nullptr);
    std::string pic, saved;
    CHECK(readFile(pathJoin(l.td.path, p["picture"].asStr()), pic));
    CHECK_EQ(pic, "PICTURE");
    // the login itself is given back and never written down
    const HttpRequest* rv = l.net.find("/oauth2/token/revoke");
    CHECK(rv != nullptr && contains(rv->body, "TOKEN"));
    CHECK(readFile(l.td.file("account.json"), saved));
    CHECK(!contains(saved, "TOKEN"));
    // still there after a restart
    l.open();
    CHECK_EQ(l.a->state()["discord"]["name"].asStr(), "Bem W");
    // signing out removes everything
    l.a->signOut("discord");
    CHECK(!l.a->signedIn());
    CHECK(!readFile(l.td.file("account.json"), saved));
    CHECK(!readFile(l.td.file("account_discord.img"), saved));
}

TEST(account_google_login_next_to_discord) {
    SignInRig l;
    l.a->signIn("google");
    CHECK(startsWith(l.url, "https://accounts.google.com/o/oauth2/v2/auth?"));
    // no e-mail address is asked for
    CHECK_EQ(l.asked["scope"], "openid profile");
    l.back("code=good&state=" + l.asked["state"]);
    CHECK(l.done());
    CHECK_EQ(l.a->state()["google"]["name"].asStr(), "Bem Google");
    CHECK(contains(l.net.find("oauth2.googleapis.com/token")->body, "client_secret=not-a-real-one"));
    CHECK(l.net.find("oauth2.googleapis.com/revoke") != nullptr);
    l.a->signIn("discord");
    l.back("code=good&state=" + l.asked["state"]);
    CHECK(l.done());
    l.a->signOut("discord");
    CHECK(l.a->state()["google"].isObj());
}

TEST(account_wrong_answers_change_nothing) {
    SignInRig l;
    l.a->signIn("discord");
    // somebody else's link
    CHECK(contains(l.back("code=good&state=wrong"), "400"));
    CHECK_EQ(l.a->state()["waiting"].asStr(), "discord");
    // refused by Discord
    CHECK(contains(l.back("code=bad&state=" + l.asked["state"]), "500"));
    CHECK(l.done());
    CHECK(contains(l.a->state()["error"].asStr(), "Discord refused"));
    CHECK(!l.a->signedIn());
    // pressed "cancel" on Discord's page
    l.a->signIn("discord");
    CHECK_EQ(l.a->state()["error"].asStr(), "");
    CHECK(contains(l.back("error=access_denied&state=" + l.asked["state"]), "Not signed in"));
    CHECK(l.done());
    CHECK_EQ(l.a->state()["error"].asStr(), "");
    // nobody comes back
    l.a->waitSeconds = 0.05;
    l.a->signIn("google");
    CHECK(l.done());
    CHECK(contains(l.a->state()["error"].asStr(), "Nothing came back"));
    // started twice: only the second link counts
    l.a->waitSeconds = 30;
    l.a->signIn("google");
    std::string first = l.asked["state"];
    l.a->signIn("discord");
    CHECK(first != l.asked["state"]);
    CHECK(contains(l.back("code=good&state=" + first), "400"));
    l.a->cancel();
    CHECK(l.done());
    CHECK(!l.a->signedIn());
}

TEST(account_cancel_and_close_while_discord_answers) {
    SignInRig l;
    l.net.slowMs = 150;
    l.a->signIn("discord");
    std::string q = "code=good&state=" + l.asked["state"];
    std::thread browser([&] { l.back(q); });
    sleepMs(100);
    l.a->cancel();
    l.a.reset();
    browser.join();
    l.open();
    CHECK(!l.a->signedIn());
}

TEST(account_pictures_only_from_discord_and_google) {
    SignInRig l;
    l.net.googlePicture = "https://evil.example/x.googleusercontent.com";
    l.a->signIn("google");
    l.back("code=good&state=" + l.asked["state"]);
    CHECK(l.done());
    CHECK_EQ(l.a->state()["google"]["picture"].asStr(), "");
    CHECK(l.net.find("evil.example") == nullptr);
    // a user without a picture gets Discord's own one
    l.net.discordUser["avatar"] = Json();
    l.net.discordUser["global_name"] = Json();
    l.a->signIn("discord");
    l.back("code=good&state=" + l.asked["state"]);
    CHECK(l.done());
    CHECK(l.net.find("/embed/avatars/") != nullptr);
    CHECK_EQ(l.a->state()["discord"]["name"].asStr(), "bem");
}

TEST(account_without_ids_says_so) {
    SignInRig l;
    l.ids = SignInIds();
    l.open();
    CHECK(!l.a->state()["can"]["discord"].asBool());
    try {
        l.a->signIn("discord");
        CHECK(false);
    } catch (const UserError& e) {
        CHECK(contains(e.what(), "isn't set up"));
    }
    CHECK_EQ(l.url, "");
}

TEST(account_question_at_start_can_be_switched_off) {
    crig::Rig r(false, false);
    r.opt.askSignIn = true;
    r.boot();
    CHECK(r.st()["account"]["ask"].asBool());
    r.call("app.setCfg", jobj({{"key", "options.ask_signin"}, {"value", false}}));
    CHECK(!r.st()["account"]["ask"].asBool());
}
