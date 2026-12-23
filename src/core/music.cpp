#include "music.h"
#include <algorithm>
#include <random>
#include "bot.h"
#include "crypto.h"
#include "modutil.h"
#include "player.h"

namespace vg {
using namespace modutil;

static const std::vector<std::string> kMusicFiles = {".mp3", ".wav", ".flac", ".m4a", ".aac",
                                                     ".wma", ".mp4", ".ogg",  ".opus"};
static const size_t kMaxFiles = 20000, kMaxStations = 100;

Music::Music(Engine& e) : e_(e) {}

Music::~Music() {
    stopAll();
}

// The library
static std::string idOf(const std::string& source) {
    return hexEncode(sha256(source)).substr(0, 16);
}

/// "C:\Music\03 - My Song.mp3" -> "My Song"; other names are left alone
static std::string titleOf(const std::string& path) {
    std::string n = baseName(path);
    size_t dot = n.rfind('.');
    if (dot != std::string::npos && dot > 0)
        n.resize(dot);
    size_t i = 0;
    while (i < n.size() && i < 3 && isdigit((unsigned char)n[i]))
        i++;
    size_t j = i;
    while (j < n.size() && (n[j] == ' ' || n[j] == '-' || n[j] == '.' || n[j] == '_'))
        j++;
    // "99 Luftballons" keeps its number
    if (i > 0 && j > i && (n.find('-', i) < j || n[i] == '.'))
        n = n.substr(j);
    std::replace(n.begin(), n.end(), '_', ' ');
    n = trim(n);
    return n.empty() ? baseName(path) : clip(n, 150);
}

Json Music::saved() const {
    Json s = e_.getG("music", Json::object());
    if (!s.isObj())
        s = Json::object();
    if (!s["stations"].isArr())
        s["stations"] = Json::array();
    return s;
}

std::vector<Music::Entry> Music::entries() {
    Json s = saved();
    std::string folder = s["folder"].asStr();
    std::vector<Entry> all;
    for (const Json& x : s["stations"].arr())
        all.push_back({idOf(x["url"].asStr()), {x["name"].asStr(), x["url"].asStr(), true, ""}});
    std::lock_guard<std::mutex> l(libMu_);
    if (scanned_ != folder) {
        files_.clear();
        if (!folder.empty())
            for (const std::string& f : findFiles(folder, kMusicFiles, kMaxFiles))
                files_.push_back({idOf(f), {titleOf(f), f, false, ""}});
        scanned_ = folder;
    }
    all.insert(all.end(), files_.begin(), files_.end());
    return all;
}

void Music::rescan() {
    std::lock_guard<std::mutex> l(libMu_);
    scanned_.clear();
}

void Music::setFolder(const std::string& path) {
    Json s = saved();
    s["folder"] = path;
    e_.setG("music", s);
    rescan();
}

void Music::addStation(const std::string& nameIn, const std::string& urlIn) {
    std::string name = clip(trim(nameIn), 80), url = trim(urlIn);
    if (name.empty())
        throw UserError("Give the station a name.");
    if (!(startsWith(url, "http://") || startsWith(url, "https://")) || url.size() > 500 ||
        url.find_first_of(" \r\n\t") != std::string::npos)
        throw UserError("That is not a station's address. It starts with http:// or https://.");
    if (containsCI(url, "youtube.com") || containsCI(url, "youtu.be") || containsCI(url, "spotify.com") ||
        containsCI(url, "soundcloud.com"))
        throw UserError(
            "YouTube, Spotify and SoundCloud don't allow bots to play their music. Use a radio station's MP3 "
            "address, or your own files.");
    Json s = saved();
    if (s["stations"].size() >= kMaxStations)
        throw UserError("That's the most there can be: 100 stations.");
    for (const Json& x : s["stations"].arr())
        if (x["url"].asStr() == url)
            throw UserError("You already have that station.");
    s["stations"].push(jobj({{"name", name}, {"url", url}}));
    e_.setG("music", s);
}

void Music::removeStation(const std::string& id) {
    Json s = saved();
    std::vector<Json>& v = s["stations"].arrMut();
    v.erase(std::remove_if(v.begin(), v.end(), [&](const Json& x) { return idOf(x["url"].asStr()) == id; }),
            v.end());
    e_.setG("music", s);
}

/// every word has to be in the title; titles that start with the text come first
std::vector<Music::Entry> Music::matches(const std::string& text) {
    std::string want = lower(trim(text));
    std::vector<std::string> parts;
    for (const std::string& w : split(want, ' '))
        if (!w.empty())
            parts.push_back(w);
    std::vector<Entry> exact, start, rest;
    for (Entry& x : entries()) {
        std::string t = lower(x.track.title);
        bool all = true;
        for (const std::string& w : parts)
            all = all && contains(t, w);
        if (!all)
            continue;
        (t == want ? exact : startsWith(t, want) ? start : rest).push_back(std::move(x));
    }
    exact.insert(exact.end(), start.begin(), start.end());
    exact.insert(exact.end(), rest.begin(), rest.end());
    return exact;
}

Json Music::library(const std::string& search, size_t max) {
    std::vector<Entry> found = matches(search);
    Json rows = Json::array();
    for (size_t i = 0; i < found.size() && i < max; i++)
        rows.push(jobj({{"id", found[i].id},
                        {"title", found[i].track.title},
                        {"radio", found[i].track.radio},
                        {"url", found[i].track.radio ? found[i].track.source : ""}}));
    return jobj({{"folder", saved()["folder"].asStr()}, {"count", found.size()}, {"rows", rows}});
}

Track Music::find(const std::string& what) {
    std::string t = trim(what);
    for (const Entry& x : entries())
        if (x.id == t)
            return x.track;
    std::vector<Entry> m = t.empty() ? std::vector<Entry>() : matches(t);
    if (m.empty())
        throw UserError("There is no song or station like \xE2\x80\x9C" + clip(t, 80) +
                        "\xE2\x80\x9D. Pick one from the list that opens while you type.");
    return m[0].track;
}

Json Music::suggestions(const std::string& typed) {
    Json out = Json::array();
    for (const Entry& x : matches(typed)) {
        if (out.size() >= 25)
            break;
        // Discord allows 100 characters
        out.push(jobj({{"name", (x.track.radio ? "\xF0\x9F\x93\xBB " : "") + clip(x.track.title, 90)},
                       {"value", x.id}}));
    }
    return out;
}

// Playing
std::shared_ptr<Player> Music::player(const std::string& gid) {
    std::lock_guard<std::mutex> l(mu_);
    std::shared_ptr<Player>& p = players_[gid];
    if (!p)
        p.reset(new Player(e_, gid));
    return p;
}

std::shared_ptr<Player> Music::existing(const std::string& gid) {
    std::lock_guard<std::mutex> l(mu_);
    auto it = players_.find(gid);
    return it == players_.end() ? nullptr : it->second;
}

void Music::stopAll() {
    std::map<std::string, std::shared_ptr<Player>> all;
    {
        std::lock_guard<std::mutex> l(mu_);
        all.swap(players_);
    }
}

void Music::checkChannel(const std::string& gid, const std::string& cid) {
    if (!e_.gatewayWanted())
        throw UserError("Start the bot first.");
    Json c = e_.cache.channel(gid, cid);
    if (c["type"].asInt() == 13)
        throw UserError("Stage channels don't work. Pick an ordinary voice channel.");
    if (c["type"].asInt() != 2)
        throw UserError("Pick a voice channel.");
    Json me = e_.cache.member(gid, e_.cache.me()["id"].text());
    // without the member there is nothing to check; Discord will say no by itself
    if (!me.isObj())
        return;
    uint64_t can = e_.cache.perms(gid, me, cid);
    for (const auto& need : {std::make_pair(P::VIEW_CHANNEL, "View Channel"),
                             std::make_pair(P::CONNECT, "Connect"), std::make_pair(P::SPEAK, "Speak")})
        if (!hasPerm(can, need.first))
            throw UserError("The bot needs the permission \xE2\x80\x9C" + std::string(need.second) +
                            "\xE2\x80\x9D in \xE2\x80\x9C" + c["name"].asStr() + "\xE2\x80\x9D.");
    long long limit = c["user_limit"].asInt();
    if (limit > 0 && (long long)e_.cache.inVoice(gid, cid).size() >= limit &&
        !hasPerm(can, P::MOVE_MEMBERS) && e_.cache.voiceChannel(gid, e_.cache.me()["id"].text()) != cid)
        throw UserError("\xE2\x80\x9C" + c["name"].asStr() + "\xE2\x80\x9D is full.");
}

std::string Music::play(const std::string& gid, const std::string& cid, const std::vector<Track>& tracks,
                        bool next) {
    e_.needPremium("music");
    if (tracks.empty())
        throw UserError("There is nothing to play.");
    checkChannel(gid, cid);
    std::shared_ptr<Player> p = player(gid);
    size_t place = p->add(tracks, next);
    p->join(cid);
    p->pause(false);
    if (tracks.size() > 1)
        return "Added " + std::to_string(tracks.size()) + " songs.";
    std::string t = "\xE2\x80\x9C" + tracks[0].title + "\xE2\x80\x9D";
    return place == 0 ? "Playing " + t + "."
                      : "Added " + t + ", number " + std::to_string(place) + " in the queue.";
}

std::string Music::playAll(const std::string& gid, const std::string& cid, const std::string& by) {
    std::vector<Track> all;
    for (const Entry& x : entries())
        if (!x.track.radio) {
            all.push_back(x.track);
            all.back().by = by;
        }
    if (all.empty())
        throw UserError("There are no songs in your music folder.");
    std::shuffle(all.begin(), all.end(), std::mt19937(std::random_device{}()));
    if (all.size() > 1000)
        all.resize(1000);
    return play(gid, cid, all);
}

std::string Music::control(const std::string& gid, const std::string& what, const Json& v) {
    if (what == "volume") {
        int n = (int)std::max(0LL, std::min(200LL, v.asInt()));
        player(gid)->setVolume(n);
        return "Volume " + std::to_string(n) + "%.";
    }
    if (what == "loop") {
        std::string how = v.asStr();
        player(gid)->setLoop(how == "song" ? Player::Song : how == "queue" ? Player::Queue : Player::Off);
        return how == "song"    ? "This song repeats."
               : how == "queue" ? "The whole queue repeats."
                                : "Nothing repeats.";
    }
    std::shared_ptr<Player> p = existing(gid);
    if (what == "leave") {
        if (p)
            p->leave();
        return "Left the voice channel.";
    }
    if (!p || !p->playing())
        throw UserError("Nothing is playing.");
    if (what == "pause" || what == "resume" || what == "toggle") {
        bool on = what == "pause" || (what == "toggle" && !p->paused() && !p->channel().empty());
        p->pause(on);
        return on ? "Paused." : "Playing on.";
    }
    if (what == "skip") {
        p->skip();
        return "Skipped.";
    }
    if (what == "stop") {
        p->stop();
        return "Stopped, and the queue is empty.";
    }
    if (what == "shuffle") {
        p->shuffle();
        return "The queue is mixed.";
    }
    if (what == "clear") {
        p->clear();
        return "The queue is empty.";
    }
    if (what == "remove" || what == "first") {
        size_t i = (size_t)std::max(0LL, v.asInt());
        if (!(what == "remove" ? p->remove(i) : p->first(i)))
            throw UserError("That song isn't in the queue any more.");
        return what == "remove" ? "Taken out of the queue." : "That one is next.";
    }
    throw UserError("The music player doesn't know that.");
}

Json Music::state(const std::string& gid) {
    if (std::shared_ptr<Player> p = existing(gid)) {
        Json s = p->state();
        s["channel_name"] = e_.cache.channel(gid, s["channel"].asStr())["name"].asStr();
        return s;
    }
    Json s = e_.store.getGs(gid, "music.state");
    return jobj({{"channel", ""},
                 {"channel_name", ""},
                 {"connected", false},
                 {"now", Json()},
                 {"queue", Json::array()},
                 {"waiting", 0},
                 {"paused", false},
                 {"alone", false},
                 {"volume", mod::clampNum(s["volume"], 60, 0, 200)},
                 {"loop", s["loop"].asStr().empty() ? "off" : s["loop"].asStr()},
                 {"note", ""}});
}

static std::string clockText(double sec) {
    long long s = (long long)sec;
    return s >= 3600 ? fmt("%lld:%02lld:%02lld", s / 3600, s / 60 % 60, s % 60)
                     : fmt("%lld:%02lld", s / 60, s % 60);
}

Json Music::card(const std::string& gid) {
    Json s = state(gid), now = s["now"];
    std::string text;
    if (!now.isObj())
        text = "Nothing is playing. Use `/play` to start something.";
    else {
        text = "**" + now["title"].asStr() + "**\n";
        if (!now["song"].asStr().empty())
            text += now["song"].asStr() + "\n";
        if (now["radio"].asBool())
            text += "Radio";
        else {
            text += clockText(now["at"].asNum());
            if (now["length"].asNum() > 0)
                text += " / " + clockText(now["length"].asNum());
        }
        if (s["paused"].asBool())
            text += " \xC2\xB7 paused";
        if (!now["by"].asStr().empty())
            text += " \xC2\xB7 from " + now["by"].asStr();
    }
    std::string list;
    for (size_t i = 0; i < s["queue"].size() && i < 10; i++)
        list += std::to_string(i + 1) + ". " + clip(s["queue"].at(i)["title"].asStr(), 80) + "\n";
    if (s["waiting"].asInt() > 10)
        list += "and " + std::to_string(s["waiting"].asInt() - 10) + " more";
    Json em = embed("\xF0\x9F\x8E\xB5 Music", PURPLE,
                    {{"Up next", trim(list)},
                     {"Volume", s["volume"].text() + "%"},
                     {"Repeat", s["loop"].asStr() == "off" ? "" : s["loop"].asStr()}},
                    text);
    Json out = jobj({{"embeds", jarr({em})}, {"allowed_mentions", noPings()}});
    if (now.isObj())
        out["components"] = jarr({row({btn("vg:music:toggle", s["paused"].asBool() ? "Play" : "Pause", 1),
                                       btn("vg:music:skip", "Skip", 2), btn("vg:music:stop", "Stop", 4)})});
    return out;
}

// From Discord
std::string Music::command(const std::string& gid, const Json& member, const std::string& what,
                           const Json& value) {
    e_.needPremium("music");
    Json c = e_.modules.cfg(gid, "music");
    if (!c["enabled"].asBool())
        throw UserError("Music is not switched on in this server.");
    std::string uid = member["user"]["id"].text(), who = c[what == "play" ? "choose" : "control"].asStr();
    bool staff = hasPerm(member["permissions"], P::MANAGE_GUILD) || uid == e_.cache.ownerId(gid);
    bool dj = !c["dj"].asStr().empty() && hasRole(member, c["dj"].asStr());
    if (!staff && !dj && who != "everyone") {
        bool mods = who == "moderators" && hasPerm(member["permissions"], P::MANAGE_MESSAGES);
        if (!mods)
            throw UserError(c["dj"].asStr().empty()
                                ? "Only moderators can do that here."
                                : "Only people with the role <@&" + c["dj"].asStr() + "> can do that here.");
    }
    std::string theirs = e_.cache.voiceChannel(gid, uid);
    if (theirs.empty())
        throw UserError("Join a voice channel first.");
    std::shared_ptr<Player> p = existing(gid);
    std::string mine = p ? p->channel() : "";
    bool busy = p && p->playing() && !mine.empty() && mine != theirs;
    if (busy) {
        // nobody left in there: it may move on
        bool people = false;
        for (const std::string& id : e_.cache.inVoice(gid, mine))
            people = people || !e_.cache.member(gid, id)["user"]["bot"].asBool();
        if (people || what != "play")
            throw UserError("I'm playing in <#" + mine + ">. Come over!");
    }
    if (what != "play")
        return control(gid, what, value);
    Track t = find(value.asStr());
    t.by = member["user"]["username"].asStr();
    return play(gid, theirs, {t});
}

void Music::onEvent(const std::string& t, const Json& d) {
    std::string gid = d["guild_id"].text();
    if (t == "VOICE_SERVER_UPDATE") {
        if (std::shared_ptr<Player> p = existing(gid))
            p->onVoiceServer(d["token"].asStr(), d["endpoint"].asStr());
    } else if (t == "VOICE_STATE_UPDATE" && d["user_id"].text() == e_.cache.me()["id"].text()) {
        if (std::shared_ptr<Player> p = existing(gid))
            p->onVoiceState(d["channel_id"].text(), d["session_id"].asStr());
    }
}

}  // namespace vg
