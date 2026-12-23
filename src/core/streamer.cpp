// streamer.cpp - Streamer Mode: the "I'm live" post, the card with all your links, and single link cards.
#include "streamer.h"
#include <algorithm>
#include <cctype>
#include "bot.h"
#include "modutil.h"

namespace vg {
using namespace modutil;

namespace streamer {

static bool under(const std::string& host, const std::string& domain) {
    return host == domain || endsWith(host, "." + domain);
}

std::string cleanUrl(const std::string& typed) {
    std::string t = trim(typed);
    if (t.empty() || t.size() > 500)
        return "";
    std::string low = lower(t);
    if (startsWith(low, "https://"))
        t = "https://" + t.substr(8);
    else if (startsWith(low, "http://"))
        t = "http://" + t.substr(7);
    else if (t.find("://") == std::string::npos)
        t = "https://" + t;
    else
        return "";
    for (unsigned char c : t)
        if (c <= ' ' || c == 127 || c == '<' || c == '>' || c == '"' || c == '`' || c == '\\')
            return "";
    size_t from = t.find("://") + 3, to = t.find_first_of("/?#", from);
    std::string host = t.substr(from, to == std::string::npos ? std::string::npos : to - from);
    // a port is fine, a name and password in front of the address is not
    size_t colon = host.find(':');
    if (colon != std::string::npos) {
        std::string port = host.substr(colon + 1);
        if (port.empty() || port.size() > 5 || !allDigits(port))
            return "";
        host = host.substr(0, colon);
    }
    size_t dot = host.rfind('.');
    if (dot == std::string::npos || dot == 0 || dot + 2 >= host.size() ||
        host.find("..") != std::string::npos)
        return "";
    for (unsigned char c : host)
        if (!std::isalnum(c) && c != '.' && c != '-')
            return "";
    return t;
}

std::string hostOf(const std::string& url) {
    size_t from = url.find("://");
    if (from == std::string::npos)
        return "";
    from += 3;
    size_t to = url.find_first_of("/?#:", from);
    std::string h = lower(url.substr(from, to == std::string::npos ? std::string::npos : to - from));
    return startsWith(h, "www.") ? h.substr(4) : h;
}

Site siteOf(const std::string& url) {
    static const struct {
        const char *domain, *name;
        long long colour;
    } sites[] = {{"twitch.tv", "Twitch", 0x9146FF},      {"youtube.com", "YouTube", 0xFF0033},
                 {"youtu.be", "YouTube", 0xFF0033},      {"kick.com", "Kick", 0x53FC18},
                 {"tiktok.com", "TikTok", 0xFE2C55},     {"instagram.com", "Instagram", 0xE1306C},
                 {"facebook.com", "Facebook", 0x1877F2}, {"x.com", "X", 0x8899A6},
                 {"twitter.com", "X", 0x8899A6},         {"spotify.com", "Spotify", 0x1DB954},
                 {"discord.gg", "Discord", 0x5865F2}};

    std::string h = hostOf(url);
    for (const auto& s : sites)
        if (under(h, s.domain))
            return {s.name, s.colour};
    return {"", PURPLE};
}

/// the letters, digits, - and _ at the start of s
static std::string word(const std::string& s) {
    size_t n = 0;
    while (n < s.size() && (std::isalnum((unsigned char)s[n]) || s[n] == '_' || s[n] == '-'))
        n++;
    return s.substr(0, n);
}

std::string picture(const std::string& url) {
    std::string h = hostOf(url);
    size_t slash = url.find('/', url.find("://") + 3);
    std::string path = slash == std::string::npos ? "" : url.substr(slash + 1);
    if (h == "twitch.tv" || h == "m.twitch.tv") {
        std::string who = lower(word(path)), rest = path.substr(std::min(path.size(), who.size()));
        // only a plain channel link has a live picture
        if (who.empty() || !(rest.empty() || rest == "/" || rest[0] == '?'))
            return "";
        return "https://static-cdn.jtvnw.net/previews-ttv/live_user_" + who + "-1280x720.jpg";
    }
    std::string id;
    if (h == "youtu.be")
        id = word(path);
    else if (under(h, "youtube.com")) {
        size_t v = path.find("?v=");
        if (v == std::string::npos)
            v = path.find("&v=");
        if (startsWith(path, "watch") && v != std::string::npos)
            id = word(path.substr(v + 3));
        else if (startsWith(path, "live/"))
            id = word(path.substr(5));
        else if (startsWith(path, "shorts/"))
            id = word(path.substr(7));
    }
    return id.size() == 11 ? "https://i.ytimg.com/vi/" + id + "/hqdefault.jpg" : "";
}

long long colourOf(const std::string& name, const std::string& url) {
    static const std::pair<const char*, long long> all[] = {{"purple", 0x9146FF}, {"red", RED},
                                                            {"green", GREEN},     {"blue", BLUE},
                                                            {"orange", 0xFF8A3D}, {"pink", 0xFF5FA2}};
    for (const auto& c : all)
        if (name == c.first)
            return c.second;
    return siteOf(url).colour;
}

std::string lasted(double seconds) {
    long long m = std::max(1LL, (long long)(seconds / 60.0));
    if (m < 60)
        return std::to_string(m) + "m";
    return std::to_string(m / 60) + "h" + (m % 60 ? " " + std::to_string(m % 60) + "m" : "");
}

static Json linkBtn(const std::string& url, const std::string& label) {
    return jobj({{"type", 2}, {"style", 5}, {"label", clip(label, 76)}, {"url", url}});
}

static std::string nameOf(const Json& cfg) {
    return cfg["name"].asStr().empty() ? "Your streamer" : cfg["name"].asStr();
}

static Json field(const std::string& name, const std::string& value) {
    return jobj({{"name", name}, {"value", clip(value, 200)}, {"inline", true}});
}

Json livePost(const Json& cfg, const std::string& titleIn, const std::string& gameIn,
              const std::string& roleId) {
    std::string url = cfg["url"].asStr(), name = nameOf(cfg);
    std::string title = titleIn.empty() ? cfg["title"].asStr() : titleIn;
    std::string game = gameIn.empty() ? cfg["game"].asStr() : gameIn;
    std::string site = siteOf(url).name;
    Json e = jobj({{"author", jobj({{"name", clip(name + " is live!", 250)}})},
                   {"title", clip(title.empty() ? "Come and watch" : title, 250)},
                   {"url", url},
                   {"color", colourOf(cfg["colour"].asStr(), url)},
                   {"timestamp", isoUtc()}});
    if (!cfg["text"].asStr().empty())
        e["description"] = cfg["text"];
    Json f = Json::array();
    if (!game.empty())
        f.push(field("Playing", game));
    if (!site.empty())
        f.push(field("Watch on", site));
    if (f.size())
        e["fields"] = f;
    std::string pic = cfg["image"].asStr();
    if (pic.empty()) {
        pic = picture(url);
        // a new address each time, or Discord shows the picture of the last stream
        if (startsWith(pic, "https://static-cdn"))
            pic += "?t=" + std::to_string((long long)nowSec());
    }
    if (!pic.empty())
        e["image"] = jobj({{"url", pic}});
    std::string ping;
    Json may = noPings();
    if (cfg["everyone"].asBool()) {
        ping = "@everyone ";
        may = jobj({{"parse", jarr({"everyone"})}});
    } else if (!roleId.empty()) {
        ping = "<@&" + roleId + "> ";
        may = jobj({{"parse", Json::array()}, {"roles", jarr({roleId})}});
    }
    return jobj({{"content", ping + "**" + name + "** is live now!"},
                 {"embeds", jarr({e})},
                 {"allowed_mentions", may},
                 {"components", jarr({row({linkBtn(url, cfg["button"].asStr())})})}});
}

Json endedPost(const Json& cfg, const Json& live, double now) {
    std::string url = live["url"].asStr(), name = nameOf(cfg), title = live["title"].asStr();
    Json e = jobj({{"author", jobj({{"name", clip(name + " was live", 250)}})},
                   {"title", clip(title.empty() ? "Stream ended" : title, 250)},
                   {"url", url},
                   {"description", "The stream is over. Thanks for watching!"},
                   {"color", 0x747F8D},
                   {"fields", jarr({field("Streamed for", lasted(now - live["since"].asNum()))})}});
    if (!live["game"].asStr().empty())
        e["fields"].push(field("Played", live["game"].asStr()));
    return jobj({{"content", "**" + name + "** was live."},
                 {"embeds", jarr({e})},
                 {"allowed_mentions", noPings()},
                 {"components", jarr({row({linkBtn(url, "Visit the channel")})})}});
}

Json linksPost(const Json& cfg) {
    std::string list;
    std::vector<Json> line;
    Json rows = Json::array();
    for (const Json& x : cfg["items"].arr()) {
        list += "**" + x["name"].asStr() + "** \xE2\x80\xA2 " + hostOf(x["url"].asStr()) + "\n";
        line.push_back(linkBtn(x["url"].asStr(), x["name"].asStr()));
        if (line.size() == 5) {
            rows.push(row(line));
            line.clear();
        }
    }
    if (!line.empty())
        rows.push(row(line));
    Json e = jobj(
        {{"title", clip(cfg["name"].asStr().empty() ? "My links" : cfg["name"].asStr() + "'s links", 250)},
         {"description", clip(list, 3900)},
         {"color", colourOf(cfg["colour"].asStr(), cfg["url"].asStr())}});
    return jobj({{"embeds", jarr({e})}, {"components", rows}, {"allowed_mentions", noPings()}});
}

Json linkPost(const std::string& url, const std::string& title, const std::string& text) {
    Site s = siteOf(url);
    Json e =
        jobj({{"title", clip(title.empty() ? hostOf(url) : title, 250)}, {"url", url}, {"color", s.colour}});
    if (!text.empty())
        e["description"] = clip(text, 3900);
    if (!s.name.empty())
        e["author"] = jobj({{"name", s.name}});
    std::string pic = picture(url);
    if (!pic.empty())
        e["image"] = jobj({{"url", pic}});
    return jobj({{"embeds", jarr({e})},
                 {"allowed_mentions", noPings()},
                 {"components", jarr({row({linkBtn(url, s.name.empty() ? "Open" : "Open on " + s.name)})})}});
}

}  // namespace streamer

// What the bot does with them
static void needOn(const Json& c) {
    if (!c["enabled"].asBool())
        throw UserError("Streamer Mode is switched off in this server. Switch it on in Vanguard and save.");
    std::string miss = modules::missing("streamer", c);
    if (!miss.empty())
        throw UserError(miss);
}

static void needLink(const std::string& url) {
    if (streamer::cleanUrl(url).empty())
        throw UserError("\xE2\x80\x9C" + clip(url, 80) +
                        "\xE2\x80\x9D is not a link. It should look like https://twitch.tv/yourname");
}

Json Modules::live(const std::string& gid) const {
    Json l = e_.store.getGs(gid, "streamlive");
    return jobj({{"live", l.isObj()},
                 {"since", l["since"].asNum()},
                 {"channel", l["channel"].asStr()},
                 {"title", l["title"].asStr()}});
}

Json Modules::goLive(const std::string& gid, const std::string& title, const std::string& game,
                     const std::string& by) {
    // two quick presses must not post twice
    std::lock_guard<std::mutex> one(liveMu_);
    e_.needPremium("streamer");
    Json c = cfg(gid, "streamer");
    needOn(c);
    needLink(c["url"].asStr());
    Json ch = e_.cache.channel(gid, c["channel"].asStr());
    if (!ch.isObj())
        throw UserError("The channel for live posts doesn't exist any more. Pick another one.");
    std::string role;
    if (!c["ping"].asStr().empty()) {
        role = e_.cache.findRole(gid, c["ping"].asStr())["id"].text();
        if (role.empty())
            throw UserError("The role to ping doesn't exist any more. Pick another one.");
    }
    Json old = e_.store.getGs(gid, "streamlive");
    if (old.isObj()) {
        if (nowSec() - old["since"].asNum() < 60)
            throw UserError("You went live a moment ago - it is already posted.");
        // forgot to end the last one
        finishLive(gid, c, old);
    }
    Json sent = e_.rest.send(ch["id"].text(), streamer::livePost(c, trim(title), trim(game), role));
    e_.store.setGs(gid, "streamlive",
                   jobj({{"channel", ch["id"].text()},
                         {"message", sent["id"].text()},
                         {"since", nowSec()},
                         {"url", c["url"]},
                         {"title", trim(title).empty() ? c["title"] : Json(trim(title))},
                         {"game", trim(game).empty() ? c["game"] : Json(trim(game))}}));
    e_.logAction(by, gid, "LIVE posted in #" + ch["name"].asStr());
    return jobj({{"ok", true}, {"text", "You're live! Posted in #" + ch["name"].asStr() + "."}});
}

void Modules::finishLive(const std::string& gid, const Json& c, const Json& live) {
    try {
        e_.rest.editMessage(live["channel"].asStr(), live["message"].asStr(),
                            streamer::endedPost(c, live, nowSec()));
    } catch (const ApiError& ex) {
        // somebody deleted the post or its channel: nothing left to change
        if (ex.status != 404 && ex.status != 403)
            throw;
    }
    e_.store.setGs(gid, "streamlive", Json());
}

Json Modules::endLive(const std::string& gid, const std::string& by) {
    std::lock_guard<std::mutex> one(liveMu_);
    Json live = e_.store.getGs(gid, "streamlive");
    if (!live.isObj())
        throw UserError("You are not live right now.");
    finishLive(gid, cfg(gid, "streamer"), live);
    std::string t = streamer::lasted(nowSec() - live["since"].asNum());
    e_.logAction(by, gid, "LIVE ended after " + t);
    return jobj({{"ok", true}, {"text", "Stream ended after " + t + ". The post is updated."}});
}

Json Modules::streamLinks(const std::string& gid) const {
    e_.needPremium("streamer");
    Json c = cfg(gid, "streamer");
    needOn(c);
    if (c["items"].size() == 0)
        throw UserError("No links are saved yet. Add them on the Streamer Mode page.");
    for (const Json& x : c["items"].arr())
        needLink(x["url"].asStr());
    return streamer::linksPost(c);
}

Json Modules::postLink(const std::string& gid, const std::string& cid, const std::string& typed,
                       const std::string& title, const std::string& text, const std::string& by) {
    e_.needPremium("streamer");
    needLink(typed);
    std::string url = streamer::cleanUrl(typed);
    std::string where = e_.cache.channel(gid, cid)["name"].asStr();
    e_.rest.send(cid, streamer::linkPost(url, trim(title), trim(text)));
    e_.logAction(by, gid, "LINK posted in #" + where + ": " + clip(url, 100));
    return jobj({{"ok", true}, {"text", "Posted in #" + where + "."}});
}

}  // namespace vg
