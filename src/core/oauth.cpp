#include "oauth.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace vg {

std::string authorizeUrl(const std::string& clientId, const std::string& redirectUri,
                         const std::string& state) {
    std::vector<std::pair<std::string, std::string>> q = {{"client_id", clientId},
                                                          {"response_type", "code"},
                                                          {"redirect_uri", redirectUri},
                                                          {"scope", kScopes},
                                                          {"prompt", "consent"}};
    if (!state.empty())
        q.push_back({"state", state});
    return "https://discord.com/oauth2/authorize?" + formEncode(q);
}

std::vector<std::string> parseCsvLine(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    bool q = false;
    for (size_t i = 0; i < line.size(); i++) {
        char c = line[i];
        if (q) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    cur += '"';
                    i++;
                } else
                    q = false;
            } else
                cur += c;
        } else if (c == '"')
            q = true;
        else if (c == ',') {
            out.push_back(cur);
            cur.clear();
        } else
            cur += c;
    }
    out.push_back(cur);
    return out;
}

// TokenStore
TokenStore::TokenStore(const std::string& file) : path(file) {
    load();
}

void TokenStore::load() {
    t_.clear();
    std::string text;
    if (!fileExists(path) || !readFile(path, text))
        return;
    std::string err;
    Json outer = Json::parse(text, &err);
    Json data;
    bool ok = err.empty();
    if (ok) {
        if (outer.isObj() && outer.has("data") && outer["data"].isStr()) {
            std::string plain = secretUnprotect(outer["data"].asStr());
            data = Json::parse(plain, &err);
            ok = err.empty();
        } else
            data = outer;
    }
    if (!ok || !data.isObj()) {
        if (!ok)
            renameFile(path, path + ".bad");
        return;
    }
    for (size_t i = 0; i < data.keys().size(); i++) {
        const Json& r = data.values()[i];
        if (!r.isObj() || r["access_token"].asStr().empty())
            continue;
        Login l;
        l.accessToken = r["access_token"].asStr();
        l.refreshToken = r["refresh_token"].asStr();
        l.username = r["username"].asStr();
        l.expiresAt = r["expires_at"].asNum();
        l.savedAt = r["saved_at"].asNum();
        l.invalid = r["invalid"].asBool();
        t_[data.keys()[i]] = l;
    }
}

void TokenStore::saveLocked() {
    Json d = Json::object();
    for (const auto& kv : t_) {
        Json r = Json::object();
        r["access_token"] = kv.second.accessToken;
        r["refresh_token"] = kv.second.refreshToken;
        r["expires_at"] = kv.second.expiresAt;
        r["username"] = kv.second.username;
        r["saved_at"] = kv.second.savedAt;
        r["invalid"] = kv.second.invalid;
        d[kv.first] = r;
    }
    Json outer = Json::object();
    outer["v"] = 1;
    outer["data"] = secretProtect(d.dump());
    atomicWrite(path, outer.dump());
}

void TokenStore::put(const std::string& uid, const std::string& access, const std::string& refresh,
                     double expiresIn, const std::string& username) {
    std::lock_guard<std::mutex> l(mu_);
    Login& r = t_[uid];
    std::string keepName = r.username;
    r.accessToken = access;
    r.refreshToken = refresh;
    r.expiresAt = expiresIn > 0 ? nowSec() + expiresIn : 0;
    r.username = !username.empty() ? username : keepName;
    r.savedAt = nowSec();
    r.invalid = false;
    saveLocked();
}

bool TokenStore::get(const std::string& uid, Login& out) const {
    std::lock_guard<std::mutex> l(mu_);
    auto it = t_.find(uid);
    if (it == t_.end())
        return false;
    out = it->second;
    return true;
}

bool TokenStore::usable(const std::string& uid) const {
    Login l;
    return get(uid, l) && !l.invalid;
}

void TokenStore::markInvalid(const std::string& uid) {
    std::lock_guard<std::mutex> l(mu_);
    auto it = t_.find(uid);
    if (it == t_.end())
        return;
    it->second.invalid = true;
    saveLocked();
}

void TokenStore::remove(const std::string& uid) {
    std::lock_guard<std::mutex> l(mu_);
    if (t_.erase(uid))
        saveLocked();
}

std::vector<std::string> TokenStore::ids() const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<std::string> o;
    for (const auto& kv : t_)
        o.push_back(kv.first);
    return o;
}

size_t TokenStore::count() const {
    std::lock_guard<std::mutex> l(mu_);
    size_t n = 0;
    for (const auto& kv : t_)
        if (!kv.second.invalid)
            n++;
    return n;
}

int TokenStore::importText(const std::string& textIn) {
    std::string text = textIn;
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF)
        text = text.substr(3);

    struct Row {
        std::string uid, at, rt;
        double exp;
        std::string name;
    };

    std::vector<Row> rows;
    std::string err;
    Json parsed = Json::parse(text, &err);
    if (err.empty()) {
        Json data = parsed;
        if (data.isObj() && data["data"].isStr()) {
            std::string plain = secretUnprotect(data["data"].asStr());
            std::string e2;
            data = Json::parse(plain.empty() ? "{}" : plain, &e2);
            if (!e2.empty())
                data = Json::object();
        }
        auto expOf = [](const Json& r) {
            double e = r["expires_in"].asNum();
            if (e > 0)
                return e;
            return std::max(0.0, r["expires_at"].asNum() - nowSec());
        };
        if (data.isObj()) {
            for (size_t i = 0; i < data.keys().size(); i++) {
                const Json& r = data.values()[i];
                if (!r.isObj())
                    continue;
                rows.push_back({data.keys()[i], r["access_token"].asStr(), r["refresh_token"].asStr(),
                                expOf(r), r["username"].asStr()});
            }
        } else if (data.isArr()) {
            for (const auto& r : data.arr()) {
                if (!r.isObj())
                    continue;
                std::string id = r.has("user_id") ? r["user_id"].text() : r["id"].text();
                rows.push_back({id, r["access_token"].asStr(), r["refresh_token"].asStr(), expOf(r),
                                r["username"].asStr()});
            }
        }
    } else {
        for (std::string line : split(text, '\n')) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            auto f = parseCsvLine(line);
            if (f.size() >= 2 && allDigits(trim(f[0])))
                rows.push_back({trim(f[0]), trim(f[1]), f.size() > 2 ? trim(f[2]) : "", 0, ""});
        }
    }
    int added = 0;
    for (const auto& r : rows) {
        if (!r.uid.empty() && !r.at.empty() && allDigits(r.uid)) {
            put(r.uid, r.at, r.rt, r.exp, r.name);
            added++;
        }
    }
    return added;
}

int TokenStore::importFile(const std::string& file) {
    std::string t;
    if (!readFile(file, t))
        throw UserError("Could not read " + file);
    return importText(t);
}

// Token use
Json exchangeCode(Api& api, const std::string& clientId, const std::string& secret,
                  const std::string& redirect, const std::string& code) {
    Json tok = api.oauthToken(
        clientId, secret, {{"grant_type", "authorization_code"}, {"code", code}, {"redirect_uri", redirect}});
    if (!tok.isObj() || tok["access_token"].asStr().empty())
        throw ApiError(400, 0, "Discord didn't return a login token.", "/oauth2/token");
    if (!contains(tok["scope"].asStr(), "guilds.join"))
        throw ApiError(400, 0,
                       "The login is missing the 'guilds.join' permission - use the link made by this app.",
                       "/oauth2/token");
    return tok;
}

std::pair<std::string, std::string> verifyCode(Api& api, TokenStore& store, const std::string& clientId,
                                               const std::string& secret, const std::string& redirect,
                                               const std::string& code) {
    Json tok = exchangeCode(api, clientId, secret, redirect, code);
    Json user = api.userMe(tok["access_token"].asStr());
    std::string uid = user["id"].text();
    std::string name = user["global_name"].asStr();
    if (name.empty())
        name = user["username"].asStr();
    if (uid.empty())
        throw ApiError(400, 0, "Discord didn't say who logged in.", "/users/@me");
    store.put(uid, tok["access_token"].asStr(), tok["refresh_token"].asStr(), tok["expires_in"].asNum(),
              name);
    return {uid, name};
}

std::string freshToken(Api& api, TokenStore& store, const std::string& clientId, const std::string& secret,
                       const std::string& uid, bool force, double margin) {
    Login rec;
    if (!store.get(uid, rec) || rec.invalid)
        throw ApiError(401, 50025, "no usable login saved", "");
    double exp = rec.expiresAt;
    if (!force && (exp == 0 || exp - nowSec() > margin))
        return rec.accessToken;
    if (rec.refreshToken.empty()) {
        if (exp > 0 && exp < nowSec()) {
            store.markInvalid(uid);
            throw ApiError(401, 50025, "login expired and can't be refreshed", "");
        }
        return rec.accessToken;
    }
    Json tok;
    try {
        tok = api.oauthToken(clientId, secret,
                             {{"grant_type", "refresh_token"}, {"refresh_token", rec.refreshToken}});
    } catch (const ApiError& e) {
        if (e.status == 400 || e.status == 401) {
            store.markInvalid(uid);
            throw ApiError(401, 50025, "refresh refused", "");
        }
        throw;
    }
    if (tok["access_token"].asStr().empty()) {
        store.markInvalid(uid);
        throw ApiError(401, 50025, "refresh gave no token", "");
    }
    store.put(uid, tok["access_token"].asStr(),
              tok["refresh_token"].asStr().empty() ? rec.refreshToken : tok["refresh_token"].asStr(),
              tok["expires_in"].asNum(), rec.username);
    return tok["access_token"].asStr();
}

// The catching page
static std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        switch (c) {
            case '&':
                o += "&amp;";
                break;
            case '<':
                o += "&lt;";
                break;
            case '>':
                o += "&gt;";
                break;
            case '"':
                o += "&quot;";
                break;
            case '\'':
                o += "&#39;";
                break;
            default:
                o += c;
        }
    }
    return o;
}

static std::string page(const std::string& title, const std::string& body, bool ok) {
    return "<!doctype html><meta charset=utf-8><meta name=viewport content=\"width=device-width,initial-scale=1\"><title>" +
           esc(title) +
           "</title><style>body{background:#0b0608;color:#f4ecee;font-family:Segoe UI,system-ui,sans-serif;display:flex;min-height:100vh;align-items:center;justify-content:center;margin:0}"
           ".c{background:#150c0f;border:1px solid #3a1c22;border-radius:16px;padding:36px 44px;max-width:440px;text-align:center}"
           "h1{font-size:20px;margin:0 0 10px}p{color:#a8969c;margin:0;line-height:1.5}.ok{color:#4ccf8a}.no{color:#e8394d}</style>"
           "<div class=c><h1 class=" +
           std::string(ok ? "ok" : "no") + ">" + esc(title) + "</h1><p>" + esc(body) + "</p></div>";
}

CallbackServer::CallbackServer(int port, std::string state, OnCode onCode, OnEvent onEvent, std::string host)
    : port_(port),
      state_(std::move(state)),
      host_(std::move(host)),
      onCode_(std::move(onCode)),
      onEvent_(std::move(onEvent)) {}

CallbackServer::~CallbackServer() {
    stop();
}

int CallbackServer::handle(const std::string& target, std::string& html) {
    std::string path = target, query;
    size_t q = target.find('?');
    if (q != std::string::npos) {
        path = target.substr(0, q);
        query = target.substr(q + 1);
    }
    auto ev = [&](const std::string& k, const std::string& t) {
        if (onEvent_) {
            try {
                onEvent_(k, t);
            } catch (...) {
            }
        }
    };
    if (path != "/callback" && path != "/callback/") {
        html = page("Vanguard", "This address is working. Use the verify link you were given.", true);
        return 200;
    }
    std::map<std::string, std::string> p;
    for (const auto& part : split(query, '&')) {
        if (part.empty())
            continue;
        size_t e = part.find('=');
        p[urlDecode(part.substr(0, e))] = e == std::string::npos ? "" : urlDecode(part.substr(e + 1));
    }
    if (p.count("error")) {
        if (signIn) {
            ev("cancelled", "");
            html =
                page("Not signed in", "You cancelled, so nothing was saved. You can close this page.", false);
        } else
            html = page("Not verified", "You cancelled, so nothing was saved. You can try the link again.",
                        false);
        return 200;
    }
    if (!state_.empty() && p["state"] != state_) {
        html = page("Link not valid",
                    signIn ? "This link doesn't match. Start the login from Vanguard again."
                           : "This link doesn't match. Ask for a fresh verify link.",
                    false);
        return 400;
    }
    std::string code = p["code"];
    if (code.empty()) {
        html = page("Nothing received", "There was no code in the answer. Please try again.", false);
        return 400;
    }
    std::pair<std::string, std::string> who;
    try {
        who = onCode_(code);
    } catch (const ApiError& e) {
        ev("error", e.what());
        html = page("Couldn't verify", "Discord refused the login. Please try again in a minute.", false);
        return 502;
    } catch (const std::exception& e) {
        ev("error", e.what());
        html = page("Something went wrong",
                    signIn ? "Go back to Vanguard and try again." : "Please try again in a minute.", false);
        return 500;
    }
    if (signIn) {
        html = page("You're signed in", "You can close this page and go back to Vanguard.", true);
        return 200;
    }
    ev("verified", (who.second.empty() ? who.first : who.second) + " verified");
    html = page("You're verified", "Thanks! You can close this page now.", true);
    return 200;
}

// Sockets
#ifdef _WIN32
typedef SOCKET sock_t;
static const sock_t kBad = INVALID_SOCKET;

static void closeSock(sock_t s) {
    closesocket(s);
}
#else
typedef int sock_t;
static const sock_t kBad = -1;

static void closeSock(sock_t s) {
    ::close(s);
}
#endif

static std::mutex g_connMu;
static std::condition_variable g_connCv;
static std::atomic<int> g_active{0};

bool CallbackServer::start(std::string& error) {
    if (running_.load())
        return true;
#ifdef _WIN32
    static std::once_flag once;
    static bool wsaOk = false;
    std::call_once(once, [] {
        WSADATA d;
        wsaOk = WSAStartup(MAKEWORD(2, 2), &d) == 0;
    });
    if (!wsaOk) {
        error = "Windows networking could not start.";
        return false;
    }
#endif
    sock_t s = ::socket(AF_INET, SOCK_STREAM, 0);
    if (s == kBad) {
        error = "Could not open a network socket.";
        return false;
    }
#ifdef _WIN32
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&one, sizeof one);
#else
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#endif
    sockaddr_in a;
    std::memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)port_);
    if (inet_pton(AF_INET, host_.c_str(), &a.sin_addr) != 1) {
        closeSock(s);
        error = "Bad address: " + host_;
        return false;
    }
    if (::bind(s, (sockaddr*)&a, sizeof a) != 0) {
        closeSock(s);
        error =
            "Port " + std::to_string(port_) +
            " is already in use. Pick another port in Settings (for example 8766) and add it as a Redirect in the Developer Portal.";
        return false;
    }
    if (::listen(s, 16) != 0) {
        closeSock(s);
        error = "Could not listen on port " + std::to_string(port_) + ".";
        return false;
    }
    socklen_t len = sizeof a;
    if (::getsockname(s, (sockaddr*)&a, &len) == 0)
        port_ = ntohs(a.sin_port);
    sock_ = (intptr_t)s;
    stop_.store(false);
    running_.store(true);
    th_ = std::thread([this] { loop(); });
    return true;
}

void CallbackServer::loop() {
    sock_t ls = (sock_t)sock_;
    while (!stop_.load()) {
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(ls, &fds);
        timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 200000;
#ifdef _WIN32
        int r = ::select(0, &fds, nullptr, nullptr, &tv);
#else
        int r = ::select(ls + 1, &fds, nullptr, nullptr, &tv);
#endif
        if (r <= 0)
            continue;
        sock_t c = ::accept(ls, nullptr, nullptr);
        if (c == kBad)
            continue;
        g_active++;
        std::thread([this, c] {
            std::string req;
            char buf[2048];
            auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (req.size() < 16384 && req.find("\r\n\r\n") == std::string::npos &&
                   req.find("\n\n") == std::string::npos && std::chrono::steady_clock::now() < deadline &&
                   !stop_.load()) {
                fd_set f;
                FD_ZERO(&f);
                FD_SET(c, &f);
                timeval t;
                t.tv_sec = 0;
                t.tv_usec = 200000;
#ifdef _WIN32
                int rr = ::select(0, &f, nullptr, nullptr, &t);
#else
                int rr = ::select(c + 1, &f, nullptr, nullptr, &t);
#endif
                if (rr < 0)
                    break;
                if (rr == 0)
                    continue;
                int n = (int)::recv(c, buf, sizeof buf, 0);
                if (n <= 0)
                    break;
                req.append(buf, (size_t)n);
            }
            if (!req.empty()) {
                std::string line = req.substr(0, req.find('\n'));
                auto parts = split(trim(line), ' ');
                std::string html;
                int status = 400;
                if (parts.size() >= 2 && (parts[0] == "GET" || parts[0] == "HEAD"))
                    status = handle(parts[1], html);
                else
                    html = page("Vanguard", "This address only answers the verify link.", false);
                const char* reason = status == 200   ? "OK"
                                     : status == 400 ? "Bad Request"
                                     : status == 502 ? "Bad Gateway"
                                                     : "Error";
                std::string out = "HTTP/1.1 " + std::to_string(status) + " " + reason +
                                  "\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " +
                                  std::to_string(html.size()) +
                                  "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" + html;
                size_t off = 0;
                while (off < out.size()) {
                    int w =
                        (int)::send(c, out.data() + off, (int)std::min<size_t>(out.size() - off, 8192), 0);
                    if (w <= 0)
                        break;
                    off += (size_t)w;
                }
            }
            closeSock(c);
            {
                std::lock_guard<std::mutex> l(g_connMu);
                g_active--;
            }
            g_connCv.notify_all();
        }).detach();
    }
}

void CallbackServer::stop() {
    if (!running_.load() && !th_.joinable())
        return;
    stop_.store(true);
    if (th_.joinable())
        th_.join();
    if (sock_ != -1) {
        closeSock((sock_t)sock_);
        sock_ = -1;
    }
    running_.store(false);
    std::unique_lock<std::mutex> l(g_connMu);
    g_connCv.wait_for(l, std::chrono::seconds(8), [] { return g_active.load() == 0; });
}

}  // namespace vg
