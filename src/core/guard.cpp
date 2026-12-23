// guard.cpp - the saved copy of a server, and the rebuild after an attack. See guard.h.
#include "guard.h"
#include <algorithm>
#include <cmath>
#include "bot.h"
#include "modutil.h"

namespace vg {
using namespace modutil;

static const double HOUR = 3600, DAY = 86400;
// how far back a caught person's work is undone
static const double UNDO_DELETES = HOUR, UNDO_NEW = 600;
static const size_t MAX_LOST = 300, MAX_FILE = 10 * 1024 * 1024;
static const char* const REASON = "Vanguard: putting back what was deleted";

static bool isThread(long long type) {
    return type >= 10 && type <= 12;
}

static bool holdsMessages(long long type) {
    return type == 0 || type == 2 || type == 5 || type == 13;
}

/// no internet, Discord down or a bad token: try again later instead of giving the channel up
static bool passing(const ApiError& e) {
    return e.status == 0 || e.status == 401 || e.status == 429 || e.status >= 500;
}

Guard::Guard(Engine& e) : e_(e), api_(e.net), rest_(new Rest(api_)) {
    api_.cancel = &quit_;
    // a long rebuild waits for its turn as often as it takes
    api_.maxRetries = 30;
}

Guard::~Guard() {
    stop();
}

// Files
static std::string fileOf(const Engine& e, const std::string& gid, const char* what) {
    return pathJoin(pathJoin(e.home, "guard"), gid + "." + what + ".json");
}

static Json readJson(const std::string& path) {
    std::string text;
    return fileExists(path) && readFile(path, text) ? Json::parse(text) : Json();
}

static Json listOf(const std::vector<Json>& v) {
    Json a = Json::array();
    for (const Json& x : v)
        a.push(x);
    return a;
}

Guard::Server& Guard::server(const std::string& gid) {
    std::unique_ptr<Server>& p = servers_[gid];
    if (p)
        return *p;
    p.reset(new Server());
    Json copy = readJson(fileOf(e_, gid, "copy"));
    p->savedAt = copy["saved_at"].asNum();
    for (const Json& c : copy["channels"].arr())
        p->channels[c["id"].text()] = c;
    for (const Json& r : copy["roles"].arr())
        p->roles[r["id"].text()] = r;
    Json lost = readJson(fileOf(e_, gid, "lost"));
    for (const Json& x : lost["lost"].arr())
        if (nowSec() - x["at"].asNum() < 30 * DAY)
            p->lost.push_back(x);
    p->stripped = lost["stripped"].arr();
    const Json& who = lost["culprits"];
    for (size_t i = 0; i < who.keys().size(); i++)
        p->culprits[who.keys()[i]] = who.values()[i].asNum();
    return *p;
}

void Guard::writeCopy(const std::string& gid) {
    Server& s = server(gid);
    Json ch = Json::array(), ro = Json::array();
    for (auto& kv : s.channels)
        ch.push(kv.second);
    for (auto& kv : s.roles)
        ro.push(kv.second);
    makeDirs(pathJoin(e_.home, "guard"));
    Json all = jobj({{"saved_at", s.savedAt}, {"channels", ch}, {"roles", ro}});
    if (!atomicWrite(fileOf(e_, gid, "copy"), all.dump()))
        e_.log("warn", "The saved copy of a server couldn't be written to the disk.");
}

void Guard::writeLost(const std::string& gid) {
    Server& s = server(gid);
    Json who = Json::object();
    for (auto& kv : s.culprits)
        who[kv.first] = kv.second;
    makeDirs(pathJoin(e_.home, "guard"));
    Json all = jobj({{"lost", listOf(s.lost)}, {"stripped", listOf(s.stripped)}, {"culprits", who}});
    atomicWrite(fileOf(e_, gid, "lost"), all.dump());
}

// The copy
void Guard::takeCopy(const std::string& gid) {
    ById ch, ro;
    for (const Json& c : e_.cache.channels(gid))
        if (!isThread(c["type"].asInt()))
            ch[c["id"].text()] = c;
    for (const Json& r : e_.cache.roles(gid))
        ro[r["id"].text()] = r;
    // a server always has @everyone: without it the bot simply doesn't know the server yet
    if (!ro.count(gid))
        return;
    Server& s = server(gid);
    s.channels.swap(ch);
    s.roles.swap(ro);
    s.savedAt = nowSec();
    s.dirty = false;
    writeCopy(gid);
}

Json* Guard::find(Server& s, const std::string& id) {
    // newest first: the same id is never lost twice, but be safe
    for (size_t i = s.lost.size(); i-- > 0;)
        if (s.lost[i]["id"].asStr() == id)
            return &s.lost[i];
    return nullptr;
}

/// what a channel or role is called by Discord today, after it was rebuilt (maybe more than once)
std::string Guard::nowId(Server& s, const std::string& id) {
    std::string at = id;
    for (int i = 0; i < 20; i++) {
        Json* x = find(s, at);
        if (!x || (*x)["new_id"].asStr().empty())
            break;
        at = (*x)["new_id"].asStr();
    }
    return at;
}

void Guard::addLost(const std::string& gid, const std::string& kind, const Json& seen, const Json& holders) {
    Server& s = server(gid);
    std::string id = seen["id"].text();
    if (id.empty() || find(s, id))
        return;
    const ById& copy = kind == "role" ? s.roles : s.channels;
    auto good = copy.find(id);
    Json data = good == copy.end() ? seen : good->second;
    Json x = jobj({{"id", id},
                   {"kind", kind},
                   {"name", data["name"].asStr()},
                   {"type", data["type"].asInt()},
                   {"at", nowSec()},
                   {"state", "lost"}});
    if (kind == "channel" && data["type"].asInt() == 4) {
        // the channels stay behind without their category
        Json kids = Json::array();
        for (auto& kv : s.channels)
            if (kv.second["parent_id"].text() == id)
                kids.push(kv.first);
        x["kids"] = kids;
    } else if (kind == "channel" && data["parent_id"].text().empty()) {
        for (const Json& cat : s.lost)
            for (const Json& kid : cat["kids"].arr())
                if (kid.asStr() == id)
                    data["parent_id"] = cat["id"];
    }
    x["data"] = data;
    if (holders.isArr())
        x["holders"] = holders;
    s.lost.push_back(x);
    // Discord may have told us who it was before it told us what
    auto by = s.deletedBy.find(id);
    if (by != s.deletedBy.end())
        blame(gid, id, by->second.uid);
    while (s.lost.size() > MAX_LOST) {
        auto old = std::find_if(s.lost.begin(), s.lost.end(), [](const Json& l) {
            return l["state"].asStr() != "queued" && l["state"].asStr() != "made";
        });
        if (old == s.lost.end())
            break;
        s.lost.erase(old);
    }
    writeLost(gid);
}

void Guard::queue(Server& s, Json& lost) {
    if (lost["state"].asStr() != "lost" && lost["state"].asStr() != "failed")
        return;
    lost["state"] = "queued";
    lost["error"] = "";
    s.retryAt = 0;
}

void Guard::blame(const std::string& gid, const std::string& id, const std::string& uid) {
    Server& s = server(gid);
    s.deletedBy[id] = {uid, nowSec()};
    Json* x = find(s, id);
    if (!x)
        return;
    // the bot itself: a closed ticket, or somebody used Vanguard to do it
    if (uid == e_.cache.me()["id"].text()) {
        s.lost.erase(s.lost.begin() + (x - &s.lost[0]));
        writeLost(gid);
        return;
    }
    (*x)["by"] = uid;
    Json m = e_.cache.member(gid, uid);
    (*x)["by_name"] = m.isObj() ? m["user"]["username"].asStr() : uid;
    // still deleting after being caught: Discord was just slow to tell
    if (s.culprits.count(uid) && nowSec() - s.culprits[uid] < DAY &&
        e_.modules.cfg(gid, "antinuke")["rebuild"].asBool())
        queue(s, *x);
    writeLost(gid);
}

// Events
void Guard::onEvent(const std::string& t, const Json& d) {
    if (!startsWith(t, "CHANNEL_") && !startsWith(t, "GUILD_ROLE_") && t != "GUILD_CREATE" &&
        t != "GUILD_AUDIT_LOG_ENTRY_CREATE")
        return;
    std::string gid = t == "GUILD_CREATE" ? d["id"].text() : d["guild_id"].text();
    if (gid.empty() || !e_.modules.on(gid, "antinuke"))
        return;
    if (t == "GUILD_CREATE") {
        compare(gid);
        return;
    }
    if (startsWith(t, "CHANNEL_") && e_.community.isRoom(d["id"].text()))
        return;
    std::lock_guard<std::mutex> l(mu_);
    Server& s = server(gid);
    if (t == "CHANNEL_DELETE")
        addLost(gid, "channel", d, Json());
    else if (t == "GUILD_ROLE_DELETE") {
        Json r = d["_old"];
        if (r.isObj() && !r["managed"].asBool())
            addLost(gid, "role", r, d["_holders"]);
    } else if (t == "GUILD_AUDIT_LOG_ENTRY_CREATE") {
        long long a = d["action_type"].asInt();
        std::string id = d["target_id"].text(), uid = d["user_id"].text();
        if (id.empty() || uid.empty())
            return;
        // channel / role deleted
        if (a == 12 || a == 32)
            blame(gid, id, uid);
        // created
        else if (a == 10 || a == 30) {
            s.madeBy[id] = {uid, nowSec()};
            // made just before the roles were gone, told just after
            if (s.culprits.count(uid) && nowSec() - s.culprits[uid] < 60 &&
                e_.modules.cfg(gid, "antinuke")["rebuild"].asBool())
                s.undo.insert(uid);
        }
        // changed: the channel, its permissions, a role
        else if (a == 11 || a == 13 || a == 14 || a == 15 || a == 31)
            s.editedBy[id] = {uid, nowSec()};
        return;
    } else if (t != "CHANNEL_CREATE" && t != "CHANNEL_UPDATE" && t != "GUILD_ROLE_CREATE" &&
               t != "GUILD_ROLE_UPDATE")
        return;
    s.dirty = true;
    s.changedAt = nowSec();
}

/// the bot is (back) online: what disappeared while it was away?
void Guard::compare(const std::string& gid) {
    long long gone = 0;
    {
        std::lock_guard<std::mutex> l(mu_);
        Server& s = server(gid);
        s.readHistory = true;
        if (s.savedAt <= 0) {
            takeCopy(gid);
            return;
        }
        if (!e_.cache.role(gid, gid).isObj())
            return;
        std::vector<Json> ch, ro;
        for (auto& kv : s.channels)
            if (!e_.cache.channel(gid, kv.first).isObj() && !find(s, kv.first))
                ch.push_back(kv.second);
        for (auto& kv : s.roles)
            if (!kv.second["managed"].asBool() && !e_.cache.role(gid, kv.first).isObj() && !find(s, kv.first))
                ro.push_back(kv.second);
        // categories first, so their channels find them
        std::stable_sort(ch.begin(), ch.end(), [](const Json& a, const Json& b) {
            return (a["type"].asInt() == 4) > (b["type"].asInt() == 4);
        });
        for (const Json& c : ch)
            addLost(gid, "channel", c, Json());
        for (const Json& r : ro)
            addLost(gid, "role", r, Json());
        gone = (long long)(ch.size() + ro.size());
        s.dirty = true;
        s.changedAt = nowSec();
    }
    if (!gone)
        return;
    askAuditLog(gid);
    std::string text = std::to_string(gone) +
                       " channels or roles were deleted while the bot was offline. Open Anti-Nuke in "
                       "Vanguard, or use /rebuild, to put them back.";
    e_.log("warn", e_.mod.guildName(gid) + ": " + text);
    e_.modules.alarm(gid, embed("Something is missing", AMBER, {{"What happened", text}}), "");
}

void Guard::askAuditLog(const std::string& gid) {
    for (const char* type : {"12", "32"})
        try {
            Json r = e_.rest.call("GET", "/guilds/" + gid + "/audit-logs", nullptr,
                                  {{"action_type", type}, {"limit", "100"}});
            std::lock_guard<std::mutex> l(mu_);
            Server& s = server(gid);
            for (const Json& x : r["audit_log_entries"].arr())
                if (find(s, x["target_id"].text()))
                    blame(gid, x["target_id"].text(), x["user_id"].text());
        } catch (const ApiError& ex) {
            e_.log("warn", std::string("The audit log can't be read: ") + ex.what());
            return;
        }
}

void Guard::tick() {
    bool work = false;
    for (const std::string& gid : e_.cache.guildIds()) {
        if (!e_.modules.on(gid, "antinuke"))
            continue;
        std::lock_guard<std::mutex> l(mu_);
        Server& s = server(gid);
        double now = nowSec();
        // the protection was only just switched on
        if (s.savedAt <= 0) {
            takeCopy(gid);
            s.readHistory = true;
        }
        bool busy = s.running || hasWork(gid);
        if (s.dirty && !busy && now - s.changedAt >= quietSeconds)
            takeCopy(gid);
        for (auto* m : {&s.deletedBy, &s.madeBy, &s.editedBy})
            for (auto it = m->begin(); it != m->end();)
                it = now - it->second.at > 2 * HOUR ? m->erase(it) : std::next(it);
        work = work || busy || s.readHistory;
    }
    {
        std::lock_guard<std::mutex> l(mu_);
        for (auto it = mine_.begin(); it != mine_.end();)
            it = nowSec() > it->second ? mine_.erase(it) : std::next(it);
    }
    if (!work)
        return;
    if (e_.opt.threads)
        wake();
    else
        while (runOne()) {
        }
}

bool Guard::isOurs(const Json& m) {
    std::string hook = m["webhook_id"].text(), cid = m["channel_id"].text();
    std::lock_guard<std::mutex> l(mu_);
    if (mine_.empty())
        return false;
    if (!hook.empty())
        return mine_.count(hook) > 0;
    return m["author"]["id"].text() == e_.cache.me()["id"].text() && mine_.count(cid) > 0;
}

// Told by the anti-nuke
void Guard::caught(const std::string& gid, const std::string& uid, bool putBack) {
    {
        std::lock_guard<std::mutex> l(mu_);
        Server& s = server(gid);
        double now = nowSec();
        s.culprits[uid] = now;
        if (putBack) {
            s.undo.insert(uid);
            for (Json& x : s.lost) {
                auto made = s.madeBy.find(x["id"].asStr());
                // their own spam doesn't come back
                if (made != s.madeBy.end() && made->second.uid == uid)
                    continue;
                if (x["by"].asStr() == uid && now - x["at"].asNum() < UNDO_DELETES)
                    queue(s, x);
            }
        }
        writeLost(gid);
    }
    if (putBack && e_.opt.threads)
        wake();
}

void Guard::stripped(const std::string& gid, const Json& user, const Json& roles) {
    std::lock_guard<std::mutex> l(mu_);
    Server& s = server(gid);
    std::string uid = user["id"].text();
    Json all = roles;
    // caught a second time: the first list is the one that matters
    for (size_t i = 0; i < s.stripped.size(); i++)
        if (s.stripped[i]["id"].asStr() == uid) {
            for (const Json& r : s.stripped[i]["roles"].arr())
                if (!hasRole(jobj({{"roles", all}}), r.text()))
                    all.push(r);
            s.stripped.erase(s.stripped.begin() + (long)i);
            break;
        }
    s.stripped.push_back(
        jobj({{"id", uid}, {"name", user["username"].asStr()}, {"roles", all}, {"at", nowSec()}}));
    if (s.stripped.size() > 50)
        s.stripped.erase(s.stripped.begin());
    writeLost(gid);
}

bool Guard::isCulprit(const std::string& gid, const std::string& uid) {
    std::lock_guard<std::mutex> l(mu_);
    Server& s = server(gid);
    auto it = s.culprits.find(uid);
    return it != s.culprits.end() && nowSec() - it->second < DAY;
}

void Guard::forgive(const std::string& gid, const std::string& uid) {
    std::lock_guard<std::mutex> l(mu_);
    Server& s = server(gid);
    s.culprits.erase(uid);
    s.undo.erase(uid);
    s.stripped.erase(std::remove_if(s.stripped.begin(), s.stripped.end(),
                                    [&](const Json& x) { return x["id"].asStr() == uid; }),
                     s.stripped.end());
    writeLost(gid);
}

// The window and /rebuild
Json Guard::state(const std::string& gid) {
    Json rows = Json::array(), people = Json::array(), problems = Json::array();
    bool on = e_.modules.on(gid, "antinuke");
    Json out;
    long long missing = 0;
    {
        std::lock_guard<std::mutex> l(mu_);
        Server& s = server(gid);
        for (size_t i = s.lost.size(); i-- > 0;) {
            const Json& x = s.lost[i];
            if (x["state"].asStr() == "lost" || x["state"].asStr() == "failed")
                missing++;
            Json by = e_.cache.member(gid, x["by"].asStr());
            rows.push(jobj({{"id", x["id"]},
                            {"kind", x["kind"]},
                            {"type", x["type"]},
                            {"name", x["name"]},
                            {"by", by.isObj() ? by["user"]["username"].asStr() : x["by_name"].asStr()},
                            {"at", x["at"]},
                            {"state", x["state"]},
                            {"error", x["error"].asStr()}}));
        }
        for (size_t i = s.stripped.size(); i-- > 0;)
            people.push(jobj({{"id", s.stripped[i]["id"]},
                              {"name", s.stripped[i]["name"]},
                              {"roles", (long long)s.stripped[i]["roles"].size()},
                              {"at", s.stripped[i]["at"]}}));
        out = jobj({{"on", on},
                    {"saved_at", s.savedAt},
                    {"channels", (long long)s.channels.size()},
                    {"roles", (long long)s.roles.size()},
                    {"running", s.running},
                    {"step", s.step},
                    {"done", s.done},
                    {"total", s.total}});
    }
    out["missing"] = missing;
    out["lost"] = rows;
    out["people"] = people;

    // what would stop the protection from working
    Json me = e_.cache.member(gid, e_.cache.me()["id"].text());
    if (on && me.isObj()) {
        uint64_t mine = e_.cache.perms(gid, me);
        static const std::pair<uint64_t, const char*> need[] = {{P::VIEW_AUDIT_LOG, "View Audit Log"},
                                                                {P::MANAGE_ROLES, "Manage Roles"},
                                                                {P::MANAGE_CHANNELS, "Manage Channels"},
                                                                {P::MANAGE_WEBHOOKS, "Manage Webhooks"}};
        std::vector<std::string> lacks, above;
        for (const auto& n : need)
            if (!hasPerm(mine, n.first))
                lacks.push_back(n.second);
        if (!lacks.empty())
            problems.push("The bot's role is missing: " + join(lacks, ", ") + ".");
        double top = e_.cache.top(gid, me);
        const uint64_t strong = P::ADMINISTRATOR | P::MANAGE_CHANNELS | P::MANAGE_ROLES | P::MANAGE_GUILD |
                                P::BAN_MEMBERS | P::KICK_MEMBERS;
        for (const Json& r : e_.cache.roles(gid))
            if (r["id"].text() != gid && r["position"].asNum() >= top && !hasRole(me, r["id"].text()) &&
                (permBits(r["permissions"]) & strong))
                above.push_back(r["name"].asStr());
        if (!above.empty())
            problems.push("The bot can't stop people with these roles, because they are above its own: " +
                          join(above, ", ") + ". Drag the bot's role to the top in Server Settings, Roles.");
    }
    if (on && e_.modules.cfg(gid, "antinuke")["messages"].asInt() > 0) {
        if (!e_.getG("archive", true).asBool(true))
            problems.push("Message saving is off (Database page), so channels would come back empty.");
        else if (e_.reduced)
            problems.push(
                "The bot can't read messages: switch on 'Message Content Intent' in the Discord "
                "Developer Portal, or channels come back empty.");
    }
    out["problems"] = problems;
    return out;
}

Json Guard::saveNow(const std::string& gid) {
    if (!e_.modules.on(gid, "antinuke"))
        throw UserError("Switch Anti-Nuke on and save it first.");
    std::lock_guard<std::mutex> l(mu_);
    Server& s = server(gid);
    if (s.running || hasWork(gid))
        throw UserError("A rebuild is running. The copy is refreshed by itself when it is done.");
    takeCopy(gid);
    s.readHistory = true;
    return jobj({{"ok", true},
                 {"text", "Saved " + std::to_string(s.channels.size()) + " channels and " +
                              std::to_string(s.roles.size()) + " roles."}});
}

Json Guard::rebuild(const std::string& gid, const Json& ids, const std::string& by) {
    e_.needPremium("antinuke");
    long long n = 0;
    {
        std::lock_guard<std::mutex> l(mu_);
        Server& s = server(gid);
        std::set<std::string> want;
        for (const Json& id : ids.arr())
            want.insert(id.text());
        bool all = want.empty();
        // a channel comes back into its category, even if only the channel was picked
        for (const Json& x : s.lost)
            if (want.count(x["id"].asStr()))
                want.insert(x["data"]["parent_id"].text());
        for (Json& x : s.lost) {
            if (!all && !want.count(x["id"].asStr()))
                continue;
            std::string was = x["state"].asStr();
            queue(s, x);
            if (x["state"].asStr() != was)
                n++;
        }
        writeLost(gid);
    }
    if (!n)
        throw UserError("Nothing is missing here.");
    e_.logAction(by, gid, "REBUILD started: " + std::to_string(n) + " deleted channels / roles");
    if (e_.opt.threads)
        wake();
    return jobj({{"ok", true},
                 {"count", n},
                 {"text", "Putting back " + std::to_string(n) +
                              " deleted channels / roles. This runs in the "
                              "background."}});
}

Json Guard::cancel(const std::string& gid) {
    std::lock_guard<std::mutex> l(mu_);
    Server& s = server(gid);
    s.cancel = s.running;
    for (Json& x : s.lost) {
        if (x["state"].asStr() == "queued")
            x["state"] = "lost";
        // it exists already, only its messages were still missing
        else if (x["state"].asStr() == "made")
            x["state"] = "back";
    }
    s.undo.clear();
    writeLost(gid);
    return jobj({{"ok", true}, {"text", "Stopped. What is back stays."}});
}

Json Guard::giveRolesBack(const std::string& gid, const std::string& uid, const std::string& by) {
    std::vector<std::string> ids;
    std::string name;
    {
        std::lock_guard<std::mutex> l(mu_);
        Server& s = server(gid);
        for (const Json& x : s.stripped)
            if (x["id"].asStr() == uid) {
                name = x["name"].asStr();
                for (const Json& r : x["roles"].arr())
                    ids.push_back(nowId(s, r.text()));
            }
    }
    if (name.empty())
        throw UserError("That person is not on the list any more.");
    if (!e_.mod.member(gid, uid).isObj())
        throw UserError(name + " is not in the server any more.");
    long long n = 0;
    std::string problem;
    Json have = e_.mod.member(gid, uid)["roles"];
    for (const std::string& id : ids) {
        if (!e_.cache.role(gid, id).isObj())
            continue;
        try {
            e_.rest.addRole(gid, uid, id, mod::cleanReason(by, "roles given back"));
            if (!hasRole(jobj({{"roles", have}}), id))
                have.push(id);
            n++;
        } catch (const ApiError& ex) {
            problem = ex.what();
        }
    }
    if (!n && !problem.empty())
        throw UserError(problem);
    e_.cache.setMemberRoles(gid, uid, have);
    forgive(gid, uid);
    e_.logAction(by, gid, "ROLES GIVEN BACK to " + name);
    return jobj({{"ok", true}, {"text", name + " has " + std::to_string(n) + " roles back."}});
}

// The thread
void Guard::wake() {
    std::lock_guard<std::mutex> l(threadMu_);
    if (quit_.isSet())
        return;
    work_ = true;
    if (!thread_.joinable())
        thread_ = std::thread([this] { loop(); });
    cv_.notify_all();
}

void Guard::stop() {
    quit_.set();
    std::thread t;
    {
        std::lock_guard<std::mutex> l(threadMu_);
        t.swap(thread_);
        cv_.notify_all();
    }
    if (t.joinable())
        t.join();
}

void Guard::loop() {
    while (!quit_.isSet()) {
        {
            std::unique_lock<std::mutex> l(threadMu_);
            cv_.wait(l, [this] { return work_ || quit_.isSet(); });
            work_ = false;
        }
        try {
            // the last deletions are usually still on their way
            api_.wait(1.5);
            while (!quit_.isSet() && runOne()) {
            }
        } catch (const Cancelled&) {
            return;
        } catch (const std::exception& ex) {
            e_.log("error", std::string("Rebuild failed: ") + ex.what());
        }
    }
}

bool Guard::hasWork(const std::string& gid) {
    Server& s = server(gid);
    if (!s.undo.empty())
        return true;
    for (const Json& x : s.lost)
        if (x["state"].asStr() == "queued" || x["state"].asStr() == "made")
            return true;
    return false;
}

/// one server: a rebuild if one is waiting, else the old messages. false = nothing left to do
bool Guard::runOne() {
    std::string build, read;
    for (const std::string& gid : e_.cache.guildIds()) {
        std::lock_guard<std::mutex> l(mu_);
        if (!servers_.count(gid))
            continue;
        Server& s = server(gid);
        if (hasWork(gid) && nowSec() >= s.retryAt)
            build = gid;
        else if (s.readHistory)
            read = gid;
    }
    api_.token = e_.api.token;
    api_.sleeper = e_.api.sleeper;
    if (!build.empty())
        run(build);
    else if (!read.empty())
        readHistory(read);
    return !build.empty() || !read.empty();
}

bool Guard::goOn(const std::string& gid) {
    if (quit_.isSet() || !e_.cache.hasGuild(gid))
        return false;
    std::lock_guard<std::mutex> l(mu_);
    return !server(gid).cancel;
}

void Guard::step(const std::string& gid, const std::string& text, long long total) {
    std::lock_guard<std::mutex> l(mu_);
    Server& s = server(gid);
    s.step = text;
    s.done = 0;
    s.total = total;
}

void Guard::advance(const std::string& gid) {
    std::lock_guard<std::mutex> l(mu_);
    server(gid).done++;
}

void Guard::setState(const std::string& gid, const std::string& id, const std::string& key, const Json& v) {
    std::lock_guard<std::mutex> l(mu_);
    if (Json* x = find(server(gid), id))
        (*x)[key] = v;
    writeLost(gid);
}

std::vector<Json> Guard::waiting(const std::string& gid, const std::string& state, const std::string& kind) {
    std::vector<Json> out;
    std::lock_guard<std::mutex> l(mu_);
    for (const Json& x : server(gid).lost)
        if (x["state"].asStr() == state && x["kind"].asStr() == kind)
            out.push_back(x);
    // categories first, then in the order they had
    std::stable_sort(out.begin(), out.end(), [](const Json& a, const Json& b) {
        bool ca = a["type"].asInt() == 4, cb = b["type"].asInt() == 4;
        if (ca != cb)
            return ca;
        return a["data"]["position"].asInt() < b["data"]["position"].asInt();
    });
    return out;
}

// The rebuild
void Guard::run(const std::string& gid) {
    Tally t;
    {
        std::lock_guard<std::mutex> l(mu_);
        server(gid).running = true;
        server(gid).cancel = false;
    }
    e_.log("info", "Rebuilding " + e_.mod.guildName(gid) + "...");
    bool finished = false;
    try {
        for (;;) {
            std::set<std::string> who;
            {
                std::lock_guard<std::mutex> l(mu_);
                who = server(gid).undo;
            }
            // first: a server full of spam channels has no room for the real ones
            removeSpam(gid, who, t);
            makeRoles(gid, t);
            makeChannels(gid, t);
            revertEdits(gid, who, t);
            rewire(gid);
            putInOrder(gid);
            giveHolders(gid);
            {
                std::lock_guard<std::mutex> l(mu_);
                for (const std::string& uid : who)
                    server(gid).undo.erase(uid);
            }
            bringMessages(gid, t);
            if (!goOn(gid))
                break;
            std::lock_guard<std::mutex> l(mu_);
            if (!hasWork(gid)) {
                finished = true;
                break;
            }
        }
    } catch (const Cancelled&) {
    } catch (const ApiError& ex) {
        e_.log("warn", std::string("The rebuild stopped for now and goes on in a minute: ") + ex.what());
        std::lock_guard<std::mutex> l(mu_);
        server(gid).retryAt = nowSec() + 60;
    }
    {
        std::lock_guard<std::mutex> l(mu_);
        Server& s = server(gid);
        s.running = false;
        s.step.clear();
        // somebody else may still be at it: then the copy has to wait
        bool calm = true;
        for (const Json& x : s.lost)
            if (x["state"].asStr() == "lost" && nowSec() - x["at"].asNum() < quietSeconds)
                calm = false;
        if (finished && calm)
            takeCopy(gid);
        else {
            s.dirty = true;
            s.changedAt = nowSec();
        }
    }
    report(gid, t);
}

void Guard::removeSpam(const std::string& gid, const std::set<std::string>& who, Tally& t) {
    std::vector<std::string> ids;
    {
        std::lock_guard<std::mutex> l(mu_);
        Server& s = server(gid);
        for (auto& kv : s.madeBy)
            if (who.count(kv.second.uid) && nowSec() - kv.second.at < UNDO_NEW)
                ids.push_back(kv.first);
    }
    step(gid, "Removing what they made", (long long)ids.size());
    for (const std::string& id : ids) {
        if (!goOn(gid))
            return;
        bool channel = e_.cache.channel(gid, id).isObj();
        Json role = e_.cache.role(gid, id);
        if (!channel && (!role.isObj() || role["managed"].asBool()))
            continue;
        try {
            if (channel) {
                rest_->deleteChannel(id, REASON);
                e_.cache.apply("CHANNEL_DELETE", jobj({{"guild_id", gid}, {"id", id}}));
            } else {
                rest_->call("DELETE", "/guilds/" + gid + "/roles/" + id, nullptr, {}, REASON);
                e_.cache.apply("GUILD_ROLE_DELETE", jobj({{"guild_id", gid}, {"role_id", id}}));
            }
            t.removed++;
        } catch (const ApiError& ex) {
            if (passing(ex))
                throw;
        }
        advance(gid);
    }
}

uint64_t Guard::botPerms(const std::string& gid) {
    return e_.cache.perms(gid, e_.cache.member(gid, e_.cache.me()["id"].text()));
}

void Guard::makeRoles(const std::string& gid, Tally& t) {
    std::vector<Json> todo = waiting(gid, "queued", "role");
    step(gid, "Putting back roles", (long long)todo.size());
    Json order = Json::array();
    double top = e_.cache.top(gid, e_.cache.member(gid, e_.cache.me()["id"].text()));
    for (const Json& x : todo) {
        if (!goOn(gid))
            return;
        const Json& r = x["data"];
        std::string id = x["id"].asStr(), name = r["name"].asStr();
        // nobody can hand out a permission they don't have themselves
        uint64_t perms = permBits(r["permissions"]) & botPerms(gid);
        Json body = jobj({{"name", name},
                          {"color", r["color"].asInt()},
                          {"hoist", r["hoist"].asBool()},
                          {"mentionable", r["mentionable"].asBool()},
                          {"permissions", std::to_string(perms)}});
        try {
            Json made = rest_->call("POST", "/guilds/" + gid + "/roles", &body, {}, REASON);
            e_.cache.apply("GUILD_ROLE_CREATE", jobj({{"guild_id", gid}, {"role", made}}));
            setState(gid, id, "new_id", made["id"].text());
            setState(gid, id, "state", "made");
            double at = std::max(1.0, std::min(r["position"].asNum(), top - 1));
            order.push(jobj({{"id", made["id"].text()}, {"position", (long long)at}}));
            t.roles++;
        } catch (const ApiError& ex) {
            if (passing(ex))
                throw;
            setState(gid, id, "error", ex.what());
            setState(gid, id, "state", "failed");
            t.failed.push_back("@" + name + ": " + ex.what());
        }
        advance(gid);
    }
    if (order.size() == 0)
        return;
    try {
        rest_->call("PATCH", "/guilds/" + gid + "/roles", &order, {}, REASON);
    } catch (const ApiError& ex) {
        if (passing(ex))
            throw;
        e_.log("warn", std::string("The roles are back, but not in their old order: ") + ex.what());
    }
}

/// who may see and write in a channel, with rebuilt roles under their new ids
Json Guard::overwrites(const std::string& gid, const Json& saved) {
    Json out = Json::array();
    uint64_t mine = botPerms(gid);
    // Discord only lets administrators pass this one on
    if (!hasPerm(mine, P::ADMINISTRATOR))
        mine &= ~P::MANAGE_ROLES;
    std::lock_guard<std::mutex> l(mu_);
    Server& s = server(gid);
    for (const Json& o : saved.arr()) {
        std::string id = o["id"].text();
        bool person = o["type"].asInt() == 1;
        if (person ? s.culprits.count(id) > 0 : !e_.cache.role(gid, id = nowId(s, id)).isObj())
            continue;
        out.push(jobj({{"id", id},
                       {"type", o["type"].asInt()},
                       {"allow", std::to_string(permBits(o["allow"]) & mine)},
                       {"deny", std::to_string(permBits(o["deny"]) & mine)}}));
    }
    return out;
}

Json Guard::channelBody(const std::string& gid, const Json& c) {
    long long type = c["type"].asInt();
    Json b = jobj({{"name", c["name"].asStr()},
                   {"type", type},
                   {"position", c["position"].asInt()},
                   {"permission_overwrites", overwrites(gid, c["permission_overwrites"])}});
    for (const char* key :
         {"topic", "nsfw", "rate_limit_per_user", "bitrate", "user_limit", "rtc_region", "video_quality_mode",
          "default_auto_archive_duration", "default_thread_rate_limit_per_user", "default_reaction_emoji",
          "default_sort_order", "default_forum_layout"})
        if (!c[key].isNull())
            b[key] = c[key];
    if (c["available_tags"].size()) {
        Json tags = Json::array();
        for (Json tag : c["available_tags"].arr()) {
            tag.erase("id");
            tags.push(tag);
        }
        b["available_tags"] = tags;
    }
    std::string parent = c["parent_id"].text();
    if (!parent.empty()) {
        std::lock_guard<std::mutex> l(mu_);
        parent = nowId(server(gid), parent);
        if (e_.cache.channel(gid, parent).isObj())
            b["parent_id"] = parent;
    }
    return b;
}

Json Guard::createChannel(const std::string& gid, Json body) {
    try {
        return rest_->createChannel(gid, body, REASON);
    } catch (const ApiError& ex) {
        long long type = body["type"].asInt();
        // the server stopped being a Community server, or lost its boosts
        if (ex.status != 400 || type == 4)
            throw;
        body["type"] = type == 13 || type == 2 ? 2 : 0;
        for (const char* key : {"bitrate", "available_tags", "default_reaction_emoji", "default_sort_order",
                                "default_forum_layout", "rtc_region"})
            body.erase(key);
        return rest_->createChannel(gid, body, REASON);
    }
}

void Guard::makeChannels(const std::string& gid, Tally& t) {
    std::vector<Json> todo = waiting(gid, "queued", "channel");
    step(gid, "Putting back channels", (long long)todo.size());
    for (const Json& x : todo) {
        if (!goOn(gid))
            return;
        std::string id = x["id"].asStr(), name = x["name"].asStr();
        try {
            Json made = createChannel(gid, channelBody(gid, x["data"]));
            std::string now = made["id"].text();
            made["guild_id"] = gid;
            e_.cache.apply("CHANNEL_CREATE", made);
            // written down before anything else, or a crash here would make it twice
            setState(gid, id, "new_id", now);
            setState(gid, id, "state", "made");
            e_.store.moveMessages(id, now);
            t.channels++;
            for (const Json& kid : x["kids"].arr()) {
                std::string k;
                {
                    std::lock_guard<std::mutex> l(mu_);
                    k = nowId(server(gid), kid.asStr());
                }
                Json ch = e_.cache.channel(gid, k);
                // moved somewhere else in the meantime: leave it there
                if (!ch.isObj() || e_.cache.channel(gid, ch["parent_id"].text()).isObj())
                    continue;
                rest_->editChannel(k, jobj({{"parent_id", now}}), REASON);
                e_.cache.patchChannel(gid, k, "parent_id", now);
            }
        } catch (const ApiError& ex) {
            if (passing(ex))
                throw;
            setState(gid, id, "error", ex.what());
            if (e_.cache.channel(gid, id).isNull())
                setState(gid, id, "state", "failed");
            t.failed.push_back("#" + name + ": " + ex.what());
        }
        advance(gid);
    }
}

/// names, topics and permissions they changed go back to how they were
void Guard::revertEdits(const std::string& gid, const std::set<std::string>& who, Tally& t) {
    std::vector<std::pair<std::string, Json>> todo;
    {
        std::lock_guard<std::mutex> l(mu_);
        Server& s = server(gid);
        for (auto& kv : s.editedBy) {
            if (!who.count(kv.second.uid) || nowSec() - kv.second.at > UNDO_DELETES)
                continue;
            auto c = s.channels.find(kv.first);
            auto r = s.roles.find(kv.first);
            if (c != s.channels.end())
                todo.push_back({"channel", c->second});
            else if (r != s.roles.end())
                todo.push_back({"role", r->second});
        }
    }
    step(gid, "Undoing their changes", (long long)todo.size());
    for (const auto& x : todo) {
        if (!goOn(gid))
            return;
        const Json& was = x.second;
        std::string id = was["id"].text();
        bool channel = x.first == "channel";
        Json is = channel ? e_.cache.channel(gid, id) : e_.cache.role(gid, id), patch = Json::object();
        if (!is.isObj())
            continue;
        std::vector<const char*> keys;
        if (channel)
            keys = {"name", "topic", "nsfw", "rate_limit_per_user"};
        else if (id == gid)
            keys = {"permissions"};
        else
            keys = {"name", "color", "hoist", "mentionable", "permissions"};
        for (const char* key : keys)
            if (was.has(key) && was[key] != is[key])
                patch[key] = was[key];
        if (channel && was["permission_overwrites"] != is["permission_overwrites"])
            patch["permission_overwrites"] = overwrites(gid, was["permission_overwrites"]);
        if (patch.size() == 0)
            continue;
        std::string path = channel ? "/channels/" + id : "/guilds/" + gid + "/roles/" + id;
        try {
            rest_->call("PATCH", path, &patch, {}, REASON);
            for (const std::string& key : patch.keys())
                is[key] = patch[key];
            if (channel)
                e_.cache.putChannel(gid, is);
            else
                e_.cache.apply("GUILD_ROLE_UPDATE", jobj({{"guild_id", gid}, {"role", is}}));
            t.reverted++;
        } catch (const ApiError& ex) {
            if (passing(ex))
                throw;
            t.failed.push_back(was["name"].asStr() + " could not be changed back: " + ex.what());
        }
        advance(gid);
    }
}

/// every setting that named a deleted channel or role gets the new one
void Guard::rewire(const std::string& gid) {
    std::map<std::string, std::string> ids;
    {
        std::lock_guard<std::mutex> l(mu_);
        for (Json& x : server(gid).lost)
            if (!x["new_id"].asStr().empty() && !x["wired"].asBool()) {
                ids[x["id"].asStr()] = x["new_id"].asStr();
                x["wired"] = true;
            }
    }
    if (ids.empty())
        return;
    e_.store.swapIds(gid, ids);
    std::lock_guard<std::mutex> l(mu_);
    writeLost(gid);
}

void Guard::putInOrder(const std::string& gid) {
    Json order = Json::array();
    {
        std::lock_guard<std::mutex> l(mu_);
        Server& s = server(gid);
        bool any = false;
        for (const Json& x : s.lost)
            any = any || (x["kind"].asStr() == "channel" && x["state"].asStr() == "made");
        if (!any)
            return;
        for (auto& kv : s.channels) {
            std::string id = nowId(s, kv.first);
            if (e_.cache.channel(gid, id).isObj())
                order.push(jobj({{"id", id}, {"position", kv.second["position"].asInt()}}));
        }
    }
    if (order.size() == 0)
        return;
    try {
        rest_->call("PATCH", "/guilds/" + gid + "/channels", &order, {}, REASON);
    } catch (const ApiError& ex) {
        if (passing(ex))
            throw;
        e_.log("warn", std::string("The channels are back, but not in their old order: ") + ex.what());
    }
}

void Guard::giveHolders(const std::string& gid) {
    std::vector<Json> roles = waiting(gid, "made", "role");
    long long people = 0;
    for (const Json& x : roles)
        people += (long long)x["holders"].size();
    step(gid, "Giving the roles back to the members", people);
    for (const Json& x : roles) {
        std::string rid = x["new_id"].asStr();
        for (const Json& h : x["holders"].arr()) {
            if (!goOn(gid))
                return;
            advance(gid);
            Json m = e_.cache.member(gid, h.asStr());
            if (isCulprit(gid, h.asStr()) || !m.isObj() || hasRole(m, rid))
                continue;
            try {
                rest_->addRole(gid, h.asStr(), rid, REASON);
                Json all = m["roles"];
                all.push(rid);
                e_.cache.setMemberRoles(gid, h.asStr(), all);
            } catch (const ApiError& ex) {
                if (passing(ex))
                    throw;
                // left the server; or the role is out of reach, then the rest fails the same way
                if (ex.status == 403)
                    break;
            }
        }
        setState(gid, x["id"].asStr(), "state", "back");
    }
}

// Messages
struct Guard::Feed {
    std::string lostId, channel, hook, token, lastAuthor;
    std::vector<Json> rows;
    size_t at = 0;
    double lastTime = 0;
    bool files = true, dead = false;
};

/// a webhook can carry any name and picture, but Discord refuses a few names
static std::string hookName(const std::string& name) {
    std::string n = clip(trim(name), 80), low = lower(n);
    if (n.empty() || low == "everyone" || low == "here" || contains(low, "discord") || contains(low, "clyde"))
        return "Member";
    return n;
}

static std::string avatarUrl(const Json& row, const Json& member) {
    std::string uid = row["author_id"].asStr(), hash = row["avatar"].asStr();
    if (hash.empty())
        hash = member["user"]["avatar"].asStr();
    if (!hash.empty())
        return "https://cdn.discordapp.com/avatars/" + uid + "/" + hash + ".png?size=128";
    unsigned long long id = std::strtoull(uid.c_str(), nullptr, 10);
    return "https://cdn.discordapp.com/embed/avatars/" + std::to_string((id >> 22) % 6) + ".png";
}

static bool isFile(const Json& media) {
    std::string kind = media.at(0).asStr(), url = media.at(1).asStr();
    return (kind == "IMAGE" || kind == "VIDEO" || kind == "AUDIO" || kind == "FILE") &&
           (startsWith(url, "https://cdn.discordapp.com/") ||
            startsWith(url, "https://media.discordapp.net/"));
}

static std::string fileName(const std::string& url) {
    std::string n = safeName(baseName(url.substr(0, url.find('?'))));
    return n.empty() ? "file" : n;
}

bool Guard::download(const std::string& url, std::string& data) {
    auto get = [&](const std::string& u) {
        HttpRequest q;
        q.url = u;
        q.method = "HEAD";
        HttpResponse r = e_.net->http(q);
        if (r.status != 200 || std::atoll(r.header("content-length").c_str()) > (long long)MAX_FILE)
            return false;
        q.method = "GET";
        r = e_.net->http(q);
        if (r.status != 200 || r.body.empty() || r.body.size() > MAX_FILE)
            return false;
        data = r.body;
        return true;
    };
    if (get(url))
        return true;
    // the links run out after a day; Discord hands out a new one as long as it still has the file
    try {
        Json body = jobj({{"attachment_urls", jarr({url})}});
        Json r = rest_->call("POST", "/attachments/refresh-urls", &body);
        std::string fresh = r["refreshed_urls"].at(0)["refreshed"].asStr();
        return isFile(jarr({"FILE", fresh})) && get(fresh);
    } catch (const ApiError&) {
        return false;
    }
}

bool Guard::openFeed(const std::string& gid, Feed& f, size_t limit) {
    MessageQuery q;
    q.channelId = f.channel;
    q.limit = 5000;
    std::string me = e_.cache.me()["id"].text(),
                sticky = e_.store.getGs(gid, "sticky_ids")[f.channel]["text"].asStr();
    double lostAt = 0;
    {
        std::lock_guard<std::mutex> l(mu_);
        if (Json* x = find(server(gid), f.lostId))
            lostAt = (*x)["at"].asNum();
    }
    size_t posted = 0;
    for (const Json& m : e_.store.messages(gid, q)) {
        double written = parseIso(m["ts"].asStr()), sent = snowflakeTime(m["id"].asStr());
        // an old text under a new id: it was posted before the program was closed
        if (sent > lostAt + 1 && written > 0 && written <= lostAt + 1)
            posted++;
        bool empty = trim(m["content"].asStr()).empty() && m["media"].size() == 0;
        // the sticky message posts itself again
        bool again = m["author_id"].asStr() == me && !sticky.empty() && m["content"].asStr() == sticky;
        // written in the new channel: that is where it already is
        if (!empty && !again && !m["deleted"].asBool() && sent <= lostAt + 1)
            f.rows.push_back(m);
    }
    limit -= std::min(limit, posted);
    if (f.rows.size() > limit)
        f.rows.erase(f.rows.begin(), f.rows.end() - (long)limit);
    if (f.rows.empty())
        return false;
    try {
        Json body = jobj({{"name", "Vanguard"}});
        Json h = rest_->call("POST", "/channels/" + f.channel + "/webhooks", &body, {}, REASON);
        f.hook = h["id"].text();
        f.token = h["token"].asStr();
    } catch (const ApiError& ex) {
        if (passing(ex))
            throw;
        // no 'Manage Webhooks': the bot writes them under its own name
        e_.log("warn", std::string("No names and pictures for the old messages: ") + ex.what());
    }
    std::lock_guard<std::mutex> l(mu_);
    mine_[f.hook.empty() ? f.channel : f.hook] = nowSec() + DAY;
    return true;
}

static std::string multipart(const std::string& boundary, const Json& body,
                             const std::vector<std::pair<std::string, std::string>>& files) {
    std::string out = "--" + boundary +
                      "\r\nContent-Disposition: form-data; name=\"payload_json\"\r\n"
                      "Content-Type: application/json\r\n\r\n" +
                      body.dump() + "\r\n";
    for (size_t i = 0; i < files.size(); i++)
        out += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"files[" + std::to_string(i) +
               "]\"; filename=\"" + files[i].first + "\"\r\nContent-Type: application/octet-stream\r\n\r\n" +
               files[i].second + "\r\n";
    return out + "--" + boundary + "--\r\n";
}

void Guard::postNext(Feed& f, Tally& t) {
    const Json m = f.rows[f.at++];
    std::string text = m["content"].asStr();
    std::vector<std::pair<std::string, std::string>> files;
    size_t bytes = 0;
    long long gone = 0;
    for (const Json& x : m["media"].arr()) {
        std::string kind = x.at(0).asStr(), what = x.at(1).asStr(), data;
        if (isFile(x)) {
            if (f.files && files.size() < 10 && download(what, data) && bytes + data.size() <= MAX_FILE) {
                bytes += data.size();
                files.push_back({fileName(what), data});
            } else
                gone++;
        } else if (kind == "STICKER")
            text += std::string(text.empty() ? "" : "\n") + "*Sticker: " + what + "*";
        else if (!contains(text, what))
            text += (text.empty() ? "" : "\n") + what;
    }
    if (gone)
        text += std::string(text.empty() ? "" : "\n") + "-# " +
                (gone == 1 ? "a file" : std::to_string(gone) + " files") + " could not be brought back";
    std::string name =
        m["author_display"].asStr().empty() ? m["author"].asStr() : m["author_display"].asStr();
    double when = parseIso(m["ts"].asStr());
    // when it was written, once per block of messages
    std::string stamp;
    if (when > 0 && (m["author_id"].asStr() != f.lastAuthor || when - f.lastTime > 600))
        stamp = std::string(text.empty() ? "" : "\n") + "-# <t:" + std::to_string((long long)when) + ":f>";
    f.lastAuthor = m["author_id"].asStr();
    f.lastTime = when;
    if (f.hook.empty())
        text = "**" + name + "**: " + text;
    if (text.size() + stamp.size() <= 2000)
        text += stamp;

    Json body = jobj({{"content", clip(text, 2000)}, {"allowed_mentions", noPings()}});
    std::string path = "/channels/" + f.channel + "/messages";
    if (!f.hook.empty()) {
        body["username"] = hookName(name);
        body["avatar_url"] = avatarUrl(m, e_.cache.member(m["guild_id"].asStr(), m["author_id"].asStr()));
        path = "/webhooks/" + f.hook + "/" + f.token;
    }
    auto post = [&] {
        ApiOpts o;
        o.params = {{"wait", "true"}};
        if (files.empty())
            o.json = &body;
        else {
            std::string boundary = "vanguard" + randomHex(12);
            o.raw = multipart(boundary, body, files);
            o.rawType = "multipart/form-data; boundary=" + boundary;
        }
        return api_.call("POST", path, o);
    };
    Json sent;
    try {
        try {
            sent = post();
        } catch (const ApiError& ex) {
            if (ex.status != 400 && ex.status != 413)
                throw;
            // a name or file Discord doesn't like
            files.clear();
            if (body.has("username"))
                body["username"] = "Member";
            if (body["content"].asStr().empty())
                body["content"] = "-# a file could not be brought back";
            sent = post();
        }
    } catch (const ApiError& ex) {
        if (passing(ex)) {
            f.at--;
            throw;
        }
        // the channel or the webhook is gone again: the others go on
        f.dead = ex.status == 403 || ex.status == 404;
        return;
    }
    // from now on this is the message: deleting it in Discord marks the right one
    Json media = Json::array();
    for (const Json& a : sent["attachments"].arr())
        media.push(jarr({"FILE", a["url"].asStr()}));
    size_t n = 0;
    for (const Json& x : m["media"].arr())
        if (!isFile(x))
            media.push(x);
        else if (n < sent["attachments"].size())
            media.arrMut()[n++].arrMut()[0] = x.at(0);
    e_.store.repostMessage(m["id"].asStr(), sent["id"].text(), f.channel, media);
    t.messages++;
    t.files += (long long)files.size();
}

void Guard::closeFeed(const std::string& gid, Feed& f) {
    if (!f.hook.empty()) {
        try {
            // not through our own connection: that one is closed when the program ends
            e_.rest.call("DELETE", "/webhooks/" + f.hook + "/" + f.token);
        } catch (const ApiError&) {
        }
        std::lock_guard<std::mutex> l(mu_);
        mine_[f.hook] = nowSec() + 60;
        f.hook.clear();
    } else {
        std::lock_guard<std::mutex> l(mu_);
        if (mine_.count(f.channel))
            mine_[f.channel] = nowSec() + 5;
    }
    // stopped halfway (the program closes): the rest follows next time
    if (f.at < f.rows.size() && !f.dead)
        return;
    setState(gid, f.lostId, "state", "back");
    e_.modules.channelBack(gid, f.channel);
}

/// all channels at the same time, one message each in turn: Discord counts the speed per channel
void Guard::bringMessages(const std::string& gid, Tally& t) {
    Json c = e_.modules.cfg(gid, "antinuke");
    size_t limit = e_.getG("archive", true).asBool(true) ? (size_t)c["messages"].asInt() : 0;
    std::vector<Feed> feeds;
    long long total = 0;
    for (const Json& x : waiting(gid, "made", "channel")) {
        Feed f;
        f.lostId = x["id"].asStr();
        f.channel = x["new_id"].asStr();
        f.files = c["files"].asBool();
        if (!goOn(gid))
            break;
        // rows stays empty: nothing to bring back, the channel is done
        if (limit && holdsMessages(x["type"].asInt()))
            openFeed(gid, f, limit);
        total += (long long)f.rows.size();
        if (f.rows.empty())
            closeFeed(gid, f);
        else
            feeds.push_back(f);
    }
    step(gid, "Bringing the messages back", total);
    auto closeAll = [&] {
        for (Feed& f : feeds)
            closeFeed(gid, f);
    };
    try {
        while (!feeds.empty() && goOn(gid)) {
            // more was deleted in the meantime: the channels go first
            if (!waiting(gid, "queued", "channel").empty() || !waiting(gid, "queued", "role").empty())
                break;
            double from = nowSec();
            for (size_t i = 0; i < feeds.size();) {
                if (feeds[i].at < feeds[i].rows.size() && !feeds[i].dead) {
                    postNext(feeds[i], t);
                    advance(gid);
                }
                if (feeds[i].at >= feeds[i].rows.size() || feeds[i].dead) {
                    closeFeed(gid, feeds[i]);
                    feeds.erase(feeds.begin() + (long)i);
                } else
                    i++;
            }
            // Discord takes about 30 messages a minute per webhook
            if (!feeds.empty())
                api_.wait(std::max(0.0, 2.1 - (nowSec() - from)));
        }
    } catch (...) {
        closeAll();
        throw;
    }
    closeAll();
}

/// messages from before the protection was switched on, or written while the bot was away
void Guard::readHistory(const std::string& gid) {
    {
        std::lock_guard<std::mutex> l(mu_);
        server(gid).readHistory = false;
    }
    long long limit = e_.modules.cfg(gid, "antinuke")["messages"].asInt(), saved = 0;
    if (!limit || !e_.getG("archive", true).asBool(true))
        return;
    for (const Json& ch : e_.cache.textChannels(gid)) {
        std::string cid = ch["id"].text(), before;
        long long got = 0;
        bool known = false;
        while (got < limit && !known) {
            if (!goOn(gid))
                return;
            {
                // an attack doesn't wait for this
                std::lock_guard<std::mutex> l(mu_);
                if (hasWork(gid)) {
                    server(gid).readHistory = true;
                    return;
                }
            }
            std::vector<Json> page;
            try {
                page = rest_->history(cid, (int)std::min(100LL, limit - got), before);
            } catch (const ApiError& ex) {
                if (passing(ex))
                    return;
                break;
            }
            for (Json& m : page) {
                before = m["id"].text();
                if (e_.store.getMessage(before).isObj()) {
                    known = true;
                    continue;
                }
                m["guild_id"] = gid;
                Json row = e_.serialize(m);
                if (row["content"].asStr().empty() && row["media"].size() == 0)
                    continue;
                e_.store.saveMessage(row);
                saved++;
            }
            got += (long long)page.size();
            if (page.size() < 100)
                break;
            api_.wait(0.3);
        }
    }
    if (saved)
        e_.log("info", e_.mod.guildName(gid) + ": saved " + std::to_string(saved) +
                           " older messages, so they can be brought back.");
}

void Guard::report(const std::string& gid, const Tally& t) {
    if (!t.channels && !t.roles && !t.messages && !t.removed && !t.reverted && t.failed.empty())
        return;
    std::vector<std::string> did;
    auto add = [&](long long n, const char* one, const char* many) {
        if (n)
            did.push_back(std::to_string(n) + " " + (n == 1 ? one : many));
    };
    add(t.channels, "channel", "channels");
    add(t.roles, "role", "roles");
    add(t.messages, "message", "messages");
    add(t.files, "file", "files");
    std::string text = did.empty() ? "nothing" : join(did, ", ");
    std::vector<std::string> bad(t.failed.begin(),
                                 t.failed.begin() + (long)std::min<size_t>(10, t.failed.size()));
    Json card = embed("Rebuild", t.failed.empty() ? GREEN : AMBER,
                      {{"Put back", text},
                       {"Spam removed", t.removed ? std::to_string(t.removed) : ""},
                       {"Changes undone", t.reverted ? std::to_string(t.reverted) : ""},
                       {"Could not put back", join(bad, "\n")}});
    e_.log(t.failed.empty() ? "ok" : "warn", "Rebuild in " + e_.mod.guildName(gid) + ": put back " + text +
                                                 (bad.empty() ? "." : ". Problems: " + join(bad, "; ")));
    e_.logAction("\xF0\x9F\x9B\xA1 Anti-Nuke", gid, "REBUILD: put back " + text);
    e_.modules.alarm(gid, card,
                     "**Rebuild in " + e_.mod.guildName(gid) + "**\nPut back: " + text +
                         (bad.empty() ? "" : "\nCould not put back: " + join(bad, "; ")));
}

}  // namespace vg
