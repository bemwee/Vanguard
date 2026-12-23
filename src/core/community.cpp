#include "community.h"
#include <algorithm>
#include <random>
#include "bot.h"
#include "modutil.h"

namespace vg {
using namespace modutil;

static std::mt19937& dice() {
    static thread_local std::mt19937 r(std::random_device{}());
    return r;
}

Community::Community(Engine& e) : e_(e) {
    std::string text;
    if (!readFile(pathJoin(e_.store.dir, "levels.json"), text))
        return;
    const Json all = Json::parse(text);
    for (const std::string& gid : all.keys())
        for (const std::string& uid : all[gid].keys()) {
            Member& m = levels_[gid][uid];
            m.xp = std::max(0LL, all[gid][uid].at(0).asInt());
            m.name = all[gid][uid].at(1).asStr();
        }
}

void Community::save() {
    Json all = Json::object();
    {
        std::lock_guard<std::mutex> l(mu_);
        if (!dirty_)
            return;
        dirty_ = false;
        savedAt_ = nowSec();
        for (const auto& g : levels_) {
            Json one = Json::object();
            for (const auto& m : g.second)
                one[m.first] = jarr({m.second.xp, m.second.name});
            all[g.first] = one;
        }
    }
    atomicWrite(pathJoin(e_.store.dir, "levels.json"), all.dump());
}

// Levels
/// all the points it takes to get there: 100 for the first level, and every level a little more
long long Community::xpFor(long long level) {
    long long sum = 0;
    for (long long l = 0; l < level; l++)
        sum += 5 * l * l + 50 * l + 100;
    return sum;
}

long long Community::levelAt(long long xp) {
    long long level = 0;
    while (level < 1000 && xp >= xpFor(level + 1))
        level++;
    return level;
}

void Community::onMessage(const Json& m) {
    if (m["author"]["bot"].asBool() || !m["webhook_id"].isNull())
        return;
    std::string gid = m["guild_id"].text(), uid = m["author"]["id"].text();
    if (!e_.modules.on(gid, "levels"))
        return;
    Json c = e_.modules.cfg(gid, "levels");
    std::string cid = m["channel_id"].text(), channel = lower(e_.cache.channel(gid, cid)["name"].asStr());
    for (std::string w : words(c["ignore"].asStr())) {
        if (w[0] == '#')
            w = w.substr(1);
        if (w == channel || w == cid)
            return;
    }
    long long before, after, points = c["points"].asInt();
    {
        std::lock_guard<std::mutex> l(mu_);
        Member& p = levels_[gid][uid];
        if (nowSec() - p.last < (double)c["wait"].asInt())
            return;
        p.last = nowSec();
        p.name = m["author"]["username"].asStr();
        before = levelAt(p.xp);
        // a little luck, so that nobody can count along
        p.xp += std::uniform_int_distribution<long long>(points - points / 4, points + points / 4)(dice());
        after = levelAt(p.xp);
        dirty_ = true;
    }
    if (after > before)
        levelUp(gid, m, after);
}

void Community::levelUp(const std::string& gid, const Json& m, long long level) {
    Json c = e_.modules.cfg(gid, "levels");
    std::string uid = m["author"]["id"].text();
    for (const Json& x : c["items"].arr()) {
        std::string role = x["role"].asStr();
        if (x["level"].asInt() > level || role.empty() || hasRole(m["member"], role))
            continue;
        try {
            e_.rest.addRole(gid, uid, role, mod::cleanReason("Levels", "level " + std::to_string(level)));
        } catch (const ApiError& ex) {
            e_.log("warn", std::string("Levels: a role couldn't be given: ") + ex.what());
        }
    }
    if (!c["announce"].asBool())
        return;
    std::string where = c["channel"].asStr().empty() ? m["channel_id"].text() : c["channel"].asStr();
    std::string text = mod::render(c["text"].asStr(), {{"mention", "<@" + uid + ">"},
                                                       {"user", m["author"]["username"].asStr()},
                                                       {"level", std::to_string(level)},
                                                       {"server", e_.mod.guildName(gid)}});
    try {
        e_.rest.send(where, jobj({{"content", clip(text, 1900)},
                                  {"allowed_mentions", jobj({{"users", jarr({uid})}})}}));
    } catch (const ApiError& ex) {
        e_.log("warn", std::string("Levels: the message couldn't be posted: ") + ex.what());
    }
}

static Json levelRow(const std::string& uid, const std::string& name, long long xp, size_t rank) {
    long long level = Community::levelAt(xp), start = Community::xpFor(level);
    return jobj({{"id", uid},
                 {"name", name},
                 {"xp", xp},
                 {"level", level},
                 {"rank", rank},
                 {"into", xp - start},
                 {"need", Community::xpFor(level + 1) - start}});
}

Json Community::rank(const std::string& gid, const std::string& uid) const {
    std::lock_guard<std::mutex> l(mu_);
    auto g = levels_.find(gid);
    if (g == levels_.end() || !g->second.count(uid))
        return Json();
    const Member& me = g->second.at(uid);
    size_t better = 0;
    for (const auto& m : g->second)
        if (m.second.xp > me.xp)
            better++;
    return levelRow(uid, me.name, me.xp, better + 1);
}

Json Community::leaderboard(const std::string& gid, size_t max) const {
    std::vector<std::pair<std::string, Member>> all;
    {
        std::lock_guard<std::mutex> l(mu_);
        auto g = levels_.find(gid);
        if (g != levels_.end())
            all.assign(g->second.begin(), g->second.end());
    }
    std::sort(all.begin(), all.end(),
              [](const std::pair<std::string, Member>& a, const std::pair<std::string, Member>& b) {
                  return a.second.xp != b.second.xp ? a.second.xp > b.second.xp : a.first < b.first;
              });
    Json rows = Json::array();
    for (size_t i = 0; i < all.size() && i < max; i++)
        rows.push(levelRow(all[i].first, all[i].second.name, all[i].second.xp, i + 1));
    return rows;
}

void Community::resetLevels(const std::string& gid, const std::string& uid) {
    {
        std::lock_guard<std::mutex> l(mu_);
        if (uid.empty())
            levels_.erase(gid);
        else
            levels_[gid].erase(uid);
        dirty_ = true;
    }
    save();
}

// Giveaways
Json Community::giveaways(const std::string& gid) const {
    std::lock_guard<std::mutex> l(giveMu_);
    const Json all = e_.store.getGs(gid, "giveaways");
    Json out = Json::array();
    for (size_t i = all.size(); i-- > 0;)
        out.push(all.at(i));
    return out;
}

Json Community::giveawayMessage(const Json& g) const {
    long long ends = g["ends"].asInt();
    bool done = g["done"].asBool();
    std::string when = "<t:" + std::to_string(ends) + ":R>", won;
    for (const Json& w : g["won"].arr())
        won += (won.empty() ? "" : ", ") + ("<@" + w.asStr() + ">");
    Json em = embed("\xF0\x9F\x8E\x89 " + g["prize"].asStr(), done ? AMBER : PURPLE,
                    {{done ? "Ended" : "Ends", when},
                     {"Winners", done ? (won.empty() ? "nobody entered" : won) : g["winners"].text()},
                     {"Entries", std::to_string(g["entries"].size())},
                     {"Only for", g["role"].asStr().empty() ? "" : "<@&" + g["role"].asStr() + ">"},
                     {"From", g["by"].asStr()}},
                    done ? "" : "Press the button to take part.");
    Json out = jobj({{"embeds", jarr({em})}, {"allowed_mentions", noPings()}});
    out["components"] = done ? Json::array() : jarr({row({btn("vg:give", "\xF0\x9F\x8E\x89 Take part", 1)})});
    return out;
}

std::string Community::startGiveaway(const std::string& gid, const std::string& cid,
                                     const std::string& prizeIn, long long seconds, long long winners,
                                     const std::string& role, const std::string& by) {
    e_.needPremium("giveaways");
    std::string prize = clip(trim(prizeIn), 200);
    if (prize.empty())
        throw UserError("Say what people can win.");
    if (seconds < 10 || seconds > 60 * 86400)
        throw UserError("Write the time like 30m, 12h, 3d or 1w (60 days at most).");
    if (winners < 1 || winners > 20)
        throw UserError("There can be 1 to 20 winners.");
    Json g = jobj({{"channel", cid},
                   {"prize", prize},
                   {"ends", (long long)nowSec() + seconds},
                   {"winners", winners},
                   {"role", role},
                   {"by", by},
                   {"entries", Json::array()},
                   {"won", Json::array()},
                   {"done", false}});
    std::lock_guard<std::mutex> l(giveMu_);
    Json all = e_.store.getGs(gid, "giveaways");
    if (!all.isArr())
        all = Json::array();
    size_t open = 0;
    for (const Json& x : all.arr())
        open += !x["done"].asBool();
    if (open >= 20)
        throw UserError("There are already 20 giveaways running.");
    g["id"] = e_.rest.send(cid, giveawayMessage(g))["id"].text();
    all.push(g);
    // the last 50 are enough to draw again from
    while (all.size() > 50) {
        std::vector<Json>& v = all.arrMut();
        auto old = std::find_if(v.begin(), v.end(), [](const Json& x) { return x["done"].asBool(); });
        if (old == v.end())
            break;
        v.erase(old);
    }
    e_.store.setGs(gid, "giveaways", all);
    e_.logAction(by, gid, "GIVEAWAY started: " + prize);
    return "The giveaway for \xE2\x80\x9C" + prize + "\xE2\x80\x9D is on.";
}

Json* Community::findGiveaway(Json& all, const std::string& cid, const std::string& which, bool done) {
    std::string id = mod::parseId(which);
    std::vector<Json>& v = all.arrMut();
    for (size_t i = v.size(); i-- > 0;)
        if (v[i]["done"].asBool() == done &&
            (which.empty() ? v[i]["channel"].asStr() == cid : v[i]["id"].asStr() == id))
            return &v[i];
    throw UserError(done ? "There is no finished giveaway to draw again." : "No giveaway is running here.");
}

std::string Community::enter(const std::string& gid, const Json& member, const std::string& mid) {
    std::lock_guard<std::mutex> l(giveMu_);
    Json all = e_.store.getGs(gid, "giveaways");
    std::string uid = member["user"]["id"].text();
    for (Json& g : all.arrMut()) {
        if (g["id"].asStr() != mid || g["done"].asBool())
            continue;
        if (!g["role"].asStr().empty() && !hasRole(member, g["role"].asStr()))
            throw UserError("This giveaway is only for people with the role <@&" + g["role"].asStr() + ">.");
        std::vector<Json>& in = g["entries"].arrMut();
        auto mine = std::find_if(in.begin(), in.end(), [&](const Json& x) { return x.asStr() == uid; });
        bool out = mine != in.end();
        if (out)
            in.erase(mine);
        else
            in.push_back(uid);
        e_.store.setGs(gid, "giveaways", all);
        stale_.insert(mid);
        return out ? "You're out. Press the button again to take part."
                   : "You're in, good luck! Press the button again to leave.";
    }
    throw UserError("This giveaway is over.");
}

Json Community::draw(const std::string& gid, const Json& g, long long howMany) {
    std::vector<std::string> hat;
    for (const Json& x : g["entries"].arr()) {
        bool won = false;
        for (const Json& w : g["won"].arr())
            won = won || w.asStr() == x.asStr();
        if (!won)
            hat.push_back(x.asStr());
    }
    std::shuffle(hat.begin(), hat.end(), dice());
    Json out = Json::array();
    for (const std::string& uid : hat) {
        if ((long long)out.size() >= howMany)
            break;
        // not somebody who left in the meantime
        Json m = e_.rest.getMember(gid, uid);
        if (m.isObj() && (g["role"].asStr().empty() || hasRole(m, g["role"].asStr())))
            out.push(uid);
    }
    return out;
}

static Json winnersMessage(const Json& won, const Json& g, const std::string& link) {
    std::string names;
    for (const Json& w : won.arr())
        names += (names.empty() ? "" : ", ") + ("<@" + w.asStr() + ">");
    std::string text = names.empty()
                           ? "Nobody can win **" + g["prize"].asStr() + "**: there are no entries."
                           : "Congratulations " + names + "! You won **" + g["prize"].asStr() + "**.";
    return jobj({{"content", "\xF0\x9F\x8E\x89 " + text + "\n" + link},
                 {"allowed_mentions", jobj({{"users", won}})}});
}

/// call with giveMu_ held
void Community::finish(const std::string& gid, Json& g) {
    std::string cid = g["channel"].asStr(), mid = g["id"].asStr();
    Json won = draw(gid, g, g["winners"].asInt());
    g["won"] = won;
    g["done"] = true;
    g["ends"] = std::min(g["ends"].asInt(), (long long)nowSec());
    stale_.erase(mid);
    try {
        e_.rest.editMessage(cid, mid, giveawayMessage(g));
        e_.rest.send(cid, winnersMessage(won, g, messageLink(gid, cid, mid)));
    } catch (const ApiError& ex) {
        e_.log("warn", std::string("A giveaway ended, but it couldn't be announced: ") + ex.what());
    }
    e_.logAction("Giveaway", gid,
                 "GIVEAWAY ended: " + g["prize"].asStr() + ", " + std::to_string(won.size()) + " winner(s)");
}

std::string Community::endGiveaway(const std::string& gid, const std::string& cid, const std::string& which,
                                   const std::string& by) {
    std::lock_guard<std::mutex> l(giveMu_);
    Json all = e_.store.getGs(gid, "giveaways");
    Json* g = findGiveaway(all, cid, which, false);
    finish(gid, *g);
    e_.store.setGs(gid, "giveaways", all);
    e_.logAction(by, gid, "GIVEAWAY ended early: " + (*g)["prize"].asStr());
    return "The giveaway is over.";
}

std::string Community::reroll(const std::string& gid, const std::string& cid, const std::string& which,
                              const std::string& by) {
    e_.needPremium("giveaways");
    std::lock_guard<std::mutex> l(giveMu_);
    Json all = e_.store.getGs(gid, "giveaways");
    Json* g = findGiveaway(all, cid, which, true);
    Json won = draw(gid, *g, 1);
    if (!won.size())
        throw UserError("Everybody who took part has won already, or left the server.");
    (*g)["won"].push(won.at(0));
    e_.rest.send((*g)["channel"].asStr(),
                 winnersMessage(won, *g, messageLink(gid, (*g)["channel"].asStr(), (*g)["id"].asStr())));
    e_.store.setGs(gid, "giveaways", all);
    e_.logAction(by, gid, "GIVEAWAY drawn again: " + (*g)["prize"].asStr());
    return "There is a new winner.";
}

// Polls: Discord's own, so they look and work the way everybody knows
std::string Community::poll(const std::string& gid, const std::string& cid, const std::string& questionIn,
                            const std::string& answersIn, long long hours, bool many, const std::string& by) {
    std::string question = trim(questionIn);
    if (question.empty())
        throw UserError("A poll needs a question.");
    if (question.size() > 300)
        throw UserError("The question is too long (300 characters at most).");
    // commas, unless somebody needs them inside an answer
    char sep = contains(answersIn, "|") ? '|' : contains(answersIn, "\n") ? '\n' : ',';
    Json answers = Json::array();
    for (const std::string& a : split(answersIn, sep)) {
        std::string t = trim(a);
        if (t.empty())
            continue;
        if (t.size() > 55)
            throw UserError("This answer is too long (55 characters at most): " + clip(t, 60));
        answers.push(jobj({{"poll_media", jobj({{"text", t}})}}));
    }
    if (answers.size() < 2 || answers.size() > 10)
        throw UserError("A poll needs 2 to 10 answers, with commas between them.");
    hours = std::max(1LL, std::min(768LL, hours));
    e_.rest.send(cid, jobj({{"poll", jobj({{"question", jobj({{"text", question}})},
                                           {"answers", answers},
                                           {"duration", hours},
                                           {"allow_multiselect", many}})}}));
    e_.logAction(by, gid, "POLL: " + clip(question, 100));
    return "The poll is up.";
}

// Voice rooms
void Community::onEvent(const std::string& t, const Json& d) {
    std::string gid = d["guild_id"].text();
    if (t != "VOICE_STATE_UPDATE" || gid.empty())
        return;
    Json c = e_.modules.cfg(gid, "rooms");
    // rooms that are open still close by themselves without Premium
    if (e_.modules.on(gid, "rooms") && !c["lobby"].asStr().empty() &&
        d["channel_id"].text() == c["lobby"].asStr() && !d["member"]["user"]["bot"].asBool())
        openRoom(gid, c, d);
    closeRooms(gid);
}

void Community::openRoom(const std::string& gid, const Json& c, const Json& d) {
    std::string uid = d["user_id"].text(), lobby = c["lobby"].asStr();
    const Json& m = d["member"];
    std::string name = m["nick"].asStr();
    if (name.empty())
        name = m["user"]["global_name"].asStr();
    if (name.empty())
        name = m["user"]["username"].asStr();
    std::lock_guard<std::mutex> l(roomMu_);
    // hopping in and out must not fill the server with channels
    std::vector<double>& times = roomTimes_[gid + ":" + uid];
    times.erase(std::remove_if(times.begin(), times.end(), [](double t) { return nowSec() - t > 60; }),
                times.end());
    // still waiting in the lobby after a mute or a camera: that is not a new visit
    if (times.size() >= 3 || e_.cache.voiceChannel(gid, uid) != lobby)
        return;
    times.push_back(nowSec());
    const std::string yours = std::to_string(P::VIEW_CHANNEL | P::CONNECT | P::SPEAK | P::MANAGE_CHANNELS);
    Json room = jobj({{"name", clip(mod::render(c["name"].asStr(), {{"user", name}}), 90)},
                      {"type", 2},
                      {"user_limit", c["limit"].asInt()}});
    Json lobbyChannel = e_.cache.channel(gid, lobby);
    if (!lobbyChannel["parent_id"].text().empty())
        room["parent_id"] = lobbyChannel["parent_id"].text();
    if (c["owner"].asBool()) {
        // the lobby's own rules stay, plus the person it belongs to
        Json rules = Json::array();
        for (const Json& o : lobbyChannel["permission_overwrites"].arr())
            if (o["id"].text() != uid)
                rules.push(o);
        rules.push(jobj({{"id", uid}, {"type", 1}, {"allow", yours}, {"deny", "0"}}));
        room["permission_overwrites"] = rules;
    }
    try {
        Json ch = e_.rest.createChannel(gid, room, mod::cleanReason("Voice rooms", "room for " + name));
        std::string id = ch["id"].text();
        ch["guild_id"] = gid;
        e_.cache.putChannel(gid, ch);
        Json all = e_.store.getGs(gid, "rooms.open");
        if (!all.isArr())
            all = Json::array();
        all.push(id);
        opened_[id] = nowSec();
        rooms_.insert(id);
        e_.store.setGs(gid, "rooms.open", all);
        e_.rest.editMember(gid, uid, jobj({{"channel_id", id}}), mod::cleanReason("Voice rooms", "own room"));
    } catch (const ApiError& ex) {
        e_.log("warn", std::string("A voice room couldn't be opened: ") + ex.what());
    }
}

bool Community::isRoom(const std::string& id) const {
    std::lock_guard<std::mutex> l(roomMu_);
    return rooms_.count(id) > 0;
}

/// deletes the rooms nobody is in any more
void Community::closeRooms(const std::string& gid) {
    std::lock_guard<std::mutex> l(roomMu_);
    const Json all = e_.store.getGs(gid, "rooms.open");
    if (!all.size() || !e_.cache.knowsVoice(gid))
        return;
    Json left = Json::array();
    for (const Json& x : all.arr()) {
        std::string id = x.asStr();
        rooms_.insert(id);
        // the person it was made for needs a moment to get there
        bool young = opened_.count(id) && nowSec() - opened_[id] < 10;
        if (young || !e_.cache.inVoice(gid, id).empty()) {
            left.push(id);
            continue;
        }
        opened_.erase(id);
        if (!e_.cache.channel(gid, id).isObj())
            continue;
        try {
            e_.rest.deleteChannel(id, mod::cleanReason("Voice rooms", "empty"));
        } catch (const ApiError& ex) {
            if (ex.status != 404)
                e_.log("warn", std::string("An empty voice room couldn't be deleted: ") + ex.what());
        }
    }
    if (left.size() != all.size())
        e_.store.setGs(gid, "rooms.open", left);
}

void Community::tick() {
    double saved;
    {
        std::lock_guard<std::mutex> l(mu_);
        saved = savedAt_;
    }
    if (nowSec() - saved > 60)
        save();
    for (const std::string& gid : e_.cache.guildIds()) {
        try {
            closeRooms(gid);
            tickGiveaways(gid);
        } catch (const ApiError& ex) {
            e_.log("warn", std::string("Giveaways and voice rooms: ") + ex.what());
        }
    }
}

void Community::tickGiveaways(const std::string& gid) {
    std::lock_guard<std::mutex> l(giveMu_);
    Json all = e_.store.getGs(gid, "giveaways");
    for (Json& g : all.arrMut()) {
        if (g["done"].asBool())
            continue;
        if (nowSec() >= (double)g["ends"].asInt()) {
            finish(gid, g);
            e_.store.setGs(gid, "giveaways", all);
        } else if (stale_.erase(g["id"].asStr())) {
            try {
                e_.rest.editMessage(g["channel"].asStr(), g["id"].asStr(), giveawayMessage(g));
            } catch (const ApiError&) {
                // deleted by hand; it still ends and says so
            }
        }
    }
}

}  // namespace vg
