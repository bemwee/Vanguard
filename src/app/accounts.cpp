#include "accounts.h"
#include <chrono>
#include "../core/crypto.h"
#include "../core/util.h"
#include "signin_ids.h"

namespace vg {

SignInIds builtInIds() {
    SignInIds i;
    i.discord = VG_DISCORD_SIGNIN_ID;
    i.google = VG_GOOGLE_SIGNIN_ID;
    i.googleSecret = VG_GOOGLE_SIGNIN_SECRET;
    return i;
}

static std::string nameOf(const std::string& who) {
    return who == "google" ? "Google" : "Discord";
}

// SHA-256 in the web-safe kind of base64 (RFC 7636)
static std::string challengeOf(const std::string& verifier) {
    std::string s = base64Encode(sha256(verifier)), out;
    for (char c : s)
        if (c != '=')
            out += c == '+' ? '-' : c == '/' ? '_' : c;
    return out;
}

// pictures come from these two places only
static bool pictureAllowed(const std::string& url) {
    if (startsWith(url, "https://cdn.discordapp.com/"))
        return true;
    if (!startsWith(url, "https://"))
        return false;
    std::string host = url.substr(8, url.find_first_of("/?#", 8) - 8);
    const std::string end = ".googleusercontent.com";
    return host.size() > end.size() && host.find('@') == std::string::npos &&
           host.compare(host.size() - end.size(), end.size(), end) == 0;
}

static std::string discordPicture(const Json& u) {
    std::string id = u["id"].text(), hash = u["avatar"].asStr();
    if (id.empty() || !allDigits(id))
        return "";
    for (char c : hash)
        if (!isalnum((unsigned char)c) && c != '_')
            return "";
    if (!hash.empty())
        return "https://cdn.discordapp.com/avatars/" + id + "/" + hash + ".png?size=128";
    return "https://cdn.discordapp.com/embed/avatars/" +
           std::to_string((std::strtoull(id.c_str(), nullptr, 10) >> 22) % 6) + ".png";
}

Accounts::Accounts(Net* net, const std::string& home, const SignInIds& ids)
    : net_(net), home_(home), ids_(ids) {
    load();
}

Accounts::~Accounts() {
    stop();
}

void Accounts::load() {
    std::string t;
    if (!readFile(pathJoin(home_, "account.json"), t))
        return;
    try {
        Json j = Json::parse(t);
        for (const char* k : {"discord", "google"})
            if (j[k].isObj() && !j[k]["name"].asStr().empty())
                who_[k] = j[k];
    } catch (...) {
        // a damaged file only means signing in again
    }
}

void Accounts::save() {
    std::string file = pathJoin(home_, "account.json");
    if (who_.size() == 0)
        removeFile(file);
    else
        writeFile(file, who_.dump());
}

Json Accounts::state() {
    std::lock_guard<std::mutex> l(mu_);
    // read-only: asking a Json for a missing entry would add it
    const Json& who = who_;
    return jobj({{"discord", who["discord"]},
                 {"google", who["google"]},
                 {"waiting", waiting_},
                 {"error", error_},
                 {"can", jobj({{"discord", !ids_.discord.empty()},
                               {"google", !ids_.google.empty() && !ids_.googleSecret.empty()}})}});
}

bool Accounts::signedIn() {
    std::lock_guard<std::mutex> l(mu_);
    return who_.size() > 0;
}

void Accounts::finish(const std::string& error) {
    {
        std::lock_guard<std::mutex> l(mu_);
        if (over_)
            return;
        over_ = true;
        waiting_.clear();
        error_ = error;
    }
    cv_.notify_all();
    if (changed)
        changed();
}

void Accounts::cancel() {
    finish("");
}

void Accounts::stop() {
    finish("");
    std::lock_guard<std::mutex> s(startMu_);
    if (watch_.joinable())
        watch_.join();
}

void Accounts::signIn(const std::string& who) {
    if (who != "discord" && who != "google")
        throw UserError("Unknown login.");
    if (!state()["can"][who].asBool())
        throw UserError(nameOf(who) + " login isn't set up in this copy of Vanguard yet.");
    // a second click starts over
    stop();
    std::lock_guard<std::mutex> s(startMu_);
    Attempt a;
    a.who = who;
    a.verifier = randomHex(32);
    std::string state = randomHex(18);
    {
        std::lock_guard<std::mutex> l(mu_);
        over_ = false;
        error_.clear();
        waiting_ = who;
    }
    auto attempt = std::make_shared<Attempt>(a);
    auto used = std::make_shared<std::atomic<bool>>(false);
    server_.reset(new CallbackServer(
        ids_.port, state,
        [this, attempt, used](const std::string& code) -> std::pair<std::string, std::string> {
            struct Busy {
                std::atomic<int>& n;

                explicit Busy(std::atomic<int>& x) : n(x) { n++; }

                ~Busy() { n--; }
            } busy(busy_);

            if (used->exchange(true))
                throw UserError("This login was used already.");
            try {
                Json p = person(*attempt, code);
                {
                    std::lock_guard<std::mutex> l(mu_);
                    // cancelled in the meantime
                    if (over_)
                        throw UserError("The login was cancelled.");
                    who_[attempt->who] = p;
                    save();
                }
                finish("");
                return {p["id"].asStr(), p["name"].asStr()};
            } catch (const std::exception& e) {
                finish(e.what());
                throw;
            }
        },
        [this](const std::string& kind, const std::string&) {
            if (kind == "cancelled")
                finish("");
        }));
    server_->signIn = true;
    std::string err;
    if (!server_->start(err)) {
        server_.reset();
        finish("");
        throw UserError("The login couldn't start, because another program uses port " +
                        std::to_string(ids_.port) + ". Close it and try again.");
    }
    attempt->redirect = "http://127.0.0.1:" + std::to_string(server_->port()) + "/callback";
    std::vector<std::pair<std::string, std::string>> q = {
        {"client_id", who == "google" ? ids_.google : ids_.discord},
        {"response_type", "code"},
        {"redirect_uri", attempt->redirect},
        {"scope", who == "google" ? "openid profile" : "identify"},
        {"state", state},
        {"code_challenge", challengeOf(a.verifier)},
        {"code_challenge_method", "S256"}};
    if (who == "google")
        q.push_back({"prompt", "select_account"});
    std::string url = std::string(who == "google" ? "https://accounts.google.com/o/oauth2/v2/auth?"
                                                  : "https://discord.com/oauth2/authorize?") +
                      formEncode(q);
    // waits for the browser, then closes the listener
    watch_ = std::thread([this] {
        bool late;
        {
            std::unique_lock<std::mutex> l(mu_);
            late = !cv_.wait_for(l, std::chrono::milliseconds((long long)(waitSeconds * 1000)),
                                 [this] { return over_; });
        }
        if (late)
            finish("Nothing came back from the browser. Please try again.");
        server_->stop();
        // cancelled while Discord or Google was still answering
        while (busy_ > 0)
            sleepMs(20);
        server_.reset();
    });
    if (!openUrl || !openUrl(url)) {
        finish("");
        throw UserError("I couldn't open your browser.");
    }
    if (changed)
        changed();
}

HttpResponse Accounts::ask(const std::string& method, const std::string& url, const std::string& bearer,
                           const std::string& form) {
    HttpRequest r;
    r.method = method;
    r.url = url;
    r.body = form;
    r.timeoutMs = 8000;
    r.headers = {{"User-Agent", "Vanguard"}};
    if (!bearer.empty())
        r.headers.push_back({"Authorization", "Bearer " + bearer});
    if (!form.empty())
        r.headers.push_back({"Content-Type", "application/x-www-form-urlencoded"});
    return net_->http(r);
}

Json Accounts::person(const Attempt& a, const std::string& code) {
    const bool google = a.who == "google";
    const std::string name = nameOf(a.who);
    std::vector<std::pair<std::string, std::string>> f = {{"client_id", google ? ids_.google : ids_.discord},
                                                          {"grant_type", "authorization_code"},
                                                          {"code", code},
                                                          {"redirect_uri", a.redirect},
                                                          {"code_verifier", a.verifier}};
    if (google)
        f.push_back({"client_secret", ids_.googleSecret});
    auto parse = [&](const HttpResponse& r) {
        if (r.status == 0)
            throw UserError("I couldn't reach " + name + ". Check your internet and try again.");
        try {
            if (r.status == 200)
                return Json::parse(r.body);
        } catch (...) {
        }
        throw UserError(name + " refused the login. Please try again.");
    };
    Json tok = parse(ask(
        "POST", google ? "https://oauth2.googleapis.com/token" : "https://discord.com/api/v10/oauth2/token",
        "", formEncode(f)));
    std::string access = tok["access_token"].asStr();
    if (access.empty())
        throw UserError(name + " refused the login. Please try again.");
    Json u = parse(ask(
        "GET",
        google ? "https://openidconnect.googleapis.com/v1/userinfo" : "https://discord.com/api/v10/users/@me",
        access));
    Json p = Json::object();
    p["id"] = google ? u["sub"].text() : u["id"].text();
    p["handle"] = google ? std::string() : u["username"].asStr();
    std::string shown = google ? u["name"].asStr() : u["global_name"].asStr();
    p["name"] = !shown.empty() ? shown : google ? "Google user" : u["username"].asStr();
    p["at"] = (long long)nowSec();
    std::string pic = google ? u["picture"].asStr() : discordPicture(u);
    p["picture"] = "";
    if (pictureAllowed(pic)) {
        HttpResponse r = ask("GET", pic, "");
        // no picture is not a reason to refuse somebody; the window shows a letter instead
        if (r.status == 200 && !r.body.empty() && r.body.size() < 4000000) {
            std::string file = "account_" + a.who + ".img";
            if (writeFile(pathJoin(home_, file), r.body))
                p["picture"] = file;
        }
    }
    // the name and the picture are all Vanguard needs: give the login back
    if (google)
        ask("POST", "https://oauth2.googleapis.com/revoke", "", formEncode({{"token", access}}));
    else
        ask("POST", "https://discord.com/api/v10/oauth2/token/revoke", "",
            formEncode(
                {{"client_id", ids_.discord}, {"token", access}, {"token_type_hint", "access_token"}}));
    if (p["id"].asStr().empty() || p["name"].asStr().empty())
        throw UserError(name + " didn't say who you are. Please try again.");
    return p;
}

void Accounts::signOut(const std::string& who) {
    {
        std::lock_guard<std::mutex> l(mu_);
        Json rest = Json::object();
        for (const std::string& k : who_.keys())
            if (k != who)
                rest[k] = who_[k];
        if (rest.size() == who_.size())
            return;
        who_ = rest;
        save();
        removeFile(pathJoin(home_, "account_" + who + ".img"));
    }
    if (changed)
        changed();
}

}  // namespace vg
