// presence.cpp - Rich Presence: the card on YOUR Discord profile (sent to the Discord app on this computer) -
// settings, text building, rotation, reconnecting.
#include <algorithm>
#include <chrono>
#include <ctime>
#include <cctype>
#include <cstdlib>
#include "bot.h"

namespace vg {
namespace presence {

const std::vector<std::pair<std::string, std::string>> kVariables = {
    {"{bot}", "name of the active bot"},
    {"{server}", "server you are looking at"},
    {"{servers}", "how many servers the bot is in"},
    {"{members}", "members of that server"},
    {"{uptime}", "how long the bot has been online"},
    {"{page}", "the panel page you are on"},
    {"{version}", "Vanguard version"},
    {"{messages}", "messages seen this session"},
    {"{ping}", "bot latency in ms"},
    {"{time}", "your local time (HH:MM)"},
    {"{date}", "today's date"}};

static const long long kMinInterval = 15;

long long activityType(const std::string& t) {
    if (t == "playing")
        return 0;
    if (t == "listening")
        return 2;
    if (t == "watching")
        return 3;
    if (t == "competing")
        return 5;
    return -1;
}

Json defaults() {
    Json d = jobj({{"enabled", false}, {"client_id", ""}, {"activity_type", "playing"}});
    d["frames"] =
        jarr({jobj({{"details", "Managing {server}"}, {"state", "{members} members \xC2\xB7 {bot}"}}),
              jobj({{"details", "Vanguard {version}"}, {"state", "Online for {uptime}"}})});
    d["rotate"] = true;
    d["interval"] = 20;
    d["large_image"] = "";
    d["large_text"] = "Vanguard {version}";
    d["small_image"] = "";
    d["small_text"] = "";
    d["buttons"] = jarr({jobj({{"label", ""}, {"url", ""}}), jobj({{"label", ""}, {"url", ""}})});
    d["timestamp"] = "bot";
    d["privacy"] = false;
    return d;
}

static Json frameOf(const char* details, const char* state) {
    return jobj({{"details", details}, {"state", state}});
}

Json preset(const std::string& name) {
    if (name == "Server manager")
        return jobj({{"frames", jarr({frameOf("Managing {server}", "{members} members \xC2\xB7 {bot}"),
                                      frameOf("Moderating with Vanguard", "Online for {uptime}")})},
                     {"rotate", true},
                     {"timestamp", "bot"},
                     {"activity_type", "playing"}});
    if (name == "Minimal")
        return jobj({{"frames", jarr({frameOf("Vanguard {version}", "")})},
                     {"rotate", false},
                     {"timestamp", "app"},
                     {"activity_type", "playing"}});
    if (name == "Showcase")
        return jobj({{"frames", jarr({frameOf("Running {bot}", "{servers} servers \xC2\xB7 {ping} ms"),
                                      frameOf("Looking at {page}", "{time}"),
                                      frameOf("{messages} messages seen", "Online for {uptime}")})},
                     {"rotate", true},
                     {"timestamp", "bot"},
                     {"activity_type", "playing"}});
    if (name == "Private")
        return jobj({{"frames", jarr({frameOf("Moderating a server", "Using Vanguard")})},
                     {"rotate", false},
                     {"timestamp", "app"},
                     {"activity_type", "playing"},
                     {"privacy", true}});
    if (name == "Watching")
        return jobj({{"frames", jarr({frameOf("Watching over {server}", "{members} members")})},
                     {"rotate", false},
                     {"timestamp", "bot"},
                     {"activity_type", "watching"}});
    return Json();
}

std::vector<std::string> presetNames() {
    return {"Server manager", "Minimal", "Showcase", "Private", "Watching"};
}

static std::string strOf(const Json& v) {
    return v.isNull() ? std::string() : v.isStr() ? v.asStr() : v.text();
}

Json getCfg(const Json& raw) {
    Json out = defaults();
    if (!raw.isObj())
        return out;
    for (const char* k : {"enabled", "rotate", "privacy"})
        if (raw[k].isBool())
            out[k] = raw[k].asBool();
    for (const char* k : {"client_id", "activity_type", "large_image", "large_text", "small_image",
                          "small_text", "timestamp"})
        if (raw[k].isStr())
            out[k] = std::string(k) == "client_id" ? trim(raw[k].asStr()) : raw[k].asStr();
    if (raw["interval"].isNumber())
        out["interval"] = raw["interval"].asInt();
    else if (raw["interval"].isStr()) {
        char* end = nullptr;
        std::string t = trim(raw["interval"].asStr());
        double d = std::strtod(t.c_str(), &end);
        if (!t.empty() && !*end)
            out["interval"] = (long long)d;
    }
    if (raw["frames"].isArr()) {
        Json fr = Json::array();
        for (const Json& x : raw["frames"].arr()) {
            if (!x.isObj() || fr.size() >= 8)
                continue;
            fr.push(jobj({{"details", strOf(x["details"])}, {"state", strOf(x["state"])}}));
        }
        if (fr.size())
            out["frames"] = fr;
    }
    if (raw["buttons"].isArr()) {
        Json bt = Json::array();
        for (const Json& x : raw["buttons"].arr()) {
            if (!x.isObj() || bt.size() >= 2)
                continue;
            bt.push(jobj({{"label", strOf(x["label"])}, {"url", strOf(x["url"])}}));
        }
        while (bt.size() < 2)
            bt.push(jobj({{"label", ""}, {"url", ""}}));
        out["buttons"] = bt;
    }
    out["interval"] = std::max(kMinInterval, std::min(600LL, out["interval"].asInt()));
    std::string ts = out["timestamp"].asStr();
    if (ts != "none" && ts != "app" && ts != "bot")
        out["timestamp"] = "bot";
    if (activityType(out["activity_type"].asStr()) < 0)
        out["activity_type"] = "playing";
    return out;
}

bool validClientId(const std::string& id) {
    std::string t = trim(id);
    return t.size() >= 15 && t.size() <= 21 && allDigits(t);
}

std::string fmtUptime(double sec) {
    long long s = sec > 0 ? (long long)sec : 0;
    long long d = s / 86400, h = s % 86400 / 3600, m = s % 3600 / 60, r = s % 60;
    if (d)
        return std::to_string(d) + "d " + std::to_string(h) + "h";
    if (h)
        return std::to_string(h) + "h " + std::to_string(m) + "m";
    if (m)
        return std::to_string(m) + "m";
    return std::to_string(r) + "s";
}

// UTF-8 helpers (Discord counts characters, not bytes)
static size_t cpCount(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80)
            n++;
    return n;
}

static std::string cpPrefix(const std::string& s, size_t n) {
    size_t cnt = 0, i = 0;
    while (i < s.size()) {
        if (((unsigned char)s[i] & 0xC0) != 0x80) {
            if (cnt == n)
                break;
            cnt++;
        }
        i++;
    }
    return s.substr(0, i);
}

/// Discord wants 2-128 characters (or nothing at all).
static std::string text(const std::string& in, size_t limit = 128) {
    std::string s;
    bool sp = false;
    for (char c : in) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v') {
            sp = true;
            continue;
        }
        if (sp && !s.empty())
            s += ' ';
        sp = false;
        s += c;
    }
    if (cpCount(s) < 2)
        return "";
    return cpCount(s) <= limit ? s : cpPrefix(s, limit - 1) + "\xE2\x80\xA6";
}

static std::string image(const std::string& in) {
    std::string s = trim(in);
    if (s.empty())
        return "";
    std::string l = lower(s.substr(0, 8));
    return (startsWith(l, "http://") || startsWith(l, "https://")) ? s.substr(0, 512) : s.substr(0, 256);
}

static bool goodUrl(const std::string& u) {
    std::string l = lower(u.substr(0, 8));
    size_t at;
    if (startsWith(l, "https://"))
        at = 8;
    else if (startsWith(l, "http://"))
        at = 7;
    else
        return false;
    size_t w = at;
    while (w < u.size() && !isspace((unsigned char)u[w]))
        w++;
    if (w - at < 3)
        return false;
    for (size_t i = at + 1; i + 1 < w; i++)
        if (u[i] == '.')
            return true;
    return false;
}

static Json cleanButtons(const Json& bs) {
    Json out = Json::array();
    for (const Json& b : bs.arr()) {
        std::string label = text(strOf(b["label"]), 32), url = trim(strOf(b["url"]));
        if (!label.empty() && goodUrl(url) && url.size() <= 512 && out.size() < 2)
            out.push(jobj({{"label", label}, {"url", url}}));
    }
    return out;
}

std::vector<std::string> problems(const Json& raw) {
    Json cfg = getCfg(raw);
    std::vector<std::string> out;
    std::string id = cfg["client_id"].asStr();
    if (id.empty())
        out.push_back("Paste your Application ID (Client ID) from the Discord Developer Portal.");
    else if (!validClientId(id))
        out.push_back(
            "The Client ID should be a number of 17-19 digits (Developer Portal \xE2\x86\x92 your app \xE2\x86\x92 General Information).");
    for (size_t i = 0; i < cfg["buttons"].size(); i++) {
        const Json& b = cfg["buttons"].at(i);
        if ((!trim(b["label"].asStr()).empty() || !trim(b["url"].asStr()).empty()) &&
            cleanButtons(jarr({b})).size() == 0)
            out.push_back("Button " + std::to_string(i + 1) +
                          " needs a label and a link that starts with https://");
    }
    return out;
}

Json buildPayload(const Json& raw, const std::vector<std::pair<std::string, std::string>>& values, int frame,
                  double appStart, double botStart) {
    Json cfg = getCfg(raw);
    std::vector<std::pair<std::string, std::string>> vals = values;
    auto setVal = [&](const std::string& k, const std::string& v) {
        for (auto& p : vals)
            if (p.first == k) {
                p.second = v;
                return;
            }
        vals.emplace_back(k, v);
    };
    auto hasVal = [&](const std::string& k) {
        for (auto& p : vals)
            if (p.first == k)
                return true;
        return false;
    };
    if (cfg["privacy"].asBool()) {
        setVal("server", "a server");
        setVal("members", "many");
    }
    std::time_t t = std::time(nullptr);
    std::tm lt{};
#ifdef _WIN32
    localtime_s(&lt, &t);
#else
    localtime_r(&t, &lt);
#endif
    char buf[32];
    if (!hasVal("time")) {
        std::snprintf(buf, sizeof buf, "%02d:%02d", lt.tm_hour, lt.tm_min);
        setVal("time", buf);
    }
    if (!hasVal("date")) {
        std::snprintf(buf, sizeof buf, "%04d-%02d-%02d", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
        setVal("date", buf);
    }
    const Json& frames = cfg["frames"];
    const Json& fr = frames.at((size_t)(frame < 0 ? 0 : frame) % std::max<size_t>(1, frames.size()));
    Json p = Json::object();
    std::string d = text(mod::render(fr["details"].asStr(), vals)),
                s = text(mod::render(fr["state"].asStr(), vals));
    if (!d.empty())
        p["details"] = d;
    if (!s.empty())
        p["state"] = s;
    Json assets = Json::object();
    std::string li = image(mod::render(cfg["large_image"].asStr(), vals)),
                si = image(mod::render(cfg["small_image"].asStr(), vals));
    if (!li.empty()) {
        assets["large_image"] = li;
        std::string lt2 = text(mod::render(cfg["large_text"].asStr(), vals));
        if (!lt2.empty())
            assets["large_text"] = lt2;
    }
    if (!si.empty()) {
        assets["small_image"] = si;
        std::string st = text(mod::render(cfg["small_text"].asStr(), vals));
        if (!st.empty())
            assets["small_text"] = st;
    }
    if (assets.size())
        p["assets"] = assets;
    std::string ts = cfg["timestamp"].asStr();
    double start = ts == "app" ? appStart : ts == "bot" ? botStart : 0;
    if (start > 0)
        p["timestamps"] = jobj({{"start", (long long)start}});
    Json b = cleanButtons(cfg["buttons"]);
    if (b.size())
        p["buttons"] = b;
    p["type"] = activityType(cfg["activity_type"].asStr());
    return p;
}

// namespace presence
}  // namespace presence

// The manager: connects, rotates the lines, reconnects when Discord restarts
PresenceManager::PresenceManager(Factory f) : factory_(f ? f : Factory([] { return makeIpcClient(); })) {
    cfg_ = presence::getCfg(Json());
    appStart_ = (double)(long long)nowSec();
}

void PresenceManager::configure(const Json& raw) {
    std::lock_guard<std::mutex> l(mu_);
    cfg_ = presence::getCfg(raw);
    reset_ = true;
}

void PresenceManager::setVars(const std::vector<std::pair<std::string, std::string>>& v, double botStart) {
    std::lock_guard<std::mutex> l(mu_);
    vars_ = v;
    botStart_ = botStart > 0 ? botStart : 0;
}

std::string PresenceManager::status() const {
    std::lock_guard<std::mutex> l(mu_);
    return status_;
}

std::string PresenceManager::detail() const {
    std::lock_guard<std::mutex> l(mu_);
    return detail_;
}

long long PresenceManager::updates() const {
    std::lock_guard<std::mutex> l(mu_);
    return updates_;
}

Json PresenceManager::last() const {
    std::lock_guard<std::mutex> l(mu_);
    return last_;
}

void PresenceManager::set(const std::string& s, const std::string& d) {
    std::lock_guard<std::mutex> l(mu_);
    status_ = s;
    detail_ = d;
}

void PresenceManager::tick(double now) {
    if (now < 0)
        now = nowSec();
    std::lock_guard<std::mutex> tl(tickMu_);
    Json cfg;
    std::vector<std::pair<std::string, std::string>> vars;
    double botStart, appStart;
    {
        std::lock_guard<std::mutex> l(mu_);
        cfg = cfg_;
        vars = vars_;
        botStart = botStart_;
        appStart = appStart_;
        if (reset_) {
            reset_ = false;
            nextTry_ = 0;
            lastKey_.clear();
        }
    }
    auto drop = [&] {
        if (client_) {
            try {
                client_->close();
            } catch (...) {
            }
            client_.reset();
        }
    };
    std::string cid = cfg["client_id"].asStr(), err;
    bool no = false;
    if (!cfg["enabled"].asBool()) {
        if (client_) {
            try {
                client_->setActivity(Json(), err, no);
            } catch (...) {
            }
            drop();
        }
        set("off");
        return;
    }
    if (cid.empty()) {
        set("no_id", "Paste your Application ID.");
        return;
    }
    if (!presence::validClientId(cid)) {
        set("bad_id", "The Application ID must be 17-19 digits.");
        return;
    }
    if (client_ && clientIdUsed_ != cid)
        drop();
    if (client_ && !client_->alive()) {
        drop();
        nextTry_ = now + 3;
        set("waiting", "Discord closed the connection - reconnecting\xE2\x80\xA6");
    }
    if (!client_) {
        if (now < nextTry_)
            return;
        set("connecting");
        std::unique_ptr<IpcClient> c = factory_();
        bool bad = false;
        if (!c || !c->connect(cid, err, bad)) {
            nextTry_ = now + (double)retryMs / 1000.0;
            set(bad ? "bad_id" : "waiting",
                err.empty() ? "Could not find the Discord app. Open Discord on this computer first." : err);
            return;
        }
        client_ = std::move(c);
        clientIdUsed_ = cid;
        lastKey_.clear();
    }
    size_t frames = cfg["frames"].size();
    bool due = now - lastSent_ >= (double)cfg["interval"].asInt();
    if (cfg["rotate"].asBool() && frames > 1 && due && !lastKey_.empty())
        frame_ = (int)(((size_t)frame_ + 1) % frames);
    else if (!cfg["rotate"].asBool())
        frame_ = 0;
    Json payload = presence::buildPayload(cfg, vars, frame_, appStart, botStart);
    std::string key = payload.dump();
    if (key == lastKey_ && !due) {
        set("connected");
        return;
    }
    // Discord only accepts a few updates per 20 seconds
    if (key != lastKey_ && now - lastSent_ < (double)minGapMs / 1000.0 && !lastKey_.empty())
        return;
    if (client_->setActivity(payload, err, no)) {
        lastKey_ = key;
        lastSent_ = now;
        {
            std::lock_guard<std::mutex> l(mu_);
            last_ = payload;
            updates_++;
        }
        set("connected");
    } else if (no)
        set("error", err);
    else {
        drop();
        nextTry_ = now + 3;
        set("waiting", err);
    }
}

void PresenceManager::start() {
    if (run_.exchange(true))
        return;
    th_ = std::thread([this] {
        while (run_) {
            try {
                tick();
            } catch (...) {
            }
            for (int i = 0; i < 10 && run_; i++)
                sleepMs(100);
        }
    });
}

void PresenceManager::stop() {
    run_ = false;
    if (th_.joinable())
        th_.join();
    std::lock_guard<std::mutex> tl(tickMu_);
    if (client_) {
        try {
            client_->close();
        } catch (...) {
        }
        client_.reset();
    }
    set("off");
}

// namespace vg
}  // namespace vg
