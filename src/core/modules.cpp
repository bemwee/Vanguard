// modules.cpp - what the optional modules do: event log, anti-nuke, names, keep-roles, auto replies,
// schedule, sticky, clean-up, bulk actions, numbers. Buttons, tickets, reports and suggestions are in
// modpanels.cpp; the settings are described in moddefs.cpp.
#include <algorithm>
#include "bot.h"
#include "modutil.h"
#include "staff.h"

namespace vg {
using namespace modutil;

Json Modules::cfg(const std::string& gid, const std::string& id) const {
    return modules::normalize(id, e_.store.getGs(gid, "module." + id));
}

void Modules::save(const std::string& gid, const std::string& id, const Json& c) {
    e_.store.setGs(gid, "module." + id, modules::normalize(id, c));
}

bool Modules::cooldown(const std::string& key, double sec, size_t allowed) {
    std::lock_guard<std::mutex> l(mu_);
    double now = nowSec();
    auto& v = cool_[key];
    v.erase(std::remove_if(v.begin(), v.end(), [&](double t) { return now - t >= sec; }), v.end());
    if (v.size() >= allowed)
        return false;
    v.push_back(now);
    return true;
}

// Log cards: collected, then sent together (a raid must not slow the moderation down)
void Modules::queueCard(const std::string& cid, const Json& em) {
    if (cid.empty())
        return;
    std::lock_guard<std::mutex> l(mu_);
    auto& q = queue_[cid];
    q.push_back(em);
    if (q.size() > 300)
        q.erase(q.begin(), q.begin() + 50);
}

void Modules::flushCards() {
    std::map<std::string, std::vector<Json>> all;
    {
        std::lock_guard<std::mutex> l(mu_);
        all.swap(queue_);
    }
    for (auto& kv : all) {
        size_t i = 0;
        int sent = 0;
        // Discord: 10 cards and 6000 characters per message, 5 messages per 5 s
        while (i < kv.second.size() && sent < 5) {
            Json arr = Json::array();
            size_t chars = 0;
            while (i < kv.second.size() && arr.size() < 10) {
                size_t n = kv.second[i].dump().size();
                if (arr.size() && chars + n > 5500)
                    break;
                chars += n;
                arr.push(kv.second[i++]);
            }
            try {
                e_.rest.send(kv.first, jobj({{"embeds", arr}, {"allowed_mentions", noPings()}}));
            } catch (const ApiError& ex) {
                e_.log("warn", std::string("Couldn't post to a log channel: ") + ex.what());
                i = kv.second.size();
            }
            sent++;
        }
        // the rest next time, still in order
        if (i < kv.second.size()) {
            std::lock_guard<std::mutex> l(mu_);
            auto& q = queue_[kv.first];
            q.insert(q.begin(), kv.second.begin() + (long)i, kv.second.end());
        }
    }
}

void Modules::logEvent(const std::string& gid, const char* option, const std::string& title, long long colour,
                       const std::vector<std::pair<std::string, std::string>>& fields,
                       const std::string& inChannel) {
    Json c = cfg(gid, "eventlog");
    if (!on(gid, "eventlog") || !c[option].asBool() || c["channel"].asStr().empty())
        return;
    if (!inChannel.empty()) {
        if (inChannel == c["channel"].asStr())
            return;
        std::string n = lower(e_.cache.channel(gid, inChannel)["name"].asStr());
        for (auto w : words(c["ignore"].asStr())) {
            if (w[0] == '#')
                w = w.substr(1);
            if (w == n || w == inChannel)
                return;
        }
    }
    queueCard(c["channel"].asStr(), embed(title, colour, fields));
}

// Events
void Modules::onEvent(const std::string& t, const Json& d) {
    std::string gid = d["guild_id"].text();
    if (t == "GUILD_CREATE") {
        std::lock_guard<std::mutex> l(mu_);
        for (const Json& v : d["voice_states"].arr())
            if (!v["channel_id"].text().empty())
                voice_[d["id"].text() + ":" + v["user_id"].text()] = v["channel_id"].text();
        return;
    }
    if (gid.empty())
        return;
    if (t == "MESSAGE_DELETE") {
        Json r = e_.store.getMessage(d["id"].text());
        if (!r.isObj() || r["is_bot"].asBool())
            return;
        std::string cid = d["channel_id"].text(), media;
        {
            std::lock_guard<std::mutex> l(mu_);
            sniped_[cid] = r;
        }
        for (const Json& m : r["media"].arr())
            media += m.at(0).asStr() + " " + m.at(1).asStr() + "\n";
        logEvent(gid, "deletes", "Message deleted", RED,
                 {{"Author", "<@" + r["author_id"].asStr() + "> " + r["author"].asStr()},
                  {"Channel", "<#" + cid + ">"},
                  {"Text", r["content"].asStr()},
                  {"Files", trim(media)}},
                 cid);
    } else if (t == "MESSAGE_DELETE_BULK")
        logEvent(gid, "deletes", std::to_string(d["ids"].size()) + " messages deleted at once", RED,
                 {{"Channel", "<#" + d["channel_id"].text() + ">"}}, d["channel_id"].text());
    else if (t == "GUILD_MEMBER_ADD") {
        const Json& u = d["user"];
        long long age = (long long)mod::accountAgeDays(u["id"].text());
        logEvent(gid, "joins", "Member joined", GREEN,
                 {{"Who", userTag(u)},
                  {"Account age",
                   std::to_string(age) + " day(s)" + (age < 7 ? "  \xE2\x9A\xA0 new account" : "")}});
        Json w = cfg(gid, "watch");
        if (on(gid, "watch"))
            for (const Json& x : w["items"].arr())
                if (x["user"].asStr() == u["id"].text())
                    queueCard(w["channel"].asStr(),
                              embed("Watched member joined", AMBER,
                                    {{"Who", userTag(u)}, {"Why watched", x["note"].asStr()}}));
        // not when Anti-Raid just removed them
        if (e_.cache.member(gid, u["id"].text()).isObj()) {
            giveRolesBack(gid, u["id"].text());
            checkName(gid, d);
        }
    } else if (t == "GUILD_MEMBER_REMOVE") {
        std::vector<std::string> rn;
        for (const Json& r : d["_old"]["roles"].arr()) {
            Json ro = e_.cache.role(gid, r.text());
            if (ro.isObj())
                rn.push_back(ro["name"].asStr());
        }
        logEvent(gid, "joins", "Member left", AMBER,
                 {{"Who", userTag(d["user"])}, {"Roles", join(rn, ", ")}});
        keepRoles(gid, d["_old"]);
        std::lock_guard<std::mutex> l(mu_);
        voice_.erase(gid + ":" + d["user"]["id"].text());
    } else if (t == "GUILD_MEMBER_UPDATE") {
        const Json& old = d["_old"];
        if (old.isObj()) {
            if (d.has("nick") && old["nick"].asStr() != d["nick"].asStr())
                logEvent(gid, "members", "Nickname changed", BLUE,
                         {{"Who", userTag(d["user"])},
                          {"Before", old["nick"].asStr().empty() ? "(none)" : old["nick"].asStr()},
                          {"After", d["nick"].asStr().empty() ? "(none)" : d["nick"].asStr()}});
            if (d["roles"].isArr() && old["roles"].isArr()) {
                std::vector<std::string> plus, minus;
                auto nm = [&](const std::string& id) {
                    Json r = e_.cache.role(gid, id);
                    return r.isObj() ? r["name"].asStr() : id;
                };
                for (const Json& r : d["roles"].arr())
                    if (!hasRole(old, r.text()))
                        plus.push_back(nm(r.text()));
                for (const Json& r : old["roles"].arr())
                    if (!hasRole(d, r.text()))
                        minus.push_back(nm(r.text()));
                if (!plus.empty() || !minus.empty())
                    logEvent(gid, "members", "Roles changed", BLUE,
                             {{"Who", userTag(d["user"])},
                              {"Added", join(plus, ", ")},
                              {"Removed", join(minus, ", ")}});
            }
        }
        checkName(gid, e_.cache.member(gid, d["user"]["id"].text()));
    } else if (t == "GUILD_BAN_ADD")
        logEvent(gid, "bans", "Member banned", RED, {{"Who", userTag(d["user"])}});
    else if (t == "GUILD_BAN_REMOVE")
        logEvent(gid, "bans", "Member unbanned", GREEN, {{"Who", userTag(d["user"])}});
    else if (t == "CHANNEL_CREATE")
        logEvent(gid, "server", "Channel created", GREEN, {{"Channel", "#" + d["name"].asStr()}});
    else if (t == "CHANNEL_DELETE") {
        logEvent(gid, "server", "Channel deleted", RED, {{"Channel", "#" + d["name"].asStr()}});
        // a ticket channel deleted by hand: the ticket is closed
        std::lock_guard<std::mutex> l(stateMu_);
        Json all = e_.store.getGs(gid, "tickets");
        bool ch = false;
        for (Json& x : all.arrMut())
            if (x["channel"].asStr() == d["id"].text() && x["open"].asBool()) {
                x["open"] = false;
                x["closed_by"] = "channel deleted";
                ch = true;
            }
        if (ch)
            e_.store.setGs(gid, "tickets", all);
    } else if (t == "CHANNEL_UPDATE") {
        if (d["_old"].isObj() && d["_old"]["name"].asStr() != d["name"].asStr())
            logEvent(gid, "server", "Channel renamed", BLUE,
                     {{"Before", "#" + d["_old"]["name"].asStr()}, {"After", "#" + d["name"].asStr()}});
    } else if (t == "GUILD_ROLE_CREATE")
        logEvent(gid, "server", "Role created", GREEN, {{"Role", d["role"]["name"].asStr()}});
    else if (t == "GUILD_ROLE_DELETE")
        logEvent(gid, "server", "Role deleted", RED,
                 {{"Role", d["_old"].isObj() ? d["_old"]["name"].asStr() : d["role_id"].text()}});
    else if (t == "VOICE_STATE_UPDATE") {
        std::string key = gid + ":" + d["user_id"].text(), now = d["channel_id"].text(), was;
        {
            std::lock_guard<std::mutex> l(mu_);
            auto it = voice_.find(key);
            if (it != voice_.end())
                was = it->second;
            if (now.empty())
                voice_.erase(key);
            else
                voice_[key] = now;
        }
        // only muted / started a stream
        if (was == now)
            return;
        std::string who = "<@" + d["user_id"].text() + "> " + d["member"]["user"]["username"].asStr();
        logEvent(gid, "voice",
                 was.empty()   ? "Joined voice"
                 : now.empty() ? "Left voice"
                               : "Moved in voice",
                 BLUE,
                 {{"Who", who},
                  {"From", was.empty() ? "" : "<#" + was + ">"},
                  {"To", now.empty() ? "" : "<#" + now + ">"}});
    } else if (t == "GUILD_AUDIT_LOG_ENTRY_CREATE")
        auditEntry(gid, d);
}

void Modules::onEdit(const Json& before, const Json& m) {
    if (!before.isObj() || m["author"]["bot"].asBool() || before["content"].asStr() == m["content"].asStr())
        return;
    std::string gid = m["guild_id"].text(), cid = m["channel_id"].text();
    logEvent(gid, "edits", "Message edited", BLUE,
             {{"Author", "<@" + m["author"]["id"].text() + "> " + m["author"]["username"].asStr()},
              {"Channel", "<#" + cid + ">"},
              {"Before", before["content"].asStr()},
              {"After", m["content"].asStr()},
              {"Link", messageLink(gid, cid, m["id"].text())}},
             cid);
}

void Modules::onMessage(const Json& m) {
    if (m["author"]["bot"].asBool() || !m["webhook_id"].isNull())
        return;
    std::string gid = m["guild_id"].text(), cid = m["channel_id"].text(), uid = m["author"]["id"].text(),
                text = m["content"].asStr(), low = lower(trim(text));
    Json w = cfg(gid, "watch");
    if (on(gid, "watch") && cid != w["channel"].asStr())
        for (const Json& x : w["items"].arr())
            if (x["user"].asStr() == uid) {
                queueCard(w["channel"].asStr(), embed("Watched member wrote", AMBER,
                                                      {{"Who", userTag(m["author"])},
                                                       {"Where", "<#" + cid + ">"},
                                                       {"Text", text.empty() ? "(no text)" : text},
                                                       {"Why watched", x["note"].asStr()},
                                                       {"Link", messageLink(gid, cid, m["id"].text())}}));
                break;
            }
    Json st = cfg(gid, "sticky");
    if (st["enabled"].asBool())
        for (const Json& x : st["items"].arr())
            if (x["channel"].asStr() == cid) {
                std::lock_guard<std::mutex> l(mu_);
                stickyDirty_[gid + ":" + cid] = true;
            }
    if (low == "!help" && helpAsked(m))
        return;
    Json ar = cfg(gid, "autoreply");
    if (!ar["enabled"].asBool() || low.empty())
        return;
    for (const Json& x : ar["items"].arr()) {
        std::string trig = lower(trim(x["trigger"].asStr())), how = x["match"].asStr();
        if (trig.empty() || x["reply"].asStr().empty())
            continue;
        bool hit = how == "is exactly"    ? low == trig
                   : how == "starts with" ? startsWith(low, trig)
                                          : contains(low, trig);
        if (!hit)
            continue;
        double wait = (double)ar["cooldown"].asInt();
        if (wait > 0 && !cooldown("ar:" + cid + ":" + trig, wait))
            return;
        std::string out = mod::render(x["reply"].asStr(), {{"mention", "<@" + uid + ">"},
                                                           {"user", m["author"]["username"].asStr()},
                                                           {"server", e_.mod.guildName(gid)}});
        try {
            e_.rest.send(cid, jobj({{"content", clip(out, 1990)},
                                    {"allowed_mentions", jobj({{"users", jarr({uid})}})},
                                    {"message_reference", jobj({{"message_id", m["id"].text()},
                                                                {"fail_if_not_exists", false}})}}));
        } catch (const ApiError& ex) {
            e_.log("warn", std::string("Auto reply failed: ") + ex.what());
        }
        return;
    }
}

// Discord can't show an ordinary message to one person only, but it can do that for the answer to a button.
// So "!help" is answered with a button, and the button with the private list.
bool Modules::helpAsked(const Json& m) {
    std::string gid = m["guild_id"].text(), cid = m["channel_id"].text(), uid = m["author"]["id"].text();
    Json c = cfg(gid, "staff"), member = m["member"];
    member["user"] = m["author"];
    if (!c["enabled"].asBool() || !c["help"].asBool() || staff::level(e_, gid, member) == staff::NOBODY)
        return false;
    if (!cooldown("help:" + gid + ":" + uid, 10))
        return true;
    try {
        Json sent = e_.rest.send(
            cid, jobj({{"content",
                        "<@" + uid + "> press the button to see your commands. Only you will see them."},
                       {"allowed_mentions", noPings()},
                       {"components", jarr({row({btn("vg:help:" + uid, "Show my commands", 1)})})}}));
        std::lock_guard<std::mutex> l(mu_);
        drops_.push_back({cid, sent["id"].text(), nowSec() + 60});
    } catch (const ApiError& ex) {
        e_.log("warn", std::string("!help couldn't be answered: ") + ex.what());
        return true;
    }
    dropMessage(cid, m["id"].text());
    return true;
}

void Modules::dropMessage(const std::string& cid, const std::string& mid) {
    if (mid.empty())
        return;
    {
        std::lock_guard<std::mutex> l(mu_);
        drops_.erase(
            std::remove_if(drops_.begin(), drops_.end(), [&](const Drop& d) { return d.message == mid; }),
            drops_.end());
    }
    try {
        e_.rest.deleteMessage(cid, mid);
    } catch (const ApiError&) {
        // already gone, or the bot may not delete messages here
    }
}

// Anti-nuke
bool Modules::trusted(const std::string& gid, const std::string& uid) const {
    if (uid.empty() || uid == e_.cache.me()["id"].text() || uid == e_.cache.ownerId(gid))
        return true;
    for (const auto& w : words(cfg(gid, "antinuke")["trusted"].asStr()))
        if (mod::parseId(w) == uid)
            return true;
    return false;
}

void Modules::auditEntry(const std::string& gid, const Json& d) {
    long long a = d["action_type"].asInt();
    std::string uid = d["user_id"].text(), target = d["target_id"].text();
    const char* kind = a == 12              ? "channels"
                       : a == 32            ? "roles"
                       : a == 22            ? "bans"
                       : a == 20            ? "kicks"
                       : a == 50            ? "webhooks"
                       : a == 10 || a == 30 ? "made"
                       : a == 11 || a == 31 ? "edits"
                                            : nullptr;
    if (kind)
        countDestructive(gid, uid, kind);
    if (!on(gid, "antinuke") || trusted(gid, uid)) {
        // the owner hands the roles back: all is forgiven
        if (a == 25 && uid != e_.cache.me()["id"].text() && e_.guard.isCulprit(gid, target))
            e_.guard.forgive(gid, target);
        return;
    }
    // "remove inactive members" is one entry for all of them
    if (a == 21)
        countDestructive(gid, uid, "kicks",
                         std::max(1LL, std::atoll(d["options"]["members_removed"].text().c_str())));
    // everyone in the server gets moderator powers: that is never a mistake
    if (a == 31 && target == gid)
        for (const Json& c : d["changes"].arr()) {
            const uint64_t strong = P::ADMINISTRATOR | P::MANAGE_GUILD | P::MANAGE_ROLES |
                                    P::MANAGE_CHANNELS | P::BAN_MEMBERS | P::KICK_MEMBERS |
                                    P::MANAGE_WEBHOOKS;
            uint64_t added = permBits(c["new_value"]) & ~permBits(c["old_value"]);
            if (c["key"].asStr() == "permissions" && (added & strong))
                tripped(gid, uid, "gave @everyone moderator powers");
        }
    // a friend gives the griefer their roles back
    if (a == 25 && e_.guard.isCulprit(gid, target)) {
        Json m = e_.rest.getMember(gid, target);
        if (!m.isObj() || !modules::riskyRole(e_.cache.perms(gid, m)))
            return;
        bool stopped = false;
        std::string what = strip(gid, m, "Anti-nuke: got roles back from somebody else", stopped);
        alarm(gid,
              embed("\xF0\x9F\x9A\xA8 Anti-nuke", 0xFF2D55,
                    {{"Who", userTag(m["user"])},
                     {"What happened", "<@" + uid + "> gave them roles again after they were caught."},
                     {"Result", what}}),
              "");
    }
}

void Modules::countDestructive(const std::string& gid, const std::string& uid, const std::string& kind,
                               long long times) {
    Json c = cfg(gid, "antinuke");
    if (!c["enabled"].asBool() || trusted(gid, uid))
        return;
    double now = nowSec(), win = (double)c["seconds"].asInt();
    long long allowed = c[kind].asInt(), quick = 0, hour = 0;
    // one deletion every minute empties a server too
    long long slow = kind == "channels" || kind == "roles" ? std::max(5LL, allowed * 5) : 0;
    {
        std::lock_guard<std::mutex> l(mu_);
        auto& v = nuke_[gid + ":" + uid + ":" + kind];
        v.erase(std::remove_if(v.begin(), v.end(), [&](double t) { return now - t > 3600; }), v.end());
        v.insert(v.end(), (size_t)std::min(1000LL, times), now);
        hour = (long long)v.size();
        for (double t : v)
            if (now - t <= win)
                quick++;
        // still within what is allowed
        if (quick <= allowed && !(slow && hour > slow))
            return;
        v.clear();
    }
    static const std::map<std::string, const char*> did = {{"channels", "channels deleted"},
                                                           {"roles", "roles deleted"},
                                                           {"bans", "bans"},
                                                           {"kicks", "kicks"},
                                                           {"webhooks", "new webhooks"},
                                                           {"made", "new channels / roles"},
                                                           {"edits", "channels / roles changed"}};
    bool fast = quick > allowed;
    tripped(gid, uid,
            std::to_string(fast ? quick : hour) + " " + did.at(kind) + " in " +
                (fast ? std::to_string(c["seconds"].asInt()) + "s" : std::string("one hour")));
}

std::string Modules::strip(const std::string& gid, const Json& member, const std::string& why,
                           bool& stopped) {
    const std::string by = "\xF0\x9F\x9B\xA1 Anti-Nuke", uid = member["user"]["id"].text();
    double top = e_.cache.top(gid, e_.mod.member(gid, e_.cache.me()["id"].text()));
    Json keep = Json::array(), taken = Json::array();
    std::vector<std::string> above;
    uint64_t left = 0;
    for (const Json& x : member["roles"].arr()) {
        Json r = e_.cache.role(gid, x.text());
        // Discord doesn't let anyone remove those (server boosters)
        bool stays = r["managed"].asBool(), high = r.isObj() && r["position"].asNum() >= top;
        if (!stays && !high) {
            taken.push(x);
            continue;
        }
        keep.push(x);
        left |= permBits(r["permissions"]);
        if (high)
            above.push_back(r["name"].asStr());
    }
    if (taken.size()) {
        e_.rest.editMember(gid, uid, jobj({{"roles", keep}}), mod::cleanReason(by, why));
        e_.cache.setMemberRoles(gid, uid, keep);
        e_.guard.stripped(gid, member["user"], taken);
        e_.mod.record(gid, member["user"], "strip", why, by, "anti-nuke");
    }
    stopped = !modules::riskyRole(left);
    if (stopped)
        return above.empty() ? "all roles taken away" : "all roles with power taken away";
    return "COULD NOT STOP THEM: the bot's role is below \xE2\x80\x9C" + join(above, ", ") +
           "\xE2\x80\x9D. Take that role away yourself, then drag the bot's role to the top.";
}

void Modules::tripped(const std::string& gid, const std::string& uid, const std::string& did) {
    Json c = cfg(gid, "antinuke");
    const std::string by = "\xF0\x9F\x9B\xA1 Anti-Nuke", why = "Anti-nuke: " + did;
    std::string act = c["action"].asStr(), what;
    Json user = jobj({{"id", uid}, {"username", uid}});
    bool stopped = false;
    try {
        Resolved r = e_.mod.resolve(gid, uid);
        user = r.user;
        Act a;
        a.gid = gid;
        a.uid = uid;
        a.reason = why;
        a.by = by;
        a.source = "anti-nuke";
        a.dm = 0;
        // a bot keeps its own role for as long as it is here
        if (act == "strip roles" && r.user["bot"].asBool())
            act = "kick";
        if (act == "ban") {
            e_.mod.ban(a);
            what = "banned";
            stopped = true;
        } else if (act == "kick") {
            e_.mod.kick(a);
            what = "kicked";
            stopped = true;
        } else if (act == "alert only")
            what = "nothing (alert only)";
        else if (!r.member.isObj()) {
            what = "already gone from the server";
            stopped = true;
        } else
            what = strip(gid, r.member, why, stopped);
    } catch (const Cancelled&) {
        throw;
    } catch (const std::exception& ex) {
        what = std::string("COULD NOT STOP THEM: ") + ex.what();
    }
    // rebuilding while they can still delete would never end
    bool putBack = stopped && c["rebuild"].asBool();
    if (stopped)
        e_.guard.caught(gid, uid, putBack);
    e_.log("error", "ANTI-NUKE in " + e_.mod.guildName(gid) + ": " + user["username"].asStr() + " - " + why +
                        " - " + what);
    e_.logAction(by, gid, user["username"].asStr() + ": " + why + " \xE2\x86\x92 " + what);
    std::string next = putBack ? "What they deleted is being put back now."
                               : "Open Anti-Nuke in Vanguard, or use /rebuild, to put things back.";
    alarm(gid,
          embed("\xF0\x9F\x9A\xA8 Anti-nuke", 0xFF2D55,
                {{"Who", userTag(user)}, {"What they did", why}, {"Result", what}, {"Next", next}}),
          "\xF0\x9F\x9A\xA8 **Anti-nuke in " + e_.mod.guildName(gid) + "**\n" + user["username"].asStr() +
              " (" + uid + "): " + why + "\nResult: " + what + "\n" + next);
}

void Modules::alarm(const std::string& gid, const Json& card, const std::string& dm) {
    std::string owner = e_.cache.ownerId(gid), ch = cfg(gid, "antinuke")["channel"].asStr();
    if (ch.empty())
        ch = e_.mod.cfg(gid)["modlog_channel"].asStr();
    if (!ch.empty()) {
        try {
            e_.rest.send(ch, jobj({{"content", "<@" + owner + ">"},
                                   {"allowed_mentions", jobj({{"users", jarr({owner})}})},
                                   {"embeds", jarr({card})}}));
        } catch (const ApiError&) {
            // the channel may be one of those that were deleted
        }
    }
    if (dm.empty())
        return;
    try {
        e_.rest.dm(owner, dm);
    } catch (const ApiError&) {
    }
}

// Names + roles of people who come back
void Modules::checkName(const std::string& gid, const Json& m) {
    Json c = cfg(gid, "names");
    if (!c["enabled"].asBool() || !m["user"].isObj() || m["user"]["bot"].asBool())
        return;
    std::string uid = m["user"]["id"].text();
    if (uid == e_.cache.ownerId(gid) || hasPerm(e_.cache.perms(gid, m), P::MANAGE_MESSAGES))
        return;
    std::string shown = !m["nick"].asStr().empty()                  ? m["nick"].asStr()
                        : !m["user"]["global_name"].asStr().empty() ? m["user"]["global_name"].asStr()
                                                                    : m["user"]["username"].asStr();
    const std::vector<std::string> list = words(c["words"].asStr());
    bool hoist = c["dehoist"].asBool();
    auto bad = [&](const std::string& n) {
        std::string l = lower(n);
        for (const auto& w : list)
            if (contains(l, w))
                return true;
        return false;
    };
    auto hoisted = [&](const std::string& n) {
        return hoist && modules::dehoist(n) != trim(n);
    };
    std::string want, why;
    if (bad(shown)) {
        want = c["replace"].asStr();
        why = "word";
    } else if (hoisted(shown)) {
        want = modules::dehoist(shown);
        why = "leading symbols";
    } else
        return;
    if (want.empty())
        want = c["replace"].asStr();
    // the replacement itself must pass, or this would never stop
    if (bad(want) || hoisted(want))
        want = "Member";
    // someone who keeps changing it back can't keep the bot busy
    if (want == shown || !cooldown("nm:" + gid + ":" + uid, 60, 3))
        return;
    try {
        Act a;
        a.gid = gid;
        a.uid = uid;
        a.by = "\xF0\x9F\xA4\x96 Name filter";
        e_.mod.nick(a, want);
    } catch (const Cancelled&) {
        throw;
    } catch (const std::exception& ex) {
        e_.log("warn", "Name filter couldn't rename " + shown + " (" + why + "): " + ex.what());
    }
}

void Modules::keepRoles(const std::string& gid, const Json& old) {
    if (!old["user"].isObj() || old["user"]["bot"].asBool() || !on(gid, "rolekeep"))
        return;
    Json ids = Json::array();
    for (const Json& r : old["roles"].arr()) {
        Json ro = e_.cache.role(gid, r.text());
        if (ro.isObj() && !ro["managed"].asBool() && !modules::riskyRole(permBits(ro["permissions"])))
            ids.push(r.text());
    }
    std::lock_guard<std::mutex> l(stateMu_);
    Json all = e_.store.getGs(gid, "rolekeep");
    if (!all.isObj())
        all = Json::object();
    std::string uid = old["user"]["id"].text();
    all.erase(uid);
    if (ids.size())
        all[uid] = ids;
    while (all.size() > 3000)
        all.erase(std::string(all.keys()[0]));
    e_.store.setGs(gid, "rolekeep", all);
}

void Modules::giveRolesBack(const std::string& gid, const std::string& uid) {
    if (!on(gid, "rolekeep"))
        return;
    Json ids;
    {
        std::lock_guard<std::mutex> l(stateMu_);
        Json all = e_.store.getGs(gid, "rolekeep");
        if (!all.has(uid))
            return;
        ids = all[uid];
        all.erase(uid);
        e_.store.setGs(gid, "rolekeep", all);
    }
    Act a;
    a.gid = gid;
    a.uid = uid;
    a.by = "\xF0\x9F\xA4\x96 Keep roles";
    for (const Json& r : ids.arr()) {
        // checked again: the role may have changed since
        Json ro = e_.cache.role(gid, r.asStr());
        if (!ro.isObj() || modules::riskyRole(permBits(ro["permissions"])))
            continue;
        try {
            e_.mod.role(a, r.asStr(), true);
        } catch (const Cancelled&) {
            throw;
        } catch (const std::exception& ex) {
            e_.log("warn", std::string("Couldn't give a role back: ") + ex.what());
        }
    }
}

// Watchlist, last deleted message, voice
std::string Modules::watch(const std::string& gid, const std::string& uid, const std::string& note, bool add,
                           const std::string& by) {
    if (add)
        e_.needPremium("watch");
    std::lock_guard<std::mutex> l(stateMu_);
    Json c = cfg(gid, "watch");
    Json items = Json::array();
    bool had = false;
    for (const Json& x : c["items"].arr()) {
        if (x["user"].asStr() == uid)
            had = true;
        else
            items.push(x);
    }
    if (!add && !had)
        throw UserError("That person is not on the watchlist.");
    if (add && c["channel"].asStr().empty())
        throw UserError("Pick the watchlist channel in Vanguard first (Names & Watchlist page).");
    if (add && items.size() >= 100)
        throw UserError("The watchlist is full (100 people).");
    if (add) {
        items.push(jobj({{"user", uid}, {"note", note}}));
        c["enabled"] = true;
    }
    c["items"] = items;
    save(gid, "watch", c);
    e_.logAction(by, gid,
                 std::string(add ? "WATCH " : "UNWATCH ") + uid + (note.empty() ? "" : " (" + note + ")"));
    return add ? "Now watching <@" + uid + ">." : "No longer watching <@" + uid + ">.";
}

Json Modules::snipe(const std::string& gid, const std::string& cid) const {
    std::lock_guard<std::mutex> l(mu_);
    auto it = sniped_.find(cid);
    return it == sniped_.end() || it->second["guild_id"].asStr() != gid ? Json() : it->second;
}

Json Modules::voice(const std::string& gid, const std::string& uid, const std::string& what,
                    const std::string& cid, const std::string& by, const Json& actor) {
    Resolved r = e_.mod.resolve(gid, uid);
    if (!r.member.isObj())
        throw UserError("That user is not in the server.");
    e_.mod.checkCanAct(gid, r.member, actor);
    Json patch;
    std::string done, n = Moderator::name(r.user);
    if (what == "mute") {
        patch = jobj({{"mute", true}});
        done = "Muted " + n + " in voice.";
    } else if (what == "unmute") {
        patch = jobj({{"mute", false}});
        done = "Unmuted " + n + " in voice.";
    } else if (what == "deafen") {
        patch = jobj({{"deaf", true}});
        done = "Deafened " + n + ".";
    } else if (what == "undeafen") {
        patch = jobj({{"deaf", false}});
        done = "Undeafened " + n + ".";
    } else if (what == "disconnect") {
        patch = jobj({{"channel_id", Json()}});
        done = "Disconnected " + n + " from voice.";
    } else if (what == "move") {
        Json ch = e_.cache.channel(gid, cid);
        long long t = ch["type"].asInt(-1);
        if (t != 2 && t != 13)
            throw UserError("Pick a voice channel to move them to.");
        patch = jobj({{"channel_id", cid}});
        done = "Moved " + n + " to " + ch["name"].asStr() + ".";
    } else
        throw UserError("Unknown voice action.");
    try {
        e_.rest.editMember(gid, r.user["id"].text(), patch, mod::cleanReason(by, "voice " + what));
    } catch (const ApiError& ex) {
        if (ex.code == 40032)
            throw UserError(n + " is not in a voice channel.");
        throw;
    }
    e_.logAction(by, gid, "VOICE " + what + " " + n);
    return jobj({{"ok", true}, {"text", done}});
}

// Many people at once
bool Modules::on(const std::string& gid, const std::string& id) const {
    return cfg(gid, id)["enabled"].asBool() && (!premium::needs(id) || e_.premium());
}

Json Modules::massBan(const std::string& gid, const std::string& text, const std::string& reasonIn, int days,
                      const std::string& by, const Json& actor) {
    e_.needPremium("bulk");
    std::vector<std::string> ids;
    std::set<std::string> seen;
    std::string cur, reason = reasonIn.empty() ? "mass ban" : reasonIn;
    for (char c : text + " ") {
        if (c >= '0' && c <= '9')
            cur += c;
        else {
            if (!cur.empty() && cur.size() <= 21 && seen.insert(cur).second)
                ids.push_back(cur);
            cur.clear();
        }
    }
    if (ids.empty())
        throw UserError("Paste the user IDs first (long numbers, separated by spaces, commas or new lines).");
    if (ids.size() > 200)
        throw UserError("At most 200 people at a time - you pasted " + std::to_string(ids.size()) + ".");
    Json want = Json::array(), skipped = Json::array(), done = Json::array(), failed = Json::array();
    for (const auto& id : ids) {
        try {
            e_.mod.checkCanAct(gid, e_.mod.member(gid, id), actor);
            want.push(id);
        } catch (const UserError& ex) {
            skipped.push(jobj({{"id", id}, {"why", std::string(ex.what())}}));
        }
    }
    long long del = (long long)std::max(0, std::min(7, days)) * 86400;
    if (want.size())
        try {
            Json r = e_.rest.bulkBan(gid, want, del, mod::cleanReason(by, reason));
            done = r["banned_users"];
            failed = r["failed_users"];
        } catch (const ApiError& ex) {
            // "none of them could be banned"
            if (ex.code == 500000)
                failed = want;
            else if (ex.status != 403)
                throw;
            // the bulk call needs 'Manage Server': one by one works without it
            else
                for (const Json& id : want.arr()) {
                    try {
                        e_.rest.ban(gid, id.text(), mod::cleanReason(by, reason), del);
                        done.push(id);
                    } catch (const ApiError&) {
                        failed.push(id);
                    }
                }
        }
    for (const Json& id : done.arr()) {
        Json m = e_.cache.member(gid, id.text());
        CaseInput in;
        in.userId = id.text();
        in.userName = m.isObj() ? Moderator::name(m["user"]) : id.text();
        in.action = "ban";
        in.reason = reason;
        in.moderator = by;
        in.source = "mass ban";
        e_.store.closeTempbans(gid, id.text());
        e_.store.addCase(gid, in);
        e_.cache.dropMember(gid, id.text());
    }
    std::string t = "Banned " + std::to_string(done.size()) + " of " + std::to_string(ids.size()) + ".";
    if (skipped.size())
        t += " Skipped " + std::to_string(skipped.size()) + " (staff, or above the bot).";
    if (failed.size())
        t += " Discord refused " + std::to_string(failed.size()) + ".";
    e_.logAction(by, gid, "MASS BAN: " + t + " \xE2\x80\x94 " + reason);
    // one card, not two hundred
    queueCard(e_.mod.cfg(gid)["modlog_channel"].asStr(),
              embed("Mass ban", 0xFF2D55, {{"Moderator", by}, {"Result", t}, {"Reason", reason}}));
    return jobj({{"ok", true}, {"banned", done}, {"failed", failed}, {"skipped", skipped}, {"text", t}});
}

Json Modules::recentJoins(const std::string& gid, long long minutes, long long maxAge) {
    double from = nowSec() - (double)minutes * 60;
    std::string me = e_.cache.me()["id"].text();
    std::vector<Json> hit;
    for (const Json& m : e_.api.members(gid)) {
        double j = parseIso(m["joined_at"].asStr());
        std::string id = m["user"]["id"].text();
        double age = mod::accountAgeDays(id);
        if (!m["user"].isObj() || j <= 0 || j < from || m["user"]["bot"].asBool() || id == me ||
            id == e_.cache.ownerId(gid) || (maxAge > 0 && age > (double)maxAge))
            continue;
        e_.cache.putMember(gid, m);
        hit.push_back(jobj({{"id", id},
                            {"name", m["user"]["username"].asStr()},
                            {"joined", m["joined_at"].asStr()},
                            {"age_days", (long long)age},
                            {"roles", (long long)m["roles"].size()}}));
    }
    std::stable_sort(hit.begin(), hit.end(), [](const Json& a, const Json& b) {
        return parseIso(a["joined"].asStr()) > parseIso(b["joined"].asStr());
    });
    Json rows = Json::array();
    for (auto& h : hit)
        rows.push(h);
    return jobj({{"rows", rows}});
}

Json Modules::cleanJoins(const std::string& gid, long long minutes, long long maxAge,
                         const std::string& action, const std::string& reason, const std::string& by) {
    e_.needPremium("bulk");
    if (action != "kick" && action != "ban")
        throw UserError("Pick kick or ban.");
    Json rows = recentJoins(gid, minutes, maxAge)["rows"];
    std::string why = reason.empty() ? "clean-up of recent joins" : reason, last;
    long long n = 0, bad = 0;
    if (rows.size() == 0)
        return jobj(
            {{"ok", true}, {"done", 0}, {"failed", 0}, {"text", "Nobody matches - nothing was done."}});
    if (action == "ban")
        for (size_t i = 0; i < rows.size(); i += 200) {
            std::string ids;
            for (size_t j = i; j < std::min(rows.size(), i + 200); j++)
                ids += rows.at(j)["id"].asStr() + " ";
            Json r = massBan(gid, ids, why, 1, by);
            n += (long long)r["banned"].size();
            bad += (long long)(r["failed"].size() + r["skipped"].size());
        }
    else
        for (const Json& r : rows.arr()) {
            Act a;
            a.gid = gid;
            a.uid = r["id"].asStr();
            a.reason = why;
            a.by = by;
            a.source = "clean-up";
            a.dm = 0;
            try {
                e_.mod.kick(a);
                n++;
            } catch (const Cancelled&) {
                throw;
            } catch (const std::exception& ex) {
                bad++;
                last = ex.what();
            }
        }
    std::string t =
        std::string(action == "ban" ? "Banned " : "Kicked ") + std::to_string(n) + " recent join(s)." +
        (bad ? " " + std::to_string(bad) + " couldn't be removed" + (last.empty() ? "." : ": " + last) : "");
    e_.logAction(by, gid, "CLEAN-UP " + t);
    return jobj({{"ok", true}, {"done", n}, {"failed", bad}, {"text", t}});
}

// Numbers
typedef std::map<std::string, long long> Counts;

static std::vector<std::pair<std::string, long long>> topOf(const Counts& m, size_t n) {
    std::vector<std::pair<std::string, long long>> v(m.begin(), m.end());
    std::stable_sort(v.begin(), v.end(),
                     [](const std::pair<std::string, long long>& a,
                        const std::pair<std::string, long long>& b) { return a.second > b.second; });
    if (v.size() > n)
        v.resize(n);
    return v;
}

Json Modules::insights(const std::string& gid, long long days) const {
    e_.needPremium("insights");
    std::string since = isoUtc(nowSec() - (double)days * 86400.0);
    CaseQuery q;
    q.limit = 5000;
    std::map<std::string, Counts> mods;
    Counts total, kinds, users, perDay;
    std::map<std::string, std::string> names;
    long long all = 0;
    for (const Json& c : e_.store.listCases(gid, q)) {
        if (c["ts"].asStr() < since)
            continue;
        std::string a = c["action"].asStr(), by = c["moderator"].asStr();
        all++;
        mods[by][a]++;
        total[by]++;
        kinds[a]++;
        perDay[c["ts"].asStr().substr(0, 10)]++;
        if (a != "unban" && a != "untimeout") {
            users[c["user_id"].asStr()]++;
            names[c["user_id"].asStr()] = c["user_name"].asStr();
        }
    }
    Json jm = Json::array(), jk = Json::array(), ju = Json::array(), jd = Json::array();
    for (auto& kv : topOf(total, 25)) {
        Counts& m = mods[kv.first];
        jm.push(jobj({{"name", kv.first},
                      {"total", kv.second},
                      {"warn", m["warn"]},
                      {"timeout", m["timeout"]},
                      {"kick", m["kick"] + m["softban"]},
                      {"ban", m["ban"] + m["tempban"]}}));
    }
    for (auto& kv : topOf(kinds, 20))
        jk.push(jobj({{"name", kv.first}, {"n", kv.second}}));
    for (auto& kv : topOf(users, 10))
        ju.push(jobj({{"id", kv.first}, {"name", names[kv.first]}, {"n", kv.second}}));
    for (long long i = std::min(days, 30LL) - 1; i >= 0; i--) {
        std::string d = isoUtc(nowSec() - (double)i * 86400.0).substr(0, 10);
        auto it = perDay.find(d);
        jd.push(jobj({{"day", d}, {"n", it == perDay.end() ? 0LL : it->second}}));
    }
    return jobj(
        {{"total", all}, {"days", days}, {"mods", jm}, {"kinds", jk}, {"users", ju}, {"per_day", jd}});
}

// Every few seconds
void Modules::runSchedule(const std::string& gid) {
    Json c = cfg(gid, "schedule");
    if (!c["enabled"].asBool())
        return;
    Json st = e_.store.getGs(gid, "schedule_next");
    if (!st.isObj())
        st = Json::object();
    Json next = Json::object();
    double now = nowSec();
    bool changed = false;
    std::vector<std::pair<std::string, std::string>> send;
    for (const Json& x : c["items"].arr()) {
        std::string cid = x["channel"].asStr(), text = x["text"].asStr();
        if (cid.empty() || trim(text).empty())
            continue;
        double every = (double)std::max(300LL, mod::parseDuration(x["every"].asStr(), 'h'));
        std::string key = cid + "|" + x["every"].asStr() + "|" + text;
        // a new entry starts counting now
        double at = st.has(key) ? st[key].asNum() : now + every;
        // one message, even when the program was closed for a week
        if (now >= at) {
            send.push_back({cid, text});
            at = now + every;
        }
        if (!st.has(key) || st[key].asNum() != at)
            changed = true;
        next[key] = at;
    }
    // saved first: a failing channel can't make it post over and over
    if (changed || next.size() != st.size())
        e_.store.setGs(gid, "schedule_next", next);
    for (auto& s : send) {
        try {
            e_.rest.send(s.first, jobj({{"content", clip(s.second, 1990)},
                                        {"allowed_mentions", jobj({{"parse", jarr({"users", "roles"})}})}}));
        } catch (const ApiError& ex) {
            e_.log("warn", std::string("A scheduled message couldn't be posted: ") + ex.what());
        }
    }
}

void Modules::runSticky(const std::string& gid) {
    Json c = cfg(gid, "sticky");
    if (!c["enabled"].asBool())
        return;
    for (const Json& x : c["items"].arr()) {
        std::string cid = x["channel"].asStr(), key = gid + ":" + cid, text = x["text"].asStr();
        if (cid.empty() || trim(text).empty())
            continue;
        Json st = e_.store.getGs(gid, "sticky_ids");
        if (!st.isObj())
            st = Json::object();
        bool fresh = st[cid]["text"].asStr() != text;
        {
            std::lock_guard<std::mutex> l(mu_);
            if (nowSec() < wait_["sticky:" + key] || (!stickyDirty_[key] && !fresh))
                continue;
            stickyDirty_[key] = false;
        }
        try {
            std::string old = st[cid]["id"].asStr();
            Json m =
                e_.rest.send(cid, jobj({{"content", clip(text, 1990)}, {"allowed_mentions", noPings()}}));
            st[cid] = jobj({{"id", m["id"].text()}, {"text", text}});
            e_.store.setGs(gid, "sticky_ids", st);
            if (!old.empty()) {
                try {
                    e_.rest.deleteMessage(cid, old);
                } catch (const ApiError&) {
                }
            }
        } catch (const ApiError& ex) {
            // no permission there: don't try again every five seconds
            e_.log("warn", std::string("A sticky message couldn't be posted: ") + ex.what());
            std::lock_guard<std::mutex> l(mu_);
            wait_["sticky:" + key] = nowSec() + 300;
        }
    }
}

void Modules::runClean(const std::string& gid) {
    Json c = cfg(gid, "autoclean");
    if (!c["enabled"].asBool())
        return;
    for (const Json& x : c["items"].arr()) {
        std::string cid = x["channel"].asStr(), key = "clean:" + gid + ":" + cid;
        if (cid.empty())
            continue;
        double now = nowSec();
        {
            std::lock_guard<std::mutex> l(mu_);
            if (now < wait_[key])
                continue;
            wait_[key] = now + 120;
        }
        double age =
            (double)std::max(60LL, std::min(13LL * 86400, mod::parseDuration(x["age"].asStr(), 'h')));
        try {
            std::vector<std::string> bulk, one;
            for (const Json& m : e_.rest.history(cid, 100, modules::snowflakeAt(now - age)))
                if (!m["pinned"].asBool()) {
                    std::string id = m["id"].text();
                    (now - snowflakeTime(id) < 14 * 86400.0 - 3600 ? bulk : one).push_back(id);
                }
            // Discord only deletes messages older than 14 days one by one, slowly
            if (one.size() > 5)
                one.resize(5);
            // ... and refuses a bulk delete of a single message
            if (bulk.size() == 1) {
                one.push_back(bulk[0]);
                bulk.clear();
            }
            if (!bulk.empty()) {
                e_.rest.bulkDelete(cid, bulk, "Vanguard auto clean-up");
                for (auto& id : bulk)
                    e_.store.markDeleted(id);
            }
            for (auto& id : one) {
                e_.rest.deleteMessage(cid, id, "Vanguard auto clean-up");
                e_.store.markDeleted(id);
            }
            // more is waiting: carry on next time
            if (bulk.size() >= 90) {
                std::lock_guard<std::mutex> l(mu_);
                wait_[key] = 0;
            }
        } catch (const ApiError& ex) {
            e_.log("warn", std::string("Auto clean-up failed: ") + ex.what());
        }
    }
}

void Modules::tick() {
    flushCards();
    std::vector<Drop> due;
    {
        std::lock_guard<std::mutex> l(mu_);
        for (const Drop& d : drops_)
            if (nowSec() >= d.at)
                due.push_back(d);
    }
    for (const Drop& d : due)
        dropMessage(d.channel, d.message);
    if (e_.gatewayWanted() || !e_.opt.threads)
        for (const std::string& gid : e_.cache.guildIds()) {
            runSchedule(gid);
            runSticky(gid);
            runClean(gid);
        }
    // forget old counters, so they don't pile up while the bot runs for weeks
    std::lock_guard<std::mutex> l(mu_);
    double now = nowSec();
    for (auto* m : {&cool_, &nuke_})
        for (auto it = m->begin(); it != m->end();) {
            if (it->second.empty() || now - it->second.back() > 3600)
                it = m->erase(it);
            else
                ++it;
        }
}

}  // namespace vg
