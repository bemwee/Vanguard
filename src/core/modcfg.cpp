#include "modcfg.h"
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdlib>
#include "util.h"

namespace vg {
namespace mod {

const long long kMaxTimeout = 28LL * 86400, kMaxDuration = 3650LL * 86400;

const Json& defaultCfg() {
    static const Json d = Json::parse(R"({
      "modlog_channel": "",
      "dm_on_action": true,
      "escalation": {"enabled": false, "expire_days": 0, "steps": [{"warns":3,"action":"timeout","minutes":60},{"warns":5,"action":"kick","minutes":0},{"warns":7,"action":"ban","minutes":0}]},
      "antiraid": {"enabled": false, "joins": 6, "seconds": 10, "action": "kick", "raid_minutes": 10, "min_age_days": 0, "age_action": "kick", "lockdown": false},
      "welcome": {"enabled": false, "channel": "", "message": "Welcome {mention} to **{server}**! You are member #{count}.", "dm": false,
                  "dm_message": "Welcome to {server}! Please read the rules and have fun.", "leave_enabled": false, "leave_message": "{user} left the server."},
      "autorole": {"enabled": false, "role": ""}
    })");
    return d;
}

long long clampNum(const Json& v, long long d, long long lo, long long hi) {
    long long n;
    if (v.isInt())
        n = v.asInt();
    else if (v.isNumber()) {
        double x = v.asNum();
        if (!std::isfinite(x))
            return d;
        n = (long long)std::trunc(x);
    } else if (v.isStr()) {
        std::string s = trim(v.asStr());
        if (s.empty())
            return d;
        char* e = nullptr;
        double x = std::strtod(s.c_str(), &e);
        if (*e || !std::isfinite(x))
            return d;
        n = (long long)std::trunc(x);
    } else
        return d;
    return std::max(lo, std::min(hi, n));
}

std::string idStr(const Json& v) {
    std::string s = trim(v.isNumber() ? std::to_string(v.asInt()) : v.asStr());
    return (!s.empty() && s.size() <= 21 && allDigits(s)) ? s : "";
}

static bool oneOf(const std::string& s, std::initializer_list<const char*> l) {
    for (auto* x : l)
        if (s == x)
            return true;
    return false;
}

// keep the base's shape; take extra's value when the type matches
static Json mergeSame(const Json& base, const Json& extra) {
    if (!extra.isObj())
        return base;
    Json out = base;
    for (size_t i = 0; i < base.keys().size(); i++) {
        const std::string& k = base.keys()[i];
        const Json& b = base.values()[i];
        const Json& e = extra[k];
        if (!extra.has(k) || e.isNull())
            continue;
        if (b.isObj()) {
            if (e.isObj())
                out[k] = mergeSame(b, e);
        } else if (b.isArr()) {
            if (e.isArr())
                out[k] = e;
        } else if (b.isBool()) {
            if (e.isBool())
                out[k] = e;
        } else if (b.isNumber()) {
            if (e.isNumber())
                out[k] = e;
        } else if (b.isStr()) {
            if (e.isStr())
                out[k] = e;
        }
    }
    return out;
}

Json getCfg(const Json& rawIn) {
    Json raw = rawIn.isObj() ? rawIn : Json::object();
    Json c = mergeSame(defaultCfg(), raw);
    c["modlog_channel"] = idStr(raw["modlog_channel"]);
    c["dm_on_action"] = raw["dm_on_action"].isBool() ? raw["dm_on_action"].asBool() : true;
    Json& es = c["escalation"];
    Json& ar = c["antiraid"];
    Json& wl = c["welcome"];
    Json& ro = c["autorole"];
    es["enabled"] = es["enabled"].asBool();
    es["expire_days"] = clampNum(es["expire_days"], 0, 0, 3650);
    const Json& rawSteps = raw["escalation"]["steps"];
    const Json& useSteps = rawSteps.isArr() ? rawSteps : defaultCfg()["escalation"]["steps"];
    Json steps = Json::array();
    for (const auto& s : useSteps.arr()) {
        if (!s.isObj())
            continue;
        long long warns = clampNum(s["warns"], 0, 0, 99);
        std::string act = s["action"].asStr();
        if (warns > 0 && oneOf(act, {"timeout", "kick", "ban"}))
            steps.push(
                jobj({{"warns", warns}, {"action", act}, {"minutes", clampNum(s["minutes"], 60, 1, 40320)}}));
    }
    es["steps"] = steps;
    ar["enabled"] = ar["enabled"].asBool();
    ar["joins"] = clampNum(ar["joins"], 6, 2, 100);
    ar["seconds"] = clampNum(ar["seconds"], 10, 1, 600);
    ar["raid_minutes"] = clampNum(ar["raid_minutes"], 10, 1, 1440);
    ar["min_age_days"] = clampNum(ar["min_age_days"], 0, 0, 365);
    if (!oneOf(ar["action"].asStr(), {"kick", "ban", "timeout", "alert only"}))
        ar["action"] = "kick";
    if (!oneOf(ar["age_action"].asStr(), {"kick", "ban", "timeout"}))
        ar["age_action"] = "kick";
    ar["lockdown"] = ar["lockdown"].asBool();
    wl["enabled"] = wl["enabled"].asBool();
    wl["dm"] = wl["dm"].asBool();
    wl["leave_enabled"] = wl["leave_enabled"].asBool();
    wl["channel"] = idStr(raw["welcome"]["channel"]);
    for (const char* k : {"message", "dm_message", "leave_message"})
        if (!wl[k].isStr() || trim(wl[k].asStr()).empty())
            wl[k] = defaultCfg()["welcome"][k];
    ro["enabled"] = ro["enabled"].asBool();
    ro["role"] = trim(ro["role"].asStr());
    return c;
}

long long parseDuration(const std::string& textIn, char unit) {
    std::string t;
    for (char c : lower(trim(textIn)))
        if (!std::isspace((unsigned char)c))
            t += c;
    if (t.empty())
        return 0;
    size_t i = 0;
    while (i < t.size() && t[i] >= '0' && t[i] <= '9')
        i++;
    if (i == 0 || i > 12)
        return 0;
    char u = unit;
    if (i < t.size()) {
        if (i + 1 != t.size() || !oneOf(std::string(1, t[i]), {"s", "m", "h", "d", "w"}))
            return 0;
        u = t[i];
    }
    long long n = std::stoll(t.substr(0, i));
    if (n <= 0)
        return 0;
    long long mult = u == 's' ? 1 : u == 'm' ? 60 : u == 'h' ? 3600 : u == 'd' ? 86400 : 604800;
    if (n > kMaxDuration / mult)
        return kMaxDuration;
    return std::min(n * mult, kMaxDuration);
}

std::string fmtDuration(long long sec) {
    if (sec <= 0)
        return "\xE2\x80\x94";
    std::vector<std::string> parts;
    const std::pair<char, long long> units[] = {{'d', 86400}, {'h', 3600}, {'m', 60}, {'s', 1}};
    for (auto& u : units)
        if (sec >= u.second) {
            parts.push_back(std::to_string(sec / u.second) + u.first);
            sec %= u.second;
        }
    if (parts.size() > 2)
        parts.resize(2);
    return join(parts, " ");
}

std::string expiresIso(long long secFromNow) {
    return isoUtc(nowSec() + (double)secFromNow);
}

std::string render(const std::string& t, const std::vector<std::pair<std::string, std::string>>& values) {
    std::string out;
    for (size_t i = 0; i < t.size();) {
        if (t[i] == '{') {
            size_t j = i + 1;
            while (j < t.size() && (std::isalnum((unsigned char)t[j]) || t[j] == '_'))
                j++;
            if (j < t.size() && t[j] == '}' && j > i + 1) {
                std::string k = t.substr(i + 1, j - i - 1);
                bool found = false;
                for (auto& kv : values)
                    if (kv.first == k) {
                        out += kv.second;
                        found = true;
                        break;
                    }
                if (!found)
                    out += t.substr(i, j - i + 1);
                i = j + 1;
                continue;
            }
        }
        out += t[i++];
    }
    return out;
}

std::string parseId(const std::string& textIn) {
    std::string t = trim(textIn);
    if (t.size() > 3 && t[0] == '<' && t.back() == '>' && (t[1] == '@' || t[1] == '#')) {
        size_t s = 2;
        if (s < t.size() && (t[s] == '!' || t[s] == '&'))
            s++;
        std::string d = t.substr(s, t.size() - s - 1);
        if (!d.empty() && d.size() <= 21 && allDigits(d))
            return d;
    }
    if (!t.empty() && t.size() <= 21 && allDigits(t))
        return t;
    for (size_t i = 0; i < t.size();) {
        if (t[i] >= '0' && t[i] <= '9') {
            size_t j = i;
            while (j < t.size() && t[j] >= '0' && t[j] <= '9')
                j++;
            if (j - i >= 15 && j - i <= 21)
                return t.substr(i, j - i);
            i = j;
        } else
            i++;
    }
    return "";
}

double createdAt(const std::string& id) {
    return snowflakeTime(id);
}

double accountAgeDays(const std::string& id, double now) {
    if (now < 0)
        now = nowSec();
    double c = createdAt(id);
    return c <= 0 ? 0 : (now - c) / 86400.0;
}

bool raidTriggered(const std::vector<double>& times, double now, long long joins, long long seconds) {
    long long n = 0;
    for (double t : times)
        if (now - t <= (double)seconds)
            n++;
    return n >= std::max(1LL, joins);
}

bool escalationStep(const Json& steps, long long count, Json& out) {
    bool found = false;
    for (const auto& s : steps.arr())
        if (s["warns"].asInt() == count && (s["action"].asStr() == "timeout" ||
                                            s["action"].asStr() == "kick" || s["action"].asStr() == "ban")) {
            out = s;
            found = true;
        }
    return found;
}

const char* const kPurgeModes[] = {
    "all",          "from a user",      "bots only",   "humans only",    "with links",
    "with invites", "with attachments", "with embeds", "containing text"};
const size_t kPurgeModeCount = 9;

bool isPurgeMode(const std::string& m) {
    for (size_t i = 0; i < kPurgeModeCount; i++)
        if (m == kPurgeModes[i])
            return true;
    return false;
}

std::function<bool(const Json&)> purgeCheck(const std::string& mode, const std::string& userId,
                                            const std::string& text) {
    std::string t = lower(text);
    if (mode == "from a user" && !userId.empty())
        return [userId](const Json& m) {
            return m["author"]["id"].text() == userId;
        };
    if (mode == "bots only")
        return [](const Json& m) {
            return m["author"]["bot"].asBool();
        };
    if (mode == "humans only")
        return [](const Json& m) {
            return !m["author"]["bot"].asBool();
        };
    if (mode == "with links")
        return [](const Json& m) {
            std::string c = lower(m["content"].asStr());
            return contains(c, "http://") || contains(c, "https://") || contains(c, "discord.gg/");
        };
    if (mode == "with invites")
        return [](const Json& m) {
            std::string c = lower(m["content"].asStr());
            return contains(c, "discord.gg/") || contains(c, "discord.com/invite/") ||
                   contains(c, "discordapp.com/invite/");
        };
    if (mode == "with attachments")
        return [](const Json& m) {
            return m["attachments"].size() > 0;
        };
    if (mode == "with embeds")
        return [](const Json& m) {
            return m["embeds"].size() > 0;
        };
    if (mode == "containing text" && !t.empty())
        return [t](const Json& m) {
            return contains(lower(m["content"].asStr()), t);
        };
    if (mode == "all")
        return [](const Json&) {
            return true;
        };
    return [](const Json&) {
        return false;
    };
}

long long actionColor(const std::string& a) {
    static const std::pair<const char*, long long> c[] = {
        {"warn", 0xFFC83D}, {"timeout", 0xFF9F43}, {"untimeout", 0x2EE59D}, {"kick", 0xFF6B6B},
        {"ban", 0xFF2D55},  {"tempban", 0xFF2D55}, {"softban", 0xFF6B6B},   {"unban", 0x2EE59D},
        {"note", 0x6FE3FF}, {"role", 0x8C3CFF},    {"raid", 0xFF2D55},      {"purge", 0xB0B0B0},
        {"strip", 0xFF2D55}};
    for (auto& x : c)
        if (a == x.first)
            return x.second;
    return 0x8C3CFF;
}

std::string cleanReason(const std::string& by, const std::string& reason) {
    return clip(by + ": " + (reason.empty() ? "no reason" : reason), 480);
}

std::string shortText(const std::string& t, size_t n) {
    return clip(t, n);
}

std::string csvCell(const std::string& vIn) {
    std::string v = vIn;
    if (!v.empty() &&
        (v[0] == '=' || v[0] == '+' || v[0] == '-' || v[0] == '@' || v[0] == '\t' || v[0] == '\r'))
        v = "'" + v;
    return "\"" + replaceAll(v, "\"", "\"\"") + "\"";
}

// namespace mod
}  // namespace mod

// namespace vg
}  // namespace vg
