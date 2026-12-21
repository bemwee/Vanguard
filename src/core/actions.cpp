// actions.cpp - REST helpers + everything a moderator can DO: warn, timeout, kick, ban, tempban, softban,
// unban, nick, role, purge, lockdown... One implementation is shared by the panel, the slash commands and the
// Discord buttons, so every action is checked the same way, saved as a numbered case, posted to the mod-log
// and written to the action log.
#include <algorithm>
#include "bot.h"

namespace vg {

// Rest
Json Rest::call(const std::string& m, const std::string& path, const Json* body,
                const std::vector<std::pair<std::string, std::string>>& params, const std::string& reason) {
    ApiOpts o;
    o.json = body;
    o.params = params;
    o.headers = reasonHeader(reason);
    return api.send(m, path, o).data;
}

Json Rest::getMember(const std::string& gid, const std::string& uid) {
    try {
        return call("GET", "/guilds/" + gid + "/members/" + uid);
    } catch (const ApiError& e) {
        if (e.status == 404)
            return Json();
        throw;
    }
}

Json Rest::searchMembers(const std::string& gid, const std::string& q, int limit) {
    return call("GET", "/guilds/" + gid + "/members/search", nullptr,
                {{"query", q}, {"limit", std::to_string(limit)}});
}

Json Rest::ban(const std::string& gid, const std::string& uid, const std::string& reason, long long ds) {
    Json b = jobj({{"delete_message_seconds", ds}});
    return call("PUT", "/guilds/" + gid + "/bans/" + uid, &b, {}, reason);
}

Json Rest::unban(const std::string& gid, const std::string& uid, const std::string& reason) {
    return call("DELETE", "/guilds/" + gid + "/bans/" + uid, nullptr, {}, reason);
}

Json Rest::getBan(const std::string& gid, const std::string& uid) {
    try {
        return call("GET", "/guilds/" + gid + "/bans/" + uid);
    } catch (const ApiError& e) {
        if (e.status == 404)
            return Json();
        throw;
    }
}

std::vector<Json> Rest::bans(const std::string& gid) {
    std::vector<Json> out;
    std::string after = "0";
    for (;;) {
        Json page = call("GET", "/guilds/" + gid + "/bans", nullptr, {{"limit", "1000"}, {"after", after}});
        for (const auto& b : page.arr())
            out.push_back(b);
        if (page.size() < 1000)
            return out;
        after = page.at(page.size() - 1)["user"]["id"].text();
    }
}

std::vector<Json> Rest::history(const std::string& cid, int limit, const std::string& before) {
    std::vector<std::pair<std::string, std::string>> p = {{"limit", std::to_string(limit)}};
    if (!before.empty())
        p.push_back({"before", before});
    return call("GET", "/channels/" + cid + "/messages", nullptr, p).arr();
}

Json Rest::bulkDelete(const std::string& cid, const std::vector<std::string>& ids,
                      const std::string& reason) {
    Json a = Json::array();
    for (auto& i : ids)
        a.push(i);
    Json b = jobj({{"messages", a}});
    return call("POST", "/channels/" + cid + "/messages/bulk-delete", &b, {}, reason);
}

// Moderator: lookups & checks
static bool isId(const std::string& s) {
    return !s.empty() && s.size() <= 21 && allDigits(s);
}

Json Moderator::cfg(const std::string& gid) const {
    return mod::getCfg(e_.store.getGs(gid, "modcfg"));
}

std::string Moderator::guildName(const std::string& gid) const {
    std::string n = e_.cache.guildName(gid);
    return n.empty() ? gid : n;
}

std::string Moderator::name(const Json& user) {
    if (!user.isObj())
        return "?";
    std::string n = user["username"].asStr();
    return n.empty() ? user["id"].text() : n;
}

Json Moderator::member(const std::string& gid, const std::string& uid) {
    Json m = e_.cache.member(gid, uid);
    if (m.isObj() && m["roles"].isArr())
        return m;
    m = e_.rest.getMember(gid, uid);
    if (m.isObj())
        e_.cache.putMember(gid, m);
    return m;
}

Resolved Moderator::resolve(const std::string& gid, const std::string& uidIn) {
    std::string uid = trim(uidIn);
    if (!isId(uid))
        throw UserError("That does not look like a Discord user ID (a long number).");
    Json m = member(gid, uid);
    if (m.isObj())
        return {m["user"], m};
    try {
        return {e_.rest.getUser(uid), Json()};
    } catch (const ApiError& e) {
        if (e.status == 404)
            throw UserError("No Discord user has that ID.");
        throw;
    }
}

void Moderator::checkCanAct(const std::string& gid, const Json& member, const Json& actor) {
    if (!member.isObj())
        return;
    std::string owner = e_.cache.ownerId(gid), uid = member["user"]["id"].text();
    if (uid == owner)
        throw UserError("The server owner can't be punished.");
    Json me = e_.cache.me();
    std::string meId = me["id"].text();
    if (!meId.empty() && uid == meId)
        throw UserError("I can't do that to myself.");
    Json botM = meId.empty() ? Json() : this->member(gid, meId);
    if (botM.isObj() && e_.cache.top(gid, member) >= e_.cache.top(gid, botM))
        throw UserError(
            "My role must be higher than theirs (Server Settings \xE2\x86\x92 Roles \xE2\x86\x92 drag the bot role up).");
    if (actor.isObj()) {
        std::string aid = actor["user"]["id"].text();
        if (aid == uid)
            throw UserError("You can't do that to yourself.");
        if (aid != owner && e_.cache.top(gid, member) >= e_.cache.top(gid, actor))
            throw UserError("That member's role is equal to or higher than yours.");
    }
}

// Recording
Json Moderator::record(const std::string& gid, const Json& user, const std::string& action,
                       const std::string& reason, const std::string& by, const std::string& source,
                       const std::string& expires, const std::string& duration) {
    CaseInput in;
    in.userId = user["id"].text();
    in.userName = name(user);
    in.action = action;
    in.reason = reason;
    in.moderator = by;
    in.source = source;
    in.expires = expires;
    Json c = e_.store.addCase(gid, in);
    Json ev = c;
    ev["guild"] = guildName(gid);
    ev["duration"] = duration;
    e_.emit("case", ev);
    e_.logAction(by, gid,
                 upper(action) + " " + name(user) + (reason.empty() ? "" : " \xE2\x80\x94 " + reason) +
                     "  (case #" + c["case_no"].text() + ")");
    try {
        Json mc = c;
        mc["duration"] = duration;
        postModlog(gid, mc);
    } catch (...) {
    }
    return c;
}

bool Moderator::postModlog(const std::string& gid, const Json& c) {
    std::string ch = cfg(gid)["modlog_channel"].asStr();
    if (ch.empty() || !e_.cache.channel(gid, ch).isObj())
        return false;
    Json fields =
        jarr({jobj({{"name", "User"},
                    {"value", c["user_name"].asStr() + " (`" + c["user_id"].text() + "`)"},
                    {"inline", true}}),
              jobj({{"name", "Moderator"},
                    {"value", c["moderator"].asStr().empty() ? "\xE2\x80\x94" : c["moderator"].asStr()},
                    {"inline", true}})});
    if (!c["duration"].asStr().empty())
        fields.push(jobj({{"name", "Duration"}, {"value", c["duration"].asStr()}, {"inline", true}}));
    fields.push(jobj(
        {{"name", "Reason"},
         {"value", mod::shortText(c["reason"].asStr().empty() ? "No reason given" : c["reason"].asStr())},
         {"inline", false}}));
    Json embed = jobj({{"title", "Case #" + c["case_no"].text() + " \xC2\xB7 " + upper(c["action"].asStr())},
                       {"color", mod::actionColor(c["action"].asStr())},
                       {"timestamp", isoUtc()},
                       {"fields", fields},
                       {"footer", jobj({{"text", "Vanguard"}})}});
    try {
        e_.rest.send(ch, jobj({{"embeds", jarr({embed})}}));
        return true;
    } catch (const ApiError&) {
        return false;
    }
}

bool Moderator::dmUser(const Json& user, const std::string& text) {
    try {
        e_.rest.dm(user["id"].text(), text);
        return true;
    } catch (const ApiError&) {
        return false;
    }
}

static Json result(const Json& c, const Json& user, const std::string& text) {
    return jobj({{"ok", true},
                 {"case_no", c["case_no"]},
                 {"user_id", user["id"].text()},
                 {"user_name", Moderator::name(user)},
                 {"text", text}});
}

static std::string caseTxt(const Json& c) {
    return "(case #" + c["case_no"].text() + ")";
}

// The actions
Json Moderator::warn(const Act& a) {
    Resolved r = resolve(a.gid, a.uid);
    if (r.member.isObj() && a.actor.isObj())
        checkCanAct(a.gid, r.member, a.actor);
    bool wantDm = wantsDm(a.gid, a.dm);
    bool sent = wantDm ? dmUser(r.user, "\xE2\x9A\xA0\xEF\xB8\x8F **Warning from " + guildName(a.gid) +
                                            "**\n" + (a.reason.empty() ? "No reason given." : a.reason))
                       : false;
    Json c = record(a.gid, r.user, "warn", a.reason, a.by, a.source);
    Json out = result(c, r.user,
                      "Warned " + name(r.user) + " " + caseTxt(c) +
                          (wantDm ? (sent ? ", DM sent" : ", but couldn't DM them") : "") + ".");
    out["dm"] = sent;
    Json esc = cfg(a.gid)["escalation"];
    if (esc["enabled"].asBool()) {
        long long days = esc["expire_days"].asInt();
        std::string since = days > 0 ? isoUtc(nowSec() - days * 86400.0) : "";
        long long count = e_.store.countActiveWarns(a.gid, r.user["id"].text(), since);
        Json step;
        if (mod::escalationStep(esc["steps"], count, step)) {
            std::string why = "Auto-escalation: " + std::to_string(count) + " active warnings",
                        act = step["action"].asStr();
            Act s = a;
            s.uid = r.user["id"].text();
            s.reason = why;
            s.by = "\xF0\x9F\x9B\xA1 Warnings";
            s.source = "escalation";
            s.actor = Json();
            try {
                if (act == "timeout") {
                    s.seconds = step["minutes"].asInt() * 60;
                    timeout(s);
                } else if (act == "kick")
                    kick(s);
                else
                    ban(s);
                out["escalated"] = act;
                out["text"] = out["text"].asStr() + " " + std::to_string(count) +
                              " warnings reached \xE2\x86\x92 " + act + ".";
            } catch (const std::exception& e) {
                if (dynamic_cast<const Cancelled*>(&e))
                    throw;
                out["escalation_failed"] = std::string(e.what());
                out["text"] = out["text"].asStr() + " (Auto-" + act + " failed: " + e.what() + ")";
            }
        }
    }
    return out;
}

Json Moderator::timeout(const Act& a) {
    Resolved r = resolve(a.gid, a.uid);
    if (!r.member.isObj())
        throw UserError("That user is not in the server.");
    checkCanAct(a.gid, r.member, a.actor);
    long long sec = std::max(1LL, std::min(mod::kMaxTimeout, a.seconds));
    std::string until = mod::expiresIso(sec);
    e_.rest.editMember(a.gid, r.user["id"].text(), jobj({{"communication_disabled_until", until}}),
                       mod::cleanReason(a.by, a.reason));
    e_.cache.patchMember(a.gid, r.user["id"].text(), "communication_disabled_until", until);
    bool wantDm = wantsDm(a.gid, a.dm),
         sent = wantDm && dmUser(r.user, "\xE2\x8F\xB1 You were timed out in **" + guildName(a.gid) +
                                             "** for " + mod::fmtDuration(sec) +
                                             ".\nReason: " + (a.reason.empty() ? "none given" : a.reason));
    Json c = record(a.gid, r.user, "timeout", a.reason, a.by, a.source, until, mod::fmtDuration(sec));
    Json out = result(c, r.user,
                      "Timed out " + name(r.user) + " for " + mod::fmtDuration(sec) + " " + caseTxt(c) +
                          (wantDm && !sent ? ", but couldn't DM them" : "") + ".");
    out["expires"] = until;
    out["dm"] = sent;
    return out;
}

Json Moderator::untimeout(const Act& a) {
    Resolved r = resolve(a.gid, a.uid);
    if (!r.member.isObj())
        throw UserError("That user is not in the server.");
    if (a.actor.isObj())
        checkCanAct(a.gid, r.member, a.actor);
    e_.rest.editMember(a.gid, r.user["id"].text(), jobj({{"communication_disabled_until", Json()}}),
                       mod::cleanReason(a.by, a.reason));
    e_.cache.patchMember(a.gid, r.user["id"].text(), "communication_disabled_until", Json());
    Json c = record(a.gid, r.user, "untimeout", a.reason, a.by, a.source);
    return result(c, r.user, "Removed the timeout from " + name(r.user) + " " + caseTxt(c) + ".");
}

Json Moderator::kick(const Act& a) {
    Resolved r = resolve(a.gid, a.uid);
    if (!r.member.isObj())
        throw UserError("That user is not in the server.");
    checkCanAct(a.gid, r.member, a.actor);
    if (wantsDm(a.gid, a.dm))
        dmUser(r.user, "\xF0\x9F\x91\xA2 You were kicked from **" + guildName(a.gid) +
                           "**.\nReason: " + (a.reason.empty() ? "none given" : a.reason));
    e_.rest.kick(a.gid, r.user["id"].text(), mod::cleanReason(a.by, a.reason));
    e_.modules.leaving(a.gid, r.member);
    e_.modules.countDestructive(a.gid, a.actor["user"]["id"].text(), "kicks");
    e_.cache.dropMember(a.gid, r.user["id"].text());
    Json c = record(a.gid, r.user, "kick", a.reason, a.by, a.source);
    return result(c, r.user, "Kicked " + name(r.user) + " " + caseTxt(c) + ".");
}

void Moderator::ban_(const std::string& gid, const Json& user, const Json& member, const std::string& reason,
                     const std::string& by, int deleteDays, int dm, const Json& actor) {
    checkCanAct(gid, member, actor);
    if (wantsDm(gid, dm))
        dmUser(user, "\xF0\x9F\x94\xA8 You were banned from **" + guildName(gid) +
                         "**.\nReason: " + (reason.empty() ? "none given" : reason));
    e_.rest.ban(gid, user["id"].text(), mod::cleanReason(by, reason),
                (long long)std::max(0, std::min(7, deleteDays)) * 86400);
    // Discord's own log only shows the bot, so commands are counted here
    e_.modules.countDestructive(gid, actor["user"]["id"].text(), "bans");
    e_.cache.dropMember(gid, user["id"].text());
}

Json Moderator::ban(const Act& a) {
    Resolved r = resolve(a.gid, a.uid);
    ban_(a.gid, r.user, r.member, a.reason, a.by, a.deleteDays, a.dm, a.actor);
    e_.store.closeTempbans(a.gid, r.user["id"].text());
    Json c = record(a.gid, r.user, "ban", a.reason, a.by, a.source);
    return result(c, r.user, "Banned " + name(r.user) + " " + caseTxt(c) + ".");
}

Json Moderator::tempban(const Act& a) {
    long long sec = std::max(60LL, std::min(mod::kMaxDuration, a.seconds));
    Resolved r = resolve(a.gid, a.uid);
    ban_(a.gid, r.user, r.member,
         (a.reason.empty() ? "no reason" : a.reason) + " (temporary: " + mod::fmtDuration(sec) + ")", a.by,
         a.deleteDays, a.dm, a.actor);
    Json c = record(a.gid, r.user, "tempban", a.reason, a.by, a.source, mod::expiresIso(sec),
                    mod::fmtDuration(sec));
    e_.store.closeTempbans(a.gid, r.user["id"].text(), c["case_no"].asInt());
    return result(c, r.user,
                  "Banned " + name(r.user) + " for " + mod::fmtDuration(sec) + " " + caseTxt(c) +
                      " - they are unbanned automatically.");
}

Json Moderator::softban(const Act& a) {
    Resolved r = resolve(a.gid, a.uid);
    checkCanAct(a.gid, r.member, a.actor);
    if (e_.rest.getBan(a.gid, r.user["id"].text()).isObj())
        throw UserError("That user is already banned.");
    if (r.member.isObj() && wantsDm(a.gid, a.dm))
        dmUser(r.user, "\xF0\x9F\x91\xA2 You were removed from **" + guildName(a.gid) +
                           "** and your recent messages were deleted. You may join again.\nReason: " +
                           (a.reason.empty() ? "none given" : a.reason));
    e_.rest.ban(a.gid, r.user["id"].text(),
                mod::cleanReason(a.by, "softban: " + (a.reason.empty() ? "no reason" : a.reason)), 86400);
    e_.rest.unban(a.gid, r.user["id"].text(), mod::cleanReason(a.by, "softban finished"));
    e_.modules.leaving(a.gid, r.member);
    e_.modules.countDestructive(a.gid, a.actor["user"]["id"].text(), "kicks");
    e_.cache.dropMember(a.gid, r.user["id"].text());
    Json c = record(a.gid, r.user, "softban", a.reason, a.by, a.source);
    return result(c, r.user,
                  "Softbanned " + name(r.user) + " " + caseTxt(c) +
                      " - their last day of messages is gone, they can rejoin.");
}

Json Moderator::unban(const Act& a) {
    std::string uid = trim(a.uid);
    if (!isId(uid))
        throw UserError("That does not look like a Discord user ID (a long number).");
    Json user = jobj({{"id", uid}, {"username", uid}});
    try {
        user = e_.rest.getUser(uid);
    } catch (const ApiError&) {
    }
    e_.rest.unban(a.gid, uid, mod::cleanReason(a.by, a.reason.empty() ? "unban" : a.reason));
    e_.store.closeTempbans(a.gid, uid);
    Json c = record(a.gid, user, "unban", a.reason, a.by, a.source);
    return result(c, user, "Unbanned " + name(user) + " " + caseTxt(c) + ".");
}

Json Moderator::nick(const Act& a, const std::string& nickIn) {
    Resolved r = resolve(a.gid, a.uid);
    if (!r.member.isObj())
        throw UserError("That user is not in the server.");
    checkCanAct(a.gid, r.member, a.actor);
    std::string n = clip(trim(nickIn), 32);
    e_.rest.editMember(a.gid, r.user["id"].text(), jobj({{"nick", n.empty() ? Json() : Json(n)}}),
                       mod::cleanReason(a.by, "nickname"));
    e_.cache.patchMember(a.gid, r.user["id"].text(), "nick", n.empty() ? Json() : Json(n));
    e_.logAction(a.by, a.gid, "NICK " + name(r.user) + " \xE2\x86\x92 " + (n.empty() ? "(reset)" : n));
    return jobj(
        {{"ok", true},
         {"user_id", r.user["id"].text()},
         {"user_name", name(r.user)},
         {"text", n.empty() ? "Reset the nickname of " + name(r.user) + "."
                            : "Nickname of " + name(r.user) + " is now \xE2\x80\x9C" + n + "\xE2\x80\x9D."}});
}

Json Moderator::role(const Act& a, const std::string& roleQ, bool add) {
    Resolved r = resolve(a.gid, a.uid);
    if (!r.member.isObj())
        throw UserError("That user is not in the server.");
    Json role = e_.cache.findRole(a.gid, roleQ);
    if (!role.isObj())
        throw UserError("No role called \xE2\x80\x9C" + roleQ + "\xE2\x80\x9D.");
    if (role["id"].text() == a.gid)
        throw UserError("@everyone can not be given or taken.");
    if (role["managed"].asBool())
        throw UserError("That role is managed by an integration and can not be handed out.");
    Json me = e_.cache.me();
    Json botM = me["id"].text().empty() ? Json() : member(a.gid, me["id"].text());
    if (botM.isObj() && role["position"].asNum() >= e_.cache.top(a.gid, botM))
        throw UserError("My role must be higher than that role (Server Settings \xE2\x86\x92 Roles).");
    if (a.actor.isObj() && a.actor["user"]["id"].text() != e_.cache.ownerId(a.gid) &&
        role["position"].asNum() >= e_.cache.top(a.gid, a.actor))
        throw UserError("That role is equal to or higher than your own role.");
    std::string uid = r.user["id"].text(), rid = role["id"].text();
    if (add)
        e_.rest.addRole(a.gid, uid, rid, mod::cleanReason(a.by, "role added"));
    else
        e_.rest.removeRole(a.gid, uid, rid, mod::cleanReason(a.by, "role removed"));
    Json nr = Json::array();
    bool had = false;
    for (const auto& x : r.member["roles"].arr()) {
        if (x.text() == rid) {
            had = true;
            if (!add)
                continue;
        }
        nr.push(x);
    }
    if (add && !had)
        nr.push(rid);
    e_.cache.setMemberRoles(a.gid, uid, nr);
    std::string rn = role["name"].asStr();
    e_.logAction(
        a.by, a.gid,
        std::string("ROLE ") + (add ? "gave " : "took ") + rn + (add ? " to " : " from ") + name(r.user));
    return jobj({{"ok", true},
                 {"user_id", uid},
                 {"user_name", name(r.user)},
                 {"role", rn},
                 {"text", std::string(add ? "Gave" : "Took") + " \xE2\x80\x9C" + rn + "\xE2\x80\x9D " +
                              (add ? "to " : "from ") + name(r.user) + "."}});
}

Json Moderator::addNote(const std::string& gid, const std::string& uid, const std::string& nm,
                        const std::string& noteIn, const std::string& by) {
    std::string text = trim(noteIn);
    if (text.empty())
        throw UserError("Type the note first.");
    Json n = e_.store.addNote(gid, uid, nm, clip(text, 1000), by);
    e_.logAction(by, gid, "NOTE about " + (nm.empty() ? uid : nm) + ": " + clip(text, 80));
    return jobj({{"ok", true}, {"note", n}, {"text", "Note saved."}});
}

Json Moderator::clearWarns(const std::string& gid, const std::string& uid, const std::string& by) {
    long long n = e_.store.clearWarns(gid, uid);
    e_.logAction(by, gid, "CLEARWARNS " + uid + " (" + std::to_string(n) + ")");
    return jobj({{"ok", true},
                 {"cleared", n},
                 {"text", n ? "Forgave " + std::to_string(n) + " warning(s)."
                            : std::string("They had no active warnings.")}});
}

// Purge: messages younger than 14 days go in bulk; older ones one by one (up to 25, they are slow)
Json Moderator::purge(const PurgeArgs& p) {
    Json ch = e_.cache.channel(p.gid, p.channelId);
    if (!ch.isObj())
        throw UserError("Pick a text channel first.");
    int limit = std::max(1, std::min(1000, p.limit));
    if (!mod::isPurgeMode(p.mode))
        throw UserError("Unknown purge mode.");
    if (p.mode == "from a user" && p.userId.empty())
        throw UserError("Type the user ID whose messages should go.");
    if (p.mode == "containing text" && trim(p.text).empty())
        throw UserError("Type the text to look for.");
    auto test = mod::purgeCheck(p.mode, p.userId, p.text);
    int seen = 0;
    std::string before;
    std::vector<Json> hit;
    while (seen < limit) {
        auto page = e_.rest.history(p.channelId, std::min(100, limit - seen), before);
        if (page.empty())
            break;
        for (const auto& m : page)
            if (test(m) && !m["pinned"].asBool())
                hit.push_back(m);
        seen += (int)page.size();
        before = page.back()["id"].text();
        if (page.size() < 100)
            break;
    }
    std::vector<Json> fresh, old;
    double now = nowSec();
    for (const auto& m : hit)
        (now - snowflakeTime(m["id"].text()) < 14 * 86400.0 - 3600 ? fresh : old).push_back(m);
    std::string reason = mod::cleanReason(p.by, "purge");
    long long deleted = 0, skipped = 0;
    for (size_t i = 0; i < fresh.size(); i += 100) {
        std::vector<std::string> ids;
        for (size_t j = i; j < std::min(fresh.size(), i + 100); j++)
            ids.push_back(fresh[j]["id"].text());
        if (ids.size() == 1)
            e_.rest.deleteMessage(p.channelId, ids[0], reason);
        else
            e_.rest.bulkDelete(p.channelId, ids, reason);
        deleted += (long long)ids.size();
        for (auto& id : ids)
            e_.store.markDeleted(id);
    }
    for (size_t i = 0; i < old.size() && i < 25; i++) {
        try {
            e_.rest.deleteMessage(p.channelId, old[i]["id"].text(), reason);
            deleted++;
            e_.store.markDeleted(old[i]["id"].text());
        } catch (const ApiError&) {
            skipped++;
        }
    }
    if (old.size() > 25)
        skipped += (long long)old.size() - 25;
    std::string cn = ch["name"].asStr();
    e_.logAction(p.by, p.gid,
                 "PURGE #" + cn + ": " + std::to_string(deleted) + " message(s)" +
                     (p.mode != "all" ? " (" + p.mode + ")" : ""));
    return jobj(
        {{"ok", true},
         {"deleted", deleted},
         {"skipped", skipped},
         {"checked", seen},
         {"text",
          "Deleted " + std::to_string(deleted) + " message(s) in #" + cn +
              (skipped ? " (" + std::to_string(skipped) + " older than 14 days were left alone)" : "") +
              "."}});
}

// Channels
int Moderator::setEveryoneSend(const std::string& gid, const Json& ch, int state, const std::string& by) {
    std::string cid = ch["id"].text();
    Json cur = jobj({{"id", gid}, {"type", 0}, {"allow", "0"}, {"deny", "0"}});
    Json rest = Json::array();
    for (const auto& o : ch["permission_overwrites"].arr()) {
        if (o["id"].text() == gid && o["type"].asInt() == 0)
            cur = o;
        else
            rest.push(o);
    }
    uint64_t allow = permBits(cur["allow"]), deny = permBits(cur["deny"]);
    int prev = (deny & P::SEND_MESSAGES) ? 0 : (allow & P::SEND_MESSAGES) ? 1 : -1;
    allow &= ~P::SEND_MESSAGES;
    deny &= ~P::SEND_MESSAGES;
    if (state == 1)
        allow |= P::SEND_MESSAGES;
    else if (state == 0)
        deny |= P::SEND_MESSAGES;
    if (allow == 0 && deny == 0) {
        try {
            e_.rest.deleteOverwrite(cid, gid, mod::cleanReason(by, "unlock"));
        } catch (const ApiError& e) {
            if (e.status != 404)
                throw;
        }
    } else {
        e_.rest.setOverwrite(
            cid, gid, jobj({{"type", 0}, {"allow", std::to_string(allow)}, {"deny", std::to_string(deny)}}),
            mod::cleanReason(by, state == 0 ? "lock" : "unlock"));
        rest.push(jobj(
            {{"id", gid}, {"type", 0}, {"allow", std::to_string(allow)}, {"deny", std::to_string(deny)}}));
    }
    e_.cache.patchChannel(gid, cid, "permission_overwrites", rest);
    return prev;
}

static bool isText(const Json& c) {
    long long t = c["type"].asInt(-1);
    return c.isObj() && (t == 0 || t == 5);
}

Json Moderator::lockChannel(const std::string& gid, const std::string& cid, bool lock,
                            const std::string& by) {
    Json ch = e_.cache.channel(gid, cid);
    if (!isText(ch))
        throw UserError("Pick a text channel.");
    {
        std::lock_guard<std::mutex> pl(e_.raid.prevMu);
        Json one = e_.store.getGs(gid, "lock_one");
        if (!one.isObj())
            one = Json::object();
        if (lock) {
            int prev = setEveryoneSend(gid, ch, 0, by);
            if (prev != 0) {
                one[cid] = prev;
                e_.store.setGs(gid, "lock_one", one);
            }
        } else {
            auto& all = e_.raid.lockPrev(gid);
            // was "everyone may write here" set on purpose before it was locked?
            auto it = all.find(cid);
            // then it comes back
            bool allow = one.has(cid) ? one[cid].asInt() == 1 : it != all.end() && it->second == 1;
            setEveryoneSend(gid, ch, allow ? 1 : -1, by);
            if (it != all.end()) {
                it->second = allow ? 1 : -1;
                e_.raid.savePrev(gid);
            }
            if (one.has(cid)) {
                one.erase(cid);
                e_.store.setGs(gid, "lock_one", one);
            }
        }
    }
    e_.logAction(by, gid, std::string(lock ? "LOCK" : "UNLOCK") + " #" + ch["name"].asStr());
    return jobj({{"ok", true},
                 {"text", std::string(lock ? "Locked" : "Unlocked") + " #" + ch["name"].asStr() + "."}});
}

Json Moderator::slowmode(const std::string& gid, const std::string& cid, long long seconds,
                         const std::string& by) {
    Json ch = e_.cache.channel(gid, cid);
    if (!isText(ch))
        throw UserError("Pick a text channel.");
    seconds = std::max(0LL, std::min(21600LL, seconds));
    e_.rest.editChannel(cid, jobj({{"rate_limit_per_user", seconds}}), mod::cleanReason(by, "slowmode"));
    e_.cache.patchChannel(gid, cid, "rate_limit_per_user", seconds);
    e_.logAction(by, gid, "SLOWMODE #" + ch["name"].asStr() + " = " + std::to_string(seconds) + "s");
    return jobj(
        {{"ok", true},
         {"text", seconds ? "Slowmode in #" + ch["name"].asStr() + " is now " + std::to_string(seconds) + "s."
                          : "Slowmode in #" + ch["name"].asStr() + " is off."}});
}

Json Moderator::lockdown(const std::string& gid, bool lock, const std::string& by) {
    if (!e_.cache.hasGuild(gid))
        throw UserError("The bot is not in that server (yet).");
    std::lock_guard<std::mutex> pl(e_.raid.prevMu);
    auto& memory = e_.raid.lockPrev(gid);
    bool known = !memory.empty();
    long long n = 0, failed = 0;

    struct Save {
        Raid& r;
        const std::string& g;

        ~Save() {
            try {
                r.savePrev(g);
            } catch (...) {
            }
        }

        // remembered on disk: a restart must not open channels that were read-only before
    } save{e_.raid, gid};

    for (const Json& ch : e_.cache.textChannels(gid)) {
        std::string id = ch["id"].text();
        try {
            if (lock) {
                auto it = memory.find(id);
                int prev = setEveryoneSend(gid, ch, 0, by);
                if (it == memory.end())
                    memory[id] = prev;
            } else {
                bool isLocked = false;
                for (const auto& o : ch["permission_overwrites"].arr())
                    if (o["id"].text() == gid && o["type"].asInt() == 0 &&
                        (permBits(o["deny"]) & P::SEND_MESSAGES))
                        isLocked = true;
                auto it = memory.find(id);
                if (known) {
                    if (it == memory.end())
                        continue;
                } else if (!isLocked)
                    continue;
                setEveryoneSend(gid, ch, it != memory.end() ? it->second : -1, by);
                memory.erase(id);
            }
            n++;
        } catch (const ApiError&) {
            failed++;
        }
    }
    e_.logAction(by, gid,
                 std::string(lock ? "LOCKDOWN " : "LIFTED LOCKDOWN ") + std::to_string(n) + " channel(s)");
    return jobj(
        {{"ok", true},
         {"count", n},
         {"failed", failed},
         {"text", std::string(lock ? "Locked " : "Unlocked ") + std::to_string(n) + " channel(s)" +
                      (failed ? " (" + std::to_string(failed) + " failed - missing permission?)" : "") +
                      "."}});
}

Json Moderator::slowmodeAll(const std::string& gid, long long seconds, const std::string& by) {
    seconds = std::max(0LL, std::min(21600LL, seconds));
    long long n = 0, failed = 0;
    for (const Json& ch : e_.cache.textChannels(gid)) {
        try {
            e_.rest.editChannel(ch["id"].text(), jobj({{"rate_limit_per_user", seconds}}),
                                mod::cleanReason(by, "slowmode all"));
            e_.cache.patchChannel(gid, ch["id"].text(), "rate_limit_per_user", seconds);
            n++;
        } catch (const ApiError&) {
            failed++;
        }
    }
    e_.logAction(by, gid, "SLOWMODE ALL = " + std::to_string(seconds) + "s (" + std::to_string(n) + ")");
    return jobj({{"ok", true},
                 {"count", n},
                 {"failed", failed},
                 {"text", std::string("Slowmode ") + (seconds ? std::to_string(seconds) + "s" : "off") +
                              " in " + std::to_string(n) + " channel(s)" +
                              (failed ? " (" + std::to_string(failed) + " failed)" : "") + "."}});
}

// Look-ups
Json Moderator::userInfo(const std::string& gid, const std::string& uid) {
    Resolved r = resolve(gid, uid);
    Json info = jobj({{"id", r.user["id"].text()},
                      {"name", name(r.user)},
                      {"bot", r.user["bot"].asBool()},
                      {"created", isoUtc(mod::createdAt(r.user["id"].text())).substr(0, 10)},
                      {"age_days", (long long)mod::accountAgeDays(r.user["id"].text())},
                      {"in_server", r.member.isObj()},
                      {"joined", Json()},
                      {"roles", Json::array()},
                      {"timeout", Json()},
                      {"nick", Json()},
                      {"banned", false}});
    if (r.member.isObj()) {
        info["joined"] =
            r.member["joined_at"].isStr() ? Json(r.member["joined_at"].asStr().substr(0, 10)) : Json();
        info["nick"] =
            r.member["nick"].isStr() && !r.member["nick"].asStr().empty() ? r.member["nick"] : Json();
        std::vector<Json> rs;
        for (const auto& rid : r.member["roles"].arr()) {
            Json ro = e_.cache.role(gid, rid.text());
            if (ro.isObj())
                rs.push_back(ro);
        }
        std::stable_sort(rs.begin(), rs.end(), [](const Json& a, const Json& b) {
            return a["position"].asInt() > b["position"].asInt();
        });
        Json names = Json::array();
        for (auto& ro : rs)
            names.push(ro["name"].asStr());
        info["roles"] = names;
        const Json& until = r.member["communication_disabled_until"];
        if (until.isStr() && parseIso(until.asStr()) > nowSec())
            info["timeout"] = until;
    } else {
        try {
            info["banned"] = e_.rest.getBan(gid, r.user["id"].text()).isObj();
        } catch (const ApiError&) {
        }
    }
    std::string id = r.user["id"].text();
    info["history"] = e_.store.userCaseSummary(gid, id);
    info["active_warns"] = e_.store.countActiveWarns(gid, id);
    Json notes = Json::array();
    for (auto& n : e_.store.listNotes(gid, id))
        notes.push(n);
    info["notes"] = notes;
    return info;
}

// namespace vg
}  // namespace vg
