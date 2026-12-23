// automod.cpp - checks every message against the server's Auto Moderation rules and punishes (delete, DM,
// timeout, kick, ban).
#include <algorithm>
#include <cmath>
#include "bot.h"

namespace vg {

Json automodDefaults() {
    static const Json d = jobj({{"enabled", false},
                                {"badwords_on", true},
                                {"badwords", ""},
                                {"invites_on", true},
                                {"links_on", false},
                                {"links_allow", "tenor.com, giphy.com, youtube.com, youtu.be"},
                                {"spam_on", true},
                                {"spam_count", 5},
                                {"spam_seconds", 5},
                                {"dupes_on", true},
                                {"dupes_count", 3},
                                {"mentions_on", true},
                                {"mentions_max", 5},
                                {"caps_on", false},
                                {"caps_pct", 70},
                                {"delete", true},
                                {"warn_dm", true},
                                {"timeout_after", 3},
                                {"timeout_minutes", 10},
                                {"kick_after", 0},
                                {"ban_after", 0},
                                {"strike_hours", 24},
                                {"scams_on", true},
                                {"masked_on", false},
                                {"emoji_on", false},
                                {"emoji_max", 10},
                                {"lines_on", false},
                                {"lines_max", 15},
                                {"spoilers_on", false},
                                {"spoilers_max", 5},
                                {"zalgo_on", false},
                                {"files_on", false},
                                {"files", "exe, scr, bat, cmd, com, msi, jar, vbs, ps1, apk, lnk, js"},
                                {"ignore_mods", true},
                                {"exempt_roles", ""},
                                {"exempt_channels", ""},
                                {"log_channel", ""}});
    return d;
}

Json automodNormalize(const Json& rawIn) {
    Json s = automodDefaults();
    Json raw = rawIn.isObj() ? rawIn : Json::object();
    for (const char* k : {"enabled", "badwords_on", "invites_on", "links_on", "spam_on", "dupes_on",
                          "mentions_on", "caps_on", "delete", "warn_dm", "ignore_mods", "scams_on",
                          "masked_on", "emoji_on", "lines_on", "spoilers_on", "zalgo_on", "files_on"})
        if (raw[k].isBool())
            s[k] = raw[k];

    struct R {
        const char* k;
        long long lo, hi;
    };

    for (R r : {R{"spam_count", 2, 50}, R{"spam_seconds", 1, 120}, R{"dupes_count", 2, 50},
                R{"mentions_max", 1, 50}, R{"caps_pct", 10, 100}, R{"timeout_after", 0, 100},
                R{"timeout_minutes", 1, 40320}, R{"kick_after", 0, 100}, R{"ban_after", 0, 100},
                R{"strike_hours", 1, 720}, R{"emoji_max", 1, 200}, R{"lines_max", 2, 200},
                R{"spoilers_max", 1, 100}})
        s[r.k] = mod::clampNum(raw[r.k], automodDefaults()[r.k].asInt(), r.lo, r.hi);
    for (const char* k :
         {"badwords", "links_allow", "exempt_roles", "exempt_channels", "log_channel", "files"})
        if (raw[k].isStr())
            s[k] = clip(raw[k].asStr(), 4000);
    return s;
}

// Text helpers
static bool isWordCh(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static std::vector<std::string> splitList(const std::string& t) {
    std::vector<std::string> out;
    std::string cur;
    auto flush = [&] {
        std::string w = lower(trim(cur));
        if (!w.empty())
            out.push_back(w);
        cur.clear();
    };
    for (char c : t) {
        if (c == ',' || c == '\n')
            flush();
        else
            cur += c;
    }
    flush();
    return out;
}

static std::string deleet(const std::string& s) {
    std::string o = s;
    for (size_t i = 0; i < o.size(); i++) {
        char& c = o[i];
        switch (c) {
            case '0':
                c = 'o';
                break;
            case '1':
                c = 'i';
                break;
            case '3':
                c = 'e';
                break;
            case '4':
                c = 'a';
                break;
            case '5':
                c = 's';
                break;
            case '7':
                c = 't';
                break;
            case '@':
                c = 'a';
                break;
            case '$':
                c = 's';
                break;
            case '!':
                // "sh!t", but not the end of "stop!"
                if (i + 1 < o.size() && isWordCh((unsigned char)o[i + 1]))
                    c = 'i';
                break;
            default:
                break;
        }
    }
    return o;
}

// Everyday words with a swear word inside. "*ass" must not catch "mass" or "password".
static bool isHarmless(const std::string& word, size_t from, size_t len) {
    static const char* const starts[] = {
        // ass
        "amass", "ambass", "assassin", "assault", "assem", "assert", "assess", "asset", "assign", "assist",
        "associat", "assort", "assum", "assur", "bass", "biomass", "brass", "bypass", "canvass", "carcass",
        "class", "compass", "crass", "cutlass", "embarrass", "embass", "encompass", "eyeglass", "fiberglass",
        "glass", "grass", "harass", "hourglass", "impass", "lass", "mass", "morass", "outclass", "overpass",
        "pass", "sass", "subclass", "sunglass", "superclass", "surpass", "trespass", "underpass", "wineglass",
        // arse
        "arsen", "coarse", "hearse", "hoarse", "parse", "rehearse", "sparse",
        // hell
        "bombshell", "eggshell", "hello", "mitchell", "nutshell", "othello", "powershell", "rachell",
        "seashell", "shell",
        // hoe
        "horseshoe", "phoenix", "shoe", "snowshoe",
        // cock, dick, knob
        "babcock", "cockatoo", "cockpit", "cockroach", "cocktail", "dickens", "dickinson", "doorknob",
        "gamecock", "hancock", "hitchcock", "peacock", "shuttlecock", "woodcock",
        // cunt, twat, crap, kys
        "heartwatch", "nightwatch", "saltwater", "scrap", "scunthorpe", "skyscrap", "skys", "wristwatch",
        // the rest
        "analog", "analy", "canal", "circum", "closer", "cocoon", "cucumber", "custard", "leotard", "mustard",
        "tardy", "debugger", "document", "drape", "essex", "grape", "knight", "midnight", "night", "oxymoron",
        "prickl", "raccoon", "retardant", "scrape", "spice", "spicy", "sussex", "therapist", "title",
        "tonight", "tycoon"};
    for (const char* w : starts) {
        size_t n = std::char_traits<char>::length(w);
        // the hit has to be part of the good word, and shorter: a list with "*mass" on it still means mass
        if (len < n && from + len <= n && startsWith(word, w))
            return true;
    }
    return false;
}

/// Finds a listed word and gives back the whole word it was found in, or "". A * at the start or end also
/// catches longer words: "scam*" finds "scammer".
static std::string findWord(const std::string& hay, const std::string& wIn) {
    size_t a = wIn.find_first_not_of('*');
    if (a == std::string::npos)
        return "";
    bool openL = a > 0, openR = wIn.back() == '*';
    std::string w = trim(wIn.substr(a, wIn.find_last_not_of('*') - a + 1));
    if (w.empty())
        return "";
    auto inWord = [&](size_t i) {
        return isWordCh((unsigned char)hay[i]);
    };
    for (size_t pos = hay.find(w); pos != std::string::npos; pos = hay.find(w, pos + 1)) {
        size_t from = pos, to = pos + w.size();
        if (isWordCh((unsigned char)w[0]))
            while (from > 0 && inWord(from - 1))
                from--;
        if (isWordCh((unsigned char)w.back()))
            while (to < hay.size() && inWord(to))
                to++;
        if ((from < pos && !openL) || (to > pos + w.size() && !openR))
            continue;
        // _mass_ is just mass in italics
        while (from < pos && hay[from] == '_')
            from++;
        std::string word = hay.substr(from, to - from);
        if (!isHarmless(word, pos - from, w.size()))
            return word;
    }
    return "";
}

// Channels like #rules or #announcements, where only staff can write.
static bool staffChannel(const Cache& cache, const std::string& gid, const Json& ch) {
    if (!ch.isObj())
        return false;
    std::string name = lower(ch["name"].asStr()), id = ch["id"].text();
    if (contains(name, "rules") || contains(name, "announcement"))
        return true;
    Json nobody = jobj({{"user", jobj({{"id", "0"}})}, {"roles", Json::array()}});
    if (hasPerm(cache.perms(gid, nobody, id), P::SEND_MESSAGES))
        return false;
    for (const Json& r : cache.roles(gid)) {
        Json one = nobody;
        one["roles"] = jarr({r["id"].text()});
        uint64_t bits = cache.perms(gid, one, id);
        if (hasPerm(bits, P::SEND_MESSAGES) && !hasPerm(bits, P::MANAGE_MESSAGES))
            return false;
    }
    return true;
}

static std::string overLimit(const std::string& what, long long n, long long limit) {
    return what + " (" + std::to_string(n) + ", the limit is " + std::to_string(limit) + ")";
}

static bool linkTail(const std::string& s, size_t from) {
    return from < s.size() && (isWordCh((unsigned char)s[from]) || s[from] == '-');
}

static bool hasInvite(const std::string& original) {
    std::string s = lower(original);
    for (const char* p : {"discord.gg/", "discord.com/invite/", "discordapp.com/invite/"}) {
        std::string pat = p;
        for (size_t pos = s.find(pat); pos != std::string::npos; pos = s.find(pat, pos + 1))
            if (linkTail(s, pos + pat.size()))
                return true;
    }
    return false;
}

static std::vector<std::string> urlsIn(const std::string& s) {
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size();) {
        size_t a = std::string::npos;
        for (const char* sch : {"http://", "https://"}) {
            size_t p = lower(s.substr(i, 8)).find(sch);
            if (p == 0)
                a = i;
        }
        if (a == std::string::npos) {
            i++;
            continue;
        }
        size_t e = a;
        while (e < s.size() && !std::isspace((unsigned char)s[e]) && s[e] != '<' && s[e] != '>')
            e++;
        out.push_back(s.substr(a, e - a));
        i = e;
    }
    return out;
}

static std::string hostOf(const std::string& url) {
    size_t p = url.find("://");
    if (p == std::string::npos)
        return "";
    std::string rest = url.substr(p + 3);
    size_t e = rest.find_first_of("/?#");
    if (e != std::string::npos)
        rest = rest.substr(0, e);
    size_t at = rest.rfind('@');
    if (at != std::string::npos)
        rest = rest.substr(at + 1);
    size_t colon = rest.find(':');
    if (colon != std::string::npos)
        rest = rest.substr(0, colon);
    rest = lower(rest);
    if (startsWith(rest, "www."))
        rest = rest.substr(4);
    return rest;
}

static std::vector<char32_t> utf8Decode(const std::string& s) {
    std::vector<char32_t> out;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i];
        char32_t cp;
        int n;
        if (c < 0x80) {
            cp = c;
            n = 1;
        } else if ((c >> 5) == 6) {
            cp = c & 0x1F;
            n = 2;
        } else if ((c >> 4) == 14) {
            cp = c & 0x0F;
            n = 3;
        } else if ((c >> 3) == 30) {
            cp = c & 0x07;
            n = 4;
        } else {
            i++;
            continue;
        }
        if (i + (size_t)n > s.size())
            break;
        for (int k = 1; k < n; k++)
            cp = (cp << 6) | ((unsigned char)s[i + (size_t)k] & 0x3F);
        out.push_back(cp);
        i += (size_t)n;
    }
    return out;
}

/// 0 = not a cased letter, 1 = upper, 2 = lower (ASCII, Latin-1/Extended-A, Greek, Cyrillic)
static int caseOf(char32_t c) {
    if (c < 0x80)
        return (c >= 'A' && c <= 'Z') ? 1 : (c >= 'a' && c <= 'z') ? 2 : 0;
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7)
        return 1;
    if (c >= 0xDF && c <= 0xFF && c != 0xF7)
        return 2;
    if (c == 0x138 || c == 0x149 || c == 0x17F)
        return 2;
    if (c == 0x178)
        return 1;
    // these two blocks count the other way round
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E))
        return (c & 1) ? 1 : 2;
    if (c >= 0x100 && c <= 0x17F)
        return (c & 1) ? 2 : 1;
    if (c >= 0x391 && c <= 0x3A9)
        return 1;
    if (c >= 0x3B1 && c <= 0x3C9)
        return 2;
    if (c >= 0x400 && c <= 0x42F)
        return 1;
    if (c >= 0x430 && c <= 0x45F)
        return 2;
    return 0;
}

// skin tones are part of the emoji before them
static bool isEmoji(char32_t c) {
    return (c >= 0x1F300 && c <= 0x1FAFF && !(c >= 0x1F3FB && c <= 0x1F3FF)) || (c >= 0x2600 && c <= 0x27BF);
}

static bool isMark(char32_t c) {
    return (c >= 0x300 && c <= 0x36F) || c == 0x489 || (c >= 0x1AB0 && c <= 0x1AFF) ||
           (c >= 0x1DC0 && c <= 0x1DFF) || (c >= 0x20D0 && c <= 0x20FF);
}

static size_t countEmoji(const std::string& s) {
    size_t n = 0;
    for (char32_t c : utf8Decode(s))
        if (isEmoji(c))
            n++;
    // <:name:123>
    for (size_t i = 0; i + 1 < s.size(); i++)
        if (s[i] == '<' && (s[i + 1] == ':' || (s[i + 1] == 'a' && i + 2 < s.size() && s[i + 2] == ':'))) {
            size_t e = s.find('>', i), c = e == std::string::npos ? e : s.rfind(':', e);
            if (c != std::string::npos && c > i + 2 && e > c + 1 && allDigits(s.substr(c + 1, e - c - 1))) {
                n++;
                i = e;
            }
        }
    return n;
}

// how many letters differ (Levenshtein)
static size_t distance(const std::string& a, const std::string& b) {
    std::vector<size_t> row(b.size() + 1);
    for (size_t j = 0; j <= b.size(); j++)
        row[j] = j;
    for (size_t i = 1; i <= a.size(); i++) {
        size_t diag = row[0];
        row[0] = i;
        for (size_t j = 1; j <= b.size(); j++) {
            size_t up = row[j];
            row[j] = std::min({up + 1, row[j - 1] + 1, diag + (a[i - 1] == b[j - 1] ? 0 : 1)});
            diag = up;
        }
    }
    return row[b.size()];
}

/// a web address made to look like Discord or Steam ("dlscord-nitro.com", "steamcommunlty.com")
static bool isScamHost(const std::string& host) {
    static const char* const real[] = {"discord.com",          "discord.gg",       "discord.gift",
                                       "discord.gifts",        "discord.new",      "discord.dev",
                                       "discord.media",        "discordapp.com",   "discordapp.net",
                                       "discordstatus.com",    "discordmerch.com", "discord.co",
                                       "steamcommunity.com",   "steampowered.com", "steamstatic.com",
                                       "steamusercontent.com", "steamgames.com",   "steamdeck.com"};
    for (const char* r : real)
        if (host == r || endsWith(host, std::string(".") + r))
            return false;
    std::vector<std::string> p = split(host, '.');
    if (p.size() < 2)
        return false;
    // real words
    std::string label = p[p.size() - 2], n = deleet(label);
    if (label == "discard" || label == "discords")
        return false;
    // dlscord
    std::string l2 = n;
    for (char& c : l2)
        if (c == 'l')
            c = 'i';
    size_t d = std::min(distance(n, "discord"), distance(l2, "discord"));
    if (d == 1 || (d == 0 && label != "discord"))
        return true;
    if (label != "discordapp" && distance(l2, "discordapp") <= 1)
        return true;
    for (const char* s : {"steamcommunity", "steampowered"}) {
        size_t k = distance(n, s);
        if (label != s && k <= 3)
            return true;
    }
    bool brand = contains(l2, "discord") || contains(l2, "discrod") || contains(l2, "disocrd") ||
                 contains(l2, "steam");
    for (const char* w : {"nitro", "gift", "giveaway", "airdrop", "free", "claim", "promo"})
        if (brand && contains(n, w))
            return true;
    return false;
}

// The rules
Json AutoMod::settings(const std::string& gid) const {
    return automodNormalize(e_.store.getGs(gid, "automod"));
}

void AutoMod::tick() {
    std::lock_guard<std::mutex> l(mu_);
    double now = nowSec();
    for (auto it = recent_.begin(); it != recent_.end();) {
        if (it->second.empty() || now - it->second.back() > 600)
            it = recent_.erase(it);
        else
            ++it;
    }
    for (auto it = history_.begin(); it != history_.end();) {
        if (it->second.empty() || now - it->second.back().first > 600)
            it = history_.erase(it);
        else
            ++it;
    }
    for (auto it = strikes_.begin(); it != strikes_.end();) {
        if (it->second.empty() || now - it->second.back() > 720 * 3600.0)
            it = strikes_.erase(it);
        else
            ++it;
    }
}

bool AutoMod::check(const Json& m, bool edited) {
    std::string gid = m["guild_id"].text();
    if (gid.empty() || !m["author"].isObj() || m["author"]["bot"].asBool() || !m["member"].isObj())
        return false;
    Json s = settings(gid);
    if (!s["enabled"].asBool())
        return false;
    Json member = m["member"];
    member["user"] = m["author"];
    uint64_t bits = e_.cache.perms(gid, member, m["channel_id"].text());
    if (s["ignore_mods"].asBool() && hasPerm(bits, P::MANAGE_MESSAGES))
        return false;
    auto exRoles = splitList(s["exempt_roles"].asStr());
    if (!exRoles.empty())
        for (const auto& rid : member["roles"].arr()) {
            Json r = e_.cache.role(gid, rid.text());
            for (const std::string& x : exRoles)
                if (x == rid.text() || (r.isObj() && x == lower(r["name"].asStr())))
                    return false;
        }
    Json ch = e_.cache.channel(gid, m["channel_id"].text());
    for (auto n : splitList(s["exempt_channels"].asStr())) {
        if (!n.empty() && n[0] == '#')
            n = n.substr(1);
        if (ch.isObj() && n == lower(ch["name"].asStr()))
            return false;
    }
    // staff can post the rules without tripping over them
    if (hasPerm(bits, P::MANAGE_MESSAGES) && staffChannel(e_.cache, gid, ch))
        return false;
    std::string reason = find(m, s, bits, !edited);
    if (reason.empty())
        return false;
    punish(m, s, reason, ch);
    return true;
}

std::string AutoMod::find(const Json& m, const Json& s, uint64_t bits, bool countIt) {
    std::string content = m["content"].asStr(), low = lower(content);
    std::string key = m["guild_id"].text() + ":" + m["author"]["id"].text();
    double now = nowSec();
    long long win = std::max(1LL, s["spam_seconds"].asInt());
    size_t recentN = 0, sameN = 0;
    if (countIt) {
        std::lock_guard<std::mutex> l(mu_);
        auto& dq = recent_[key];
        dq.erase(std::remove_if(dq.begin(), dq.end(), [&](double t) { return now - t > (double)win; }),
                 dq.end());
        dq.push_back(now);
        recentN = dq.size();
        auto& hist = history_[key];
        hist.erase(
            std::remove_if(hist.begin(), hist.end(),
                           [&](const std::pair<double, std::string>& h) { return now - h.first > 60; }),
            hist.end());
        hist.push_back({now, trim(low)});
        for (auto& h : hist)
            if (h.second == trim(low))
                sameN++;
    }
    if (s["badwords_on"].asBool()) {
        std::string norm = deleet(low);
        for (const auto& w : splitList(s["badwords"].asStr())) {
            std::string hit = findWord(low, w);
            if (hit.empty())
                hit = findWord(norm, w);
            if (hit.empty())
                continue;
            std::string why = "Bad word: \"" + clip(hit, 60) + "\"";
            // say which entry did it when the two differ
            return hit == w ? why : why + " (on your list as `" + clip(w, 60) + "`)";
        }
    }
    if (s["invites_on"].asBool() && hasInvite(content))
        return "Discord invite link";
    if (s["scams_on"].asBool())
        for (const auto& u : urlsIn(content))
            if (isScamHost(hostOf(u)))
                return "Scam link (" + hostOf(u) + ")";
    if (s["masked_on"].asBool())
        for (size_t p = low.find("]("); p != std::string::npos; p = low.find("](", p + 1))
            if (low.rfind('[', p) != std::string::npos &&
                (startsWith(low.substr(p + 2, 9), "http") || startsWith(low.substr(p + 2, 9), "<http")))
                return "Hidden link";
    if (s["files_on"].asBool())
        for (const auto& f : m["attachments"].arr())
            for (auto x : splitList(s["files"].asStr())) {
                if (x[0] == '.')
                    x = x.substr(1);
                if (!x.empty() && endsWith(lower(f["filename"].asStr()), "." + x))
                    return "File type not allowed (." + x + ")";
            }
    if (s["links_on"].asBool()) {
        std::vector<std::string> allow = splitList(s["links_allow"].asStr());
        for (const char* d : {"cdn.discordapp.com", "media.discordapp.net", "discord.com"})
            allow.push_back(d);
        for (const auto& u : urlsIn(content)) {
            if (hasInvite(u))
                continue;
            std::string host = hostOf(u);
            if (host.empty())
                continue;
            bool ok = false;
            for (const auto& d : allow)
                if (host == d || endsWith(host, "." + d))
                    ok = true;
            if (!ok)
                return "Link not allowed (" + host + ")";
        }
    }
    if (s["mentions_on"].asBool()) {
        std::set<std::string> ids;
        for (const auto& u : m["mentions"].arr())
            ids.insert(u["id"].text());
        std::set<std::string> roles;
        for (const auto& r : m["mention_roles"].arr())
            roles.insert(r.text());
        size_t n = ids.size() + roles.size();
        if ((long long)n >= s["mentions_max"].asInt())
            return "Mass mentions (" + std::to_string(n) + ")";
        if ((contains(content, "@everyone") || contains(content, "@here")) &&
            !hasPerm(bits, P::MENTION_EVERYONE))
            return "Tried to ping @everyone/@here";
    }
    if (s["caps_on"].asBool()) {
        long long letters = 0, upper = 0;
        for (char32_t c : utf8Decode(content)) {
            int k = caseOf(c);
            if (k) {
                letters++;
                if (k == 1)
                    upper++;
            }
        }
        if (letters >= 10) {
            double pct = upper * 100.0 / (double)letters;
            if (pct >= (double)s["caps_pct"].asInt())
                return "Too many caps (" + std::to_string((long long)std::llround(pct)) + "%, the limit is " +
                       std::to_string(s["caps_pct"].asInt()) + "%)";
        }
    }
    if (s["emoji_on"].asBool()) {
        size_t n = countEmoji(content);
        if ((long long)n > s["emoji_max"].asInt())
            return overLimit("Too many emoji", (long long)n, s["emoji_max"].asInt());
    }
    if (s["lines_on"].asBool()) {
        long long n = 1 + std::count(content.begin(), content.end(), '\n');
        if (n > s["lines_max"].asInt())
            return overLimit("Too many lines", n, s["lines_max"].asInt());
    }
    if (s["spoilers_on"].asBool()) {
        long long n = 0;
        for (size_t p = content.find("||"); p != std::string::npos; p = content.find("||", p + 2))
            n++;
        if (n / 2 > s["spoilers_max"].asInt())
            return overLimit("Too many spoilers", n / 2, s["spoilers_max"].asInt());
    }
    if (s["zalgo_on"].asBool()) {
        int run = 0;
        for (char32_t c : utf8Decode(content)) {
            run = isMark(c) ? run + 1 : 0;
            if (run >= 4)
                return "Unreadable (glitch) text";
        }
    }
    if (countIt && s["spam_on"].asBool() && (long long)recentN >= std::max(2LL, s["spam_count"].asInt())) {
        std::lock_guard<std::mutex> l(mu_);
        recent_[key].clear();
        return "Spam (" + std::to_string(recentN) + " messages in " + std::to_string(win) + "s)";
    }
    if (countIt && s["dupes_on"].asBool() && !trim(low).empty() &&
        (long long)sameN >= std::max(2LL, s["dupes_count"].asInt())) {
        std::lock_guard<std::mutex> l(mu_);
        history_[key].clear();
        return "Repeated message (" + std::to_string(sameN) + "x)";
    }
    return "";
}

void AutoMod::punish(const Json& m, const Json& s, const std::string& reason, const Json& ch) {
    std::string gid = m["guild_id"].text(), uid = m["author"]["id"].text(), gname = e_.mod.guildName(gid);
    std::vector<std::string> done, failed;
    if (s["delete"].asBool()) {
        try {
            e_.rest.deleteMessage(m["channel_id"].text(), m["id"].text());
            done.push_back("deleted message");
            e_.store.markDeleted(m["id"].text());
        } catch (const ApiError&) {
            failed.push_back("delete");
        }
    }
    std::string key = gid + ":" + uid;
    double now = nowSec(), keep = (double)s["strike_hours"].asInt() * 3600.0;
    long long n;
    {
        std::lock_guard<std::mutex> l(mu_);
        auto& st = strikes_[key];
        st.erase(std::remove_if(st.begin(), st.end(), [&](double t) { return now - t > keep; }), st.end());
        st.push_back(now);
        n = (long long)st.size();
    }
    long long banAfter = s["ban_after"].asInt(), kickAfter = s["kick_after"].asInt(),
              toAfter = s["timeout_after"].asInt();
    std::string punishment = (banAfter && n >= banAfter)     ? "ban"
                             : (kickAfter && n >= kickAfter) ? "kick"
                             : (toAfter && n >= toAfter)     ? "timeout"
                                                             : "";
    long long mins = std::min(40320LL, std::max(1LL, s["timeout_minutes"].asInt()));
    if (s["warn_dm"].asBool()) {
        std::string extra = punishment == "ban"    ? " You have been banned."
                            : punishment == "kick" ? " You have been kicked."
                            : punishment == "timeout"
                                ? " You are timed out for " + std::to_string(mins) + " minute(s)."
                                : "";
        try {
            e_.rest.dm(uid, "\xE2\x9A\xA0\xEF\xB8\x8F **Auto Moderation \xE2\x80\x94 " + gname +
                                "**\nReason: " + reason + "\nStrike " + std::to_string(n) + "." + extra);
            done.push_back("warned in DM");
        } catch (const ApiError&) {
        }
    }
    Act base;
    base.gid = gid;
    base.uid = uid;
    base.reason = "AutoMod: " + reason;
    base.by = "\xF0\x9F\xA4\x96 AutoMod";
    base.source = "automod";
    base.dm = 0;
    try {
        if (punishment == "ban") {
            e_.mod.ban(base);
            done.push_back("BANNED");
            std::lock_guard<std::mutex> l(mu_);
            strikes_.erase(key);
        } else if (punishment == "kick") {
            e_.mod.kick(base);
            done.push_back("KICKED");
        } else if (punishment == "timeout") {
            base.seconds = mins * 60;
            e_.mod.timeout(base);
            done.push_back("timed out " + std::to_string(mins) + "m");
        }
    } catch (const Cancelled&) {
        throw;
    } catch (const std::exception&) {
        failed.push_back(punishment);
    }
    std::string uname = m["author"]["username"].asStr(), cname = ch.isObj() ? ch["name"].asStr() : "?";
    Json info = jobj({{"guild_id", gid},
                      {"guild", gname},
                      {"user", uname},
                      {"user_id", uid},
                      {"channel", cname},
                      {"reason", reason},
                      {"strike", n},
                      {"content", clip(m["content"].asStr(), 300)},
                      {"done", Json::array()},
                      {"failed", Json::array()}});
    for (auto& d : done)
        info["done"].push(d);
    for (auto& f : failed)
        info["failed"].push(f);
    e_.emit("automod", info);
    e_.logAction("\xF0\x9F\xA4\x96 AutoMod", gid,
                 uname + ": " + reason + " (strike " + std::to_string(n) + ") \xE2\x86\x92 " +
                     (done.empty() ? "nothing" : join(done, ", ")) +
                     (failed.empty() ? "" : " [failed: " + join(failed, ", ") + "]"));
    std::string ln = lower(trim(s["log_channel"].asStr()));
    if (!ln.empty() && ln[0] == '#')
        ln = ln.substr(1);
    // "Use the mod-log channel"
    if (ln.empty())
        ln = e_.mod.cfg(gid)["modlog_channel"].asStr();
    if (!ln.empty() && e_.cache.hasGuild(gid)) {
        for (const Json& t : e_.cache.textChannels(gid))
            if (lower(t["name"].asStr()) == ln || t["id"].text() == ln) {
                Json fields = jarr(
                    {jobj({{"name", "User"}, {"value", "<@" + uid + "> (`" + uid + "`)"}, {"inline", true}}),
                     jobj({{"name", "Channel"},
                           {"value", "<#" + m["channel_id"].text() + ">"},
                           {"inline", true}}),
                     jobj({{"name", "Strike"}, {"value", std::to_string(n)}, {"inline", true}}),
                     jobj({{"name", "Why it was caught"}, {"value", reason}})});
                if (!m["content"].asStr().empty())
                    fields.push(jobj({{"name", "Message"}, {"value", mod::shortText(m["content"].asStr())}}));
                fields.push(jobj({{"name", "Action"}, {"value", done.empty() ? "none" : join(done, ", ")}}));
                if (!failed.empty()) {
                    Json who = m["member"];
                    who["user"] = m["author"];
                    bool admin = hasPerm(e_.cache.perms(gid, who), P::ADMINISTRATOR);
                    fields.push(jobj(
                        {{"name", "Didn't work"},
                         {"value",
                          join(failed, ", ") +
                              (admin ? " (Discord doesn't let bots punish the owner or most admins)"
                                     : " (is the bot missing a permission, or is its role too low?)")}}));
                }
                try {
                    e_.rest.send(
                        t["id"].text(),
                        jobj({{"embeds",
                               jarr({jobj({{"title", "\xF0\x9F\xA4\x96 Auto Moderation"},
                                           {"color", 0xE74C3C},
                                           {"timestamp", isoUtc()},
                                           {"fields", fields},
                                           {"footer", jobj({{"text", "Vanguard Auto Moderation"}})}})})}}));
                } catch (const ApiError&) {
                }
                break;
            }
    }
}

// Raid
Raid::Raid(Engine& e) : e_(e) {
    const Json st = e.store.getGs("0", "raids"), pv = e.store.getGs("0", "lock_prev");
    for (size_t i = 0; i < st.keys().size(); i++) {
        until_[st.keys()[i]] = st.values()[i]["until"].asNum();
        if (st.values()[i]["locked"].asBool())
            locked_.insert(st.keys()[i]);
    }
    for (size_t i = 0; i < pv.keys().size(); i++)
        for (const auto& c : pv.values()[i].keys())
            prev_[pv.keys()[i]][c] = (int)pv.values()[i][c].asInt();
}

void Raid::saveState() {
    Json o = Json::object();
    {
        std::lock_guard<std::mutex> l(mu_);
        for (auto& kv : until_)
            o[kv.first] = jobj({{"until", kv.second}, {"locked", locked_.count(kv.first) > 0}});
    }
    e_.store.setGs("0", "raids", o);
}

void Raid::savePrev(const std::string& gid) {
    Json all = e_.store.getGs("0", "lock_prev");
    if (!all.isObj())
        all = Json::object();
    Json one = Json::object();
    for (auto& kv : prev_[gid])
        one[kv.first] = kv.second;
    if (one == all[gid] || (one.size() == 0 && !all.has(gid)))
        return;
    if (one.size())
        all[gid] = one;
    else
        all.erase(gid);
    e_.store.setGs("0", "lock_prev", all);
}

bool Raid::active(const std::string& gid) const {
    std::lock_guard<std::mutex> l(mu_);
    return until_.count(gid) > 0;
}

std::vector<std::string> Raid::activeGuilds() const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<std::string> v;
    for (auto& kv : until_)
        v.push_back(kv.first);
    return v;
}

std::map<std::string, int>& Raid::lockPrev(const std::string& gid) {
    return prev_[gid];
}

Json Raid::state(const std::string& gid) const {
    std::lock_guard<std::mutex> l(mu_);
    auto it = until_.find(gid);
    return jobj(
        {{"on", it != until_.end()},
         {"until", it != until_.end() ? it->second : 0.0},
         {"left", it != until_.end() ? (long long)std::max(0.0, std::round(it->second - nowSec())) : 0LL},
         {"locked", locked_.count(gid) > 0}});
}

std::string Raid::punish(const std::string& gid, const Json& member, const std::string& action,
                         const std::string& why) {
    // a bot an admin just invited is never punished
    if (member["user"]["bot"].asBool())
        return "";
    Act a;
    a.gid = gid;
    a.uid = member["user"]["id"].text();
    a.reason = "Vanguard Anti-Raid: " + why;
    a.by = "\xF0\x9F\x9B\xA1 Anti-Raid";
    a.source = "anti-raid";
    try {
        if (action == "ban")
            e_.mod.ban(a);
        else if (action == "timeout") {
            a.seconds = 86400;
            e_.mod.timeout(a);
        } else if (action == "kick")
            e_.mod.kick(a);
        else
            return "";
        return action;
    } catch (const Cancelled&) {
        throw;
    } catch (const std::exception& e) {
        e_.log("warn",
               "Anti-Raid couldn't " + action + " " + member["user"]["username"].asStr() + ": " + e.what());
        return "";
    }
}

void Raid::onJoin(const Json& d) {
    std::string gid = d["guild_id"].text();
    Json cfg = e_.mod.cfg(gid);
    const Json& ar = cfg["antiraid"];
    double now = nowSec();
    std::string punished;
    std::string uid = d["user"]["id"].text();
    if (ar["enabled"].asBool()) {
        std::vector<double> times;
        {
            std::lock_guard<std::mutex> l(mu_);
            auto& t = joins_[gid];
            if (!d["user"]["bot"].asBool())
                t.push_back(now);
            t.erase(std::remove_if(t.begin(), t.end(), [&](double x) { return now - x >= 3600; }), t.end());
            if (t.size() > 200)
                t.erase(t.begin(), t.end() - 200);
            times = t;
        }
        long long minAge = ar["min_age_days"].asInt();
        if (minAge > 0 && mod::accountAgeDays(uid) < (double)minAge)
            punished = punish(gid, d, ar["age_action"].asStr(),
                              "account is younger than " + std::to_string(minAge) + " day(s)");
        if (punished.empty() && !active(gid) &&
            mod::raidTriggered(times, now, ar["joins"].asInt(), ar["seconds"].asInt()))
            start(gid, ar["raid_minutes"].asInt(),
                  std::to_string(ar["joins"].asInt()) + "+ joins in " +
                      std::to_string(ar["seconds"].asInt()) + "s",
                  ar["lockdown"].asBool());
    }
    if (punished.empty() && active(gid) && ar["action"].asStr() != "alert only")
        punished = punish(gid, d, ar["action"].asStr(), "server is in raid mode");
    // gone - no welcome
    if (punished == "kick" || punished == "ban")
        return;
    std::string gname;
    std::string owner;
    long long count = 0;
    size_t nc = 0, nr = 0;
    bool have = e_.cache.guildBasics(gid, gname, owner, count, nc, nr);
    const Json& wl = cfg["welcome"];
    if (wl["enabled"].asBool() && have) {
        std::vector<std::pair<std::string, std::string>> vals = {{"user", d["user"]["username"].asStr()},
                                                                 {"mention", "<@" + uid + ">"},
                                                                 {"server", gname},
                                                                 {"count", std::to_string(count)},
                                                                 {"id", uid}};
        std::string wch = wl["channel"].asStr();
        if (!wch.empty() && e_.cache.channel(gid, wch).isObj()) {
            try {
                e_.rest.send(wch, jobj({{"content", mod::render(wl["message"].asStr(), vals)},
                                        {"allowed_mentions", jobj({{"users", jarr({uid})}})}}));
            } catch (const ApiError& e) {
                e_.log("warn", std::string("Welcome message failed: ") + e.what());
            }
        }
        if (wl["dm"].asBool()) {
            try {
                e_.rest.dm(uid, mod::render(wl["dm_message"].asStr(), vals));
            } catch (const ApiError&) {
            }
        }
    }
    const Json& ro = cfg["autorole"];
    if (ro["enabled"].asBool() && !ro["role"].asStr().empty()) {
        // one role by name (older settings), or a list of ids
        std::vector<std::string> want{ro["role"].asStr()};
        if (!e_.cache.findRole(gid, want[0]).isObj())
            want = splitList(want[0]);
        Json got = d["roles"].isArr() ? d["roles"] : Json::array();
        for (const std::string& w : want) {
            Json role = e_.cache.role(gid, w);
            if (!role.isObj())
                role = e_.cache.findRole(gid, w);
            if (!role.isObj())
                continue;
            try {
                e_.rest.addRole(gid, uid, role["id"].text(), "Vanguard auto-role");
                got.push(role["id"].text());
                e_.cache.setMemberRoles(gid, uid, got);
            } catch (const ApiError& e) {
                e_.log("warn", std::string("Auto-role failed: ") + e.what());
            }
        }
    }
}

void Raid::onLeave(const Json& d) {
    std::string gid = d["guild_id"].text();
    Json cfg = e_.mod.cfg(gid);
    const Json& wl = cfg["welcome"];
    std::string gname, owner;
    long long count = 0;
    size_t nc = 0, nr = 0;
    if (!(wl["enabled"].asBool() && wl["leave_enabled"].asBool() && !wl["channel"].asStr().empty() &&
          e_.cache.guildBasics(gid, gname, owner, count, nc, nr) &&
          e_.cache.channel(gid, wl["channel"].asStr()).isObj()))
        return;
    try {
        e_.rest.send(wl["channel"].asStr(),
                     jobj({{"content",
                            mod::render(wl["leave_message"].asStr(), {{"user", d["user"]["username"].asStr()},
                                                                      {"server", gname},
                                                                      {"count", std::to_string(count)},
                                                                      {"id", d["user"]["id"].text()}})},
                           {"allowed_mentions", jobj({{"parse", Json::array()}})}}));
    } catch (const ApiError&) {
    }
}

Json Raid::start(const std::string& gid, long long minutes, const std::string& why, bool lock,
                 const std::string& by) {
    minutes = std::max(1LL, minutes);
    {
        std::lock_guard<std::mutex> l(mu_);
        until_[gid] = nowSec() + (double)minutes * 60;
    }
    saveState();
    std::string gname = e_.mod.guildName(gid);
    e_.emit("raid",
            jobj({{"guild_id", gid}, {"guild", gname}, {"on", true}, {"why", why}, {"minutes", minutes}}));
    e_.logAction(by, gid, "RAID MODE ON (" + std::to_string(minutes) + "m) \xE2\x80\x94 " + why);
    if (lock) {
        long long count = 0;
        try {
            count = e_.mod.lockdown(gid, true, by)["count"].asInt();
        } catch (const std::exception&) {
        }
        {
            std::lock_guard<std::mutex> l(mu_);
            locked_.insert(gid);
        }
        saveState();
        e_.log("warn", "RAID locked " + std::to_string(count) + " channel(s) in " + gname);
    }
    e_.mod.postModlog(gid, jobj({{"case_no", "\xE2\x80\x94"},
                                 {"action", "raid"},
                                 {"user_name", "Anti-Raid"},
                                 {"user_id", "0"},
                                 {"moderator", by},
                                 {"reason", "Raid mode ON \xE2\x80\x94 " + why},
                                 {"duration", std::to_string(minutes) + "m"}}));
    return jobj({{"ok", true}, {"text", "Raid mode is ON for " + std::to_string(minutes) + " minute(s)."}});
}

Json Raid::end(const std::string& gid, const std::string& why, const std::string& by) {
    bool was, wasLocked;
    // old joins don't count again
    {
        std::lock_guard<std::mutex> l(mu_);
        was = until_.erase(gid) > 0;
        wasLocked = locked_.erase(gid) > 0;
        joins_.erase(gid);
    }
    if (was)
        saveState();
    e_.emit("raid", jobj({{"guild_id", gid},
                          {"guild", e_.mod.guildName(gid)},
                          {"on", false},
                          {"why", why},
                          {"minutes", 0}}));
    if (wasLocked) {
        try {
            e_.mod.lockdown(gid, false, by);
        } catch (const std::exception&) {
        }
    }
    if (was) {
        e_.logAction(by, gid, "RAID MODE OFF \xE2\x80\x94 " + why);
        e_.mod.postModlog(gid, jobj({{"case_no", "\xE2\x80\x94"},
                                     {"action", "unban"},
                                     {"user_name", "Anti-Raid"},
                                     {"user_id", "0"},
                                     {"moderator", by},
                                     {"reason", "Raid mode OFF \xE2\x80\x94 " + why}}));
    }
    return jobj({{"ok", true}, {"text", "Raid mode is OFF."}});
}

void Raid::tick() {
    std::vector<std::string> due;
    double now = nowSec();
    // a locked server is only unlocked once the bot can see its channels
    {
        std::lock_guard<std::mutex> l(mu_);
        for (auto& kv : until_)
            if (now >= kv.second && (!locked_.count(kv.first) || e_.cache.hasGuild(kv.first)))
                due.push_back(kv.first);
    }
    for (auto& g : due)
        end(g);
}

}  // namespace vg
