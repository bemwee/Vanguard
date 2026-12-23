// botapi.cpp - everything the panel pages can ask the bot engine to do. Each entry takes ONE object of
// parameters, checks it, and returns plain JSON. Anything not in the table can't be called. Mistakes the
// person can fix throw UserError (shown as a friendly message).
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cctype>
#include <cstdlib>
#include "bot.h"
#include "staff.h"
#include "streamer.h"

namespace vg {
namespace {

using Fn = Json (*)(Engine&, const Json&);
const char* const BY = "Panel";

// Checking what the page sent
size_t cpLen(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80)
            n++;
    return n;
}

std::string cut(const std::string& s, size_t chars) {
    size_t n = 0, i = 0;
    for (; i < s.size(); i++) {
        if (((unsigned char)s[i] & 0xC0) != 0x80) {
            if (n == chars)
                break;
            n++;
        }
    }
    return s.substr(0, i);
}

std::string STR(const Json& v, size_t max = 2000) {
    return cut(v.isNull()   ? std::string()
               : v.isStr()  ? v.asStr()
               : v.isBool() ? (v.asBool() ? "true" : "false")
                            : v.text(),
               max);
}

bool truthy(const Json& v) {
    return v.isBool()     ? v.asBool()
           : v.isNumber() ? v.asNum() != 0
           : v.isStr()    ? !v.asStr().empty()
                          : !v.isNull();
}

std::string GID(const Json& v) {
    std::string s = trim(STR(v, 40));
    if (s.empty() || s.size() > 21 || !allDigits(s))
        throw UserError("Pick a server first.");
    return s;
}

std::string IDV(const Json& v, const char* what = "ID") {
    std::string s = trim(STR(v, 40));
    if (s.empty() || s.size() > 21 || !allDigits(s))
        throw UserError(std::string("That ") + what + " doesn't look right (it should be a long number).");
    return s;
}

long long INT(const Json& v, long long d, long long lo, long long hi) {
    return mod::clampNum(v, d, lo, hi);
}

std::string gOf(Engine& e, const Json& p, bool refresh = false) {
    std::string gid = GID(p["gid"]);
    e.ensureGuild(gid, refresh);
    return gid;
}

Json ok(const std::string& text) {
    return jobj({{"ok", true}, {"text", text}});
}

/// a user id from what a person typed: an ID, a mention, or a name (searched in the server)
std::string findUser(Engine& e, const std::string& gid, const Json& text) {
    std::string t = trim(STR(text, 100));
    if (t.empty())
        throw UserError("Type or paste the person first (ID, @mention or name).");
    std::string id = mod::parseId(t);
    if (!id.empty())
        return id;
    std::string q = lower(t[0] == '@' ? t.substr(1) : t);
    for (const Json& m : e.cache.members(gid))
        if (lower(m["user"]["username"].asStr()) == q || lower(m["nick"].asStr()) == q)
            return m["user"]["id"].text();
    try {
        Json r = e.rest.searchMembers(gid, q, 1);
        if (r.size() > 0 && r.at(0)["user"].isObj())
            return r.at(0)["user"]["id"].text();
    } catch (const ApiError&) {
    }
    throw UserError("I couldn't find \xE2\x80\x9C" + t +
                    "\xE2\x80\x9D. Paste their ID (right-click them in Discord \xE2\x86\x92 Copy User ID).");
}

Json textChannel(Engine& e, const std::string& gid, const Json& cid) {
    Json c = e.cache.channel(gid, IDV(cid, "channel"));
    if (!c.isObj() || (c["type"].asInt() != 0 && c["type"].asInt() != 5))
        throw UserError("Pick a text channel.");
    return c;
}

Act baseAct(const std::string& gid, const std::string& uid, const std::string& reason, const Json& dm) {
    Act a;
    a.gid = gid;
    a.uid = uid;
    a.reason = reason;
    a.by = BY;
    a.source = "panel";
    a.dm = dm.isBool() ? (dm.asBool() ? 1 : 0) : -1;
    return a;
}

Json arrayOf(const std::vector<Json>& v) {
    Json a = Json::array();
    for (const auto& x : v)
        a.push(x);
    return a;
}

Json reverseOf(const std::vector<Json>& v) {
    Json a = Json::array();
    for (size_t i = v.size(); i-- > 0;)
        a.push(v[i]);
    return a;
}

// Engine
Json a_status(Engine& e, const Json&) {
    return e.state();
}

Json a_start(Engine& e, const Json&) {
    return e.start();
}

Json a_stop(Engine& e, const Json&) {
    return e.stop();
}

Json a_pageNow(Engine& e, const Json& p) {
    e.setPage(STR(p["page"], 40));
    return true;
}

Json a_guilds(Engine& e, const Json&) {
    std::vector<Json> list;
    try {
        for (const Json& g : e.restGuilds())
            list.push_back(jobj({{"id", g["id"].text()},
                                 {"name", g["name"].asStr()},
                                 {"members", g["approximate_member_count"].asInt()}}));
    } catch (const Cancelled&) {
        throw;
    } catch (const std::exception&) { /* no token yet, or Discord unreachable: whatever the bot already knows
                                         is enough */
    }
    for (const Json& g : e.cache.guildSummaries()) {
        bool found = false;
        for (Json& x : list)
            if (x["id"].asStr() == g["id"].asStr()) {
                x["members"] = g["members"];
                found = true;
            }
        if (!found)
            list.push_back(
                jobj({{"id", g["id"].asStr()}, {"name", g["name"].asStr()}, {"members", g["members"]}}));
    }
    return arrayOf(list);
}

Json a_guildInfo(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    std::string name, owner;
    long long members = 0;
    size_t nc = 0, nr = 0;
    e.cache.guildBasics(gid, name, owner, members, nc, nr);
    Json text = Json::array(), roles = Json::array(), cats = Json::array(), voice = Json::array();
    for (const Json& c : e.cache.channels(gid)) {
        long long t = c["type"].asInt();
        if (t == 4)
            cats.push(jobj({{"id", c["id"].text()}, {"name", c["name"].asStr()}}));
        else if (t == 2 || t == 13)
            voice.push(jobj({{"id", c["id"].text()}, {"name", c["name"].asStr()}, {"stage", t == 13}}));
    }
    for (const Json& c : e.cache.textChannels(gid))
        text.push(jobj({{"id", c["id"].text()},
                        {"name", c["name"].asStr()},
                        {"category", e.cache.channel(gid, c["parent_id"].text())["name"].asStr()}}));
    std::vector<Json> rs = e.cache.roles(gid);
    std::sort(rs.begin(), rs.end(),
              [](const Json& a, const Json& b) { return a["position"].asInt() > b["position"].asInt(); });
    for (const Json& r : rs)
        if (r["id"].text() != gid)
            roles.push(jobj({{"id", r["id"].text()},
                             {"name", r["name"].asStr()},
                             {"managed", r["managed"].asBool()},
                             {"color", r["color"].asInt()}}));
    return jobj({{"id", gid},
                 {"name", name},
                 {"members", members},
                 {"text", text},
                 {"roles", roles},
                 {"categories", cats},
                 {"voice", voice},
                 {"raid", e.raid.state(gid)},
                 {"automod", automodNormalize(e.store.getGs(gid, "automod"))["enabled"].asBool()}});
}

/// "<@&123> hi <@45>" the way Discord shows it: "@Staff hi @alice"
std::string readable(Engine& e, const std::string& gid, const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        size_t end = s[i] == '<' ? s.find('>', i) : std::string::npos;
        if (end != std::string::npos) {
            std::string in = s.substr(i + 1, end - i - 1), name;
            if (startsWith(in, "@&") && allDigits(in.substr(2)))
                name = "@" + e.cache.role(gid, in.substr(2))["name"].asStr();
            else if (startsWith(in, "#") && allDigits(in.substr(1)))
                name = "#" + e.cache.channel(gid, in.substr(1))["name"].asStr();
            else if (startsWith(in, "@")) {
                std::string id = in.substr(startsWith(in, "@!") ? 2 : 1);
                Json m = allDigits(id) ? e.cache.member(gid, id) : Json();
                if (m.isObj())
                    name = "@" + Moderator::name(m["user"]);
            }
            if (name.size() > 1) {
                out += name;
                i = end + 1;
                continue;
            }
        }
        out += s[i++];
    }
    return out;
}

// Moderation feed
Json a_feed(Engine& e, const Json& p) {
    std::string gid = GID(p["gid"]);
    MessageQuery q;
    if (truthy(p["channelId"]))
        q.channelId = IDV(p["channelId"], "channel");
    q.q = STR(p["q"], 100);
    q.mediaOnly = truthy(p["media"]);
    q.hideBots = truthy(p["hideBots"]);
    q.limit = (size_t)INT(p["limit"], 300, 1, 2000);
    Json rows = arrayOf(e.store.messages(gid, q));
    for (Json& r : rows.arrMut())
        r["content"] = readable(e, gid, r["content"].asStr());
    return jobj({{"rows", rows},
                 {"total", (long long)e.store.messageCount(gid)},
                 {"archive", e.getG("archive", true).asBool(true)}});
}

Json a_deleteMessage(Engine& e, const Json& p) {
    std::string gid = gOf(e, p), cid = IDV(p["channelId"], "channel"), mid = IDV(p["messageId"], "message");
    e.rest.deleteMessage(cid, mid, mod::cleanReason(BY, "deleted from panel"));
    e.store.markDeleted(mid);
    e.logAction(BY, gid, "DELETE message " + mid);
    return ok("Message deleted.");
}

// Mod tools
Json a_lookup(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return e.mod.userInfo(gid, findUser(e, gid, p["user"]));
}

Json a_act(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    std::string uid = truthy(p["uid"]) ? IDV(p["uid"], "user ID") : findUser(e, gid, p["user"]);
    std::string reason = trim(STR(p["reason"], 400)), kind = STR(p["kind"], 20);
    Act a = baseAct(gid, uid, reason, p["dm"]);
    Moderator& M = e.mod;
    if (kind == "warn")
        return M.warn(a);
    if (kind == "timeout") {
        long long s = mod::parseDuration(STR(p["duration"], 30), 'm');
        if (!s)
            throw UserError("Write the time like 10m, 2h, 3d or 1w.");
        if (s > mod::kMaxTimeout)
            throw UserError("Discord allows at most 28 days for a timeout.");
        a.seconds = s;
        return M.timeout(a);
    }
    if (kind == "untimeout")
        return M.untimeout(a);
    if (kind == "kick")
        return M.kick(a);
    if (kind == "ban") {
        a.deleteDays = (int)INT(p["deleteDays"], 0, 0, 7);
        return M.ban(a);
    }
    if (kind == "tempban") {
        long long s = mod::parseDuration(STR(p["duration"], 30), 'h');
        if (!s)
            throw UserError("Write the time like 12h, 3d or 1w.");
        a.seconds = s;
        a.deleteDays = (int)INT(p["deleteDays"], 0, 0, 7);
        return M.tempban(a);
    }
    if (kind == "softban")
        return M.softban(a);
    if (kind == "unban")
        return M.unban(a);
    if (kind == "nick")
        return M.nick(a, STR(p["nick"], 32));
    if (kind == "role") {
        bool add = !(p["add"].isBool() && !p["add"].asBool());
        if (!p["roles"].isArr())
            return M.role(a, STR(p["role"], 100), add);
        if (!p["roles"].size())
            throw UserError("Pick a role first.");
        // one that can't be given doesn't stop the others
        std::vector<std::string> done, bad;
        Json last;
        for (const Json& r : p["roles"].arr())
            try {
                last = M.role(a, STR(r, 100), add);
                done.push_back(last["role"].asStr());
            } catch (const Cancelled&) {
                throw;
            } catch (const std::exception& x) {
                bad.push_back(e.cache.role(gid, r.text())["name"].asStr() + ": " + x.what());
            }
        if (done.empty())
            throw UserError(join(bad, "\n"));
        last["text"] = std::string(add ? "Gave " : "Took ") + join(done, ", ") + (add ? " to " : " from ") +
                       last["user_name"].asStr() + "." +
                       (bad.empty() ? "" : " Didn't work - " + join(bad, "; "));
        return last;
    }
    if (kind == "note") {
        Resolved r = M.resolve(gid, uid);
        return M.addNote(gid, uid, Moderator::name(r.user), STR(p["note"], 1000), BY);
    }
    if (kind == "clearwarns")
        return M.clearWarns(gid, uid, BY);
    throw UserError("Unknown action.");
}

Json a_deleteNote(Engine& e, const Json& p) {
    e.store.deleteNote(INT(p["id"], 0, 1, 1000000000000LL));
    return true;
}

Json a_purge(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    Moderator::PurgeArgs a;
    a.gid = gid;
    a.channelId = IDV(p["channelId"], "channel");
    a.limit = (int)INT(p["limit"], 50, 1, 1000);
    a.mode = STR(p["mode"], 30);
    if (a.mode.empty())
        a.mode = "all";
    if (truthy(p["userId"]))
        a.userId = findUser(e, gid, p["userId"]);
    a.text = STR(p["text"], 100);
    a.by = BY;
    return e.mod.purge(a);
}

Json a_lockChannel(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return e.mod.lockChannel(gid, IDV(p["channelId"], "channel"), truthy(p["lock"]), BY);
}

Json a_slowmode(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return e.mod.slowmode(gid, IDV(p["channelId"], "channel"), INT(p["seconds"], 0, 0, 21600), BY);
}

Json a_lockdown(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return e.mod.lockdown(gid, truthy(p["lock"]), BY);
}

Json a_slowmodeAll(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return e.mod.slowmodeAll(gid, INT(p["seconds"], 0, 0, 21600), BY);
}

Json a_raid(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return truthy(p["on"]) ? e.raid.start(gid, INT(p["minutes"], 10, 1, 1440), "started from the panel",
                                          truthy(p["lock"]), BY)
                           : e.raid.end(gid, "switched off from the panel", BY);
}

Json a_raidState(Engine& e, const Json& p) {
    return e.raid.state(GID(p["gid"]));
}

const char* const REASONS[] = {
    "Spam",         "Advertising / invites", "Harassment",         "Hate speech",
    "NSFW content", "Breaking the rules",    "Raid / alt account", "Scam / phishing"};

Json a_templates(Engine& e, const Json& p) {
    Json v = e.store.getGs(GID(p["gid"]), "templates");
    if (v.isArr() && v.size())
        return v;
    Json a = Json::array();
    for (const char* r : REASONS)
        a.push(r);
    return a;
}

Json a_setTemplates(Engine& e, const Json& p) {
    std::string gid = GID(p["gid"]);
    Json list = Json::array();
    if (p["list"].isArr())
        for (const Json& x : p["list"].arr()) {
            std::string t = trim(STR(x, 120));
            if (!t.empty() && list.size() < 30)
                list.push(t);
        }
    e.store.setGs(gid, "templates", list);
    return list;
}

// Cases
Json a_cases(Engine& e, const Json& p) {
    std::string gid = GID(p["gid"]);
    CaseQuery q;
    if (truthy(p["userId"]))
        q.userId = IDV(p["userId"], "user ID");
    q.action = STR(p["action"], 20);
    q.search = trim(STR(p["search"], 100));
    q.limit = (size_t)INT(p["limit"], 500, 1, 5000);
    return jobj({{"rows", arrayOf(e.store.listCases(gid, q))}, {"total", (long long)e.store.caseCount(gid)}});
}

Json needCase(Engine& e, const std::string& gid, const Json& no) {
    Json c = e.store.getCase(gid, INT(no, 0, 0, 1000000000000LL));
    if (!c.isObj())
        throw UserError("That case does not exist.");
    return c;
}

Json a_caseGet(Engine& e, const Json& p) {
    return needCase(e, GID(p["gid"]), p["no"]);
}

Json a_caseToggle(Engine& e, const Json& p) {
    std::string gid = GID(p["gid"]);
    Json c = needCase(e, gid, p["no"]);
    bool was = c["active"].asInt() == 1;
    e.store.setCaseActive(gid, c["case_no"].asInt(), !was);
    e.logAction(BY, gid, "CASE #" + c["case_no"].text() + " marked " + (was ? "revoked" : "active"));
    return e.store.getCase(gid, c["case_no"].asInt());
}

Json a_caseReason(Engine& e, const Json& p) {
    std::string gid = GID(p["gid"]);
    Json c = needCase(e, gid, p["no"]);
    long long no = c["case_no"].asInt();
    e.store.setCaseReason(gid, no, STR(p["reason"], 1000));
    e.logAction(BY, gid, "CASE #" + std::to_string(no) + " reason edited");
    return e.store.getCase(gid, no);
}

Json a_casesCsv(Engine& e, const Json& p) {
    std::string gid = GID(p["gid"]);
    CaseQuery q;
    q.limit = 5000;
    std::vector<Json> rows = e.store.listCases(gid, q);
    std::reverse(rows.begin(), rows.end());
    std::string out =
        "\xEF\xBB\xBF"
        "case,time,action,user_id,user,moderator,reason,expires,status,source\r\n";
    for (const Json& c : rows) {
        std::vector<std::string> cells = {
            c["case_no"].text(), c["ts"].asStr(),        c["action"].asStr(),
            c["user_id"].text(), c["user_name"].asStr(), c["moderator"].asStr(),
            c["reason"].asStr(), c["expires"].asStr(),   c["active"].asInt() == 1 ? "active" : "finished",
            c["source"].asStr()};
        for (size_t i = 0; i < cells.size(); i++)
            out += (i ? "," : "") + mod::csvCell(cells[i]);
        out += "\r\n";
    }
    return jobj({{"csv", out}, {"count", (long long)rows.size()}});
}

// Settings: moderation setup, auto-mod, buttons
Json a_modcfg(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return jobj({{"cfg", mod::getCfg(e.store.getGs(gid, "modcfg"))},
                 {"defaults", mod::getCfg(Json())},
                 {"raid", e.raid.state(gid)}});
}

Json a_setModcfg(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    Json cfg = mod::getCfg(p["cfg"]);
    if (!cfg["modlog_channel"].asStr().empty() &&
        e.cache.channel(gid, cfg["modlog_channel"].asStr()).isNull())
        throw UserError("The mod-log channel was not found in this server.");
    if (!cfg["welcome"]["channel"].asStr().empty() &&
        e.cache.channel(gid, cfg["welcome"]["channel"].asStr()).isNull())
        throw UserError("The welcome channel was not found in this server.");
    e.store.setGs(gid, "modcfg", cfg);
    e.logAction(BY, gid, "SETUP saved (anti-raid / welcome / warnings)");
    return cfg;
}

Json a_testWelcome(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    Json cfg = mod::getCfg(e.store.getGs(gid, "modcfg"))["welcome"];
    std::string ch = cfg["channel"].asStr();
    if (ch.empty() || e.cache.channel(gid, ch).isNull())
        throw UserError("Pick a welcome channel and save first.");
    Json me = e.cache.me();
    std::string name, owner;
    long long members = 0;
    size_t nc = 0, nr = 0;
    e.cache.guildBasics(gid, name, owner, members, nc, nr);
    std::string text = mod::render(cfg["message"].asStr(), {{"user", me["username"].asStr()},
                                                            {"mention", "<@" + me["id"].text() + ">"},
                                                            {"server", name},
                                                            {"count", std::to_string(members)},
                                                            {"id", me["id"].text()}});
    e.rest.send(ch, jobj({{"content", text}, {"allowed_mentions", jobj({{"parse", Json::array()}})}}));
    return ok("Test message sent.");
}

Json a_automod(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return jobj(
        {{"settings", automodNormalize(e.store.getGs(gid, "automod"))}, {"defaults", automodDefaults()}});
}

Json a_setAutomod(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    Json s = automodNormalize(p["settings"]);
    e.store.setGs(gid, "automod", s);
    e.logAction(BY, gid, std::string("AUTOMOD ") + (s["enabled"].asBool() ? "ON" : "OFF") + " (rules saved)");
    return s;
}

Json a_automodTest(Engine& e, const Json& p) {
    Json s = automodNormalize(p["settings"]);
    std::string gid = GID(p["gid"]);
    Json fake = jobj({{"guild_id", gid},
                      {"id", "0"},
                      {"channel_id", "0"},
                      {"author", jobj({{"id", "1"}, {"username", "tester"}})},
                      {"content", STR(p["text"], 2000)}});
    fake["mentions"] = Json::array();
    fake["mention_roles"] = Json::array();
    s["spam_on"] = false;
    s["dupes_on"] = false;
    AutoMod probe(e);
    std::string hit = probe.find(fake, s);
    return jobj(
        {{"hit", hit},
         {"text", hit.empty() ? std::string("This message would pass.") : "Would be caught: " + hit}});
}

Json a_buttons(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    Json b = e.store.getGs(gid, "buttons");
    return jobj({{"roles", b["roles"].asStr()},
                 {"channel", b["channel"].asStr()},
                 {"message", b["message"].asStr()}});
}

Json a_setButtons(Engine& e, const Json& p) {
    std::string gid = GID(p["gid"]);
    Json cur = e.store.getGs(gid, "buttons");
    if (!cur.isObj())
        cur = Json::object();
    cur["roles"] = STR(p["roles"], 4000);
    e.store.setGs(gid, "buttons", cur);
    return true;
}

Json a_postButtons(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    Json ch = textChannel(e, gid, p["channelId"]);
    Json m = e.rest.send(ch["id"].text(), interactions::panelMessage());
    Json cur = e.store.getGs(gid, "buttons");
    if (!cur.isObj())
        cur = Json::object();
    cur["channel"] = ch["id"].text();
    cur["message"] = m["id"].text();
    e.store.setGs(gid, "buttons", cur);
    e.logAction(BY, gid, "MOD BUTTONS posted in #" + ch["name"].asStr());
    Json r = ok("Posted the moderation panel in #" + ch["name"].asStr() + ".");
    r["message_id"] = m["id"].text();
    return r;
}

Json a_registerCommands(Engine& e, const Json&) {
    e.ensureToken();
    if (e.cache.appId().empty()) {
        Json app = e.rest.application();
        e.cache.setAppId(app["id"].text());
    }
    if (!e.registerCommands(true))
        throw UserError("Discord didn't accept the commands - see the log.");
    Json r = ok("Slash commands sent to Discord (they can take a minute to show up).");
    r["count"] = (long long)interactions::commands().size();
    return r;
}

Json a_commandList(Engine&, const Json&) {
    Json out = Json::array();
    for (const auto& c : interactions::commands()) {
        Json names = Json::array();
        for (const Json& o : c.options.arr())
            names.push(o["name"].asStr());
        out.push(jobj({{"name", c.name},
                       {"description", c.description},
                       {"options", names},
                       {"perm", c.perm ? c.perm : ""}}));
    }
    return out;
}

// Chat
Json a_chatChannels(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    Json me = e.cache.me();
    Json mm = me.isObj() ? e.cache.member(gid, me["id"].text()) : Json();
    std::map<std::string, Json> cats;
    std::vector<Json> chans = e.cache.channels(gid);
    for (const Json& c : chans)
        if (c["type"].asInt() == 4)
            cats[c["id"].text()] = c;
    std::vector<Json> out;
    for (const Json& c : chans) {
        long long t = c["type"].asInt();
        if (t != 0 && t != 5)
            continue;
        if (mm.isObj() && !hasPerm(e.cache.perms(gid, mm, c["id"].text()), P::VIEW_CHANNEL))
            continue;
        out.push_back(c);
    }
    auto catPos = [&](const Json& c) -> long long {
        auto it = cats.find(c["parent_id"].text());
        return it == cats.end() ? -1 : it->second["position"].asInt();
    };
    std::stable_sort(out.begin(), out.end(), [&](const Json& a, const Json& b) {
        long long x = catPos(a), y = catPos(b);
        return x != y ? x < y : a["position"].asInt() < b["position"].asInt();
    });
    Json res = Json::array();
    for (const Json& c : out) {
        auto it = cats.find(c["parent_id"].text());
        res.push(jobj({{"id", c["id"].text()},
                       {"name", c["name"].asStr()},
                       {"topic", c["topic"].asStr()},
                       {"category", it == cats.end() ? "" : it->second["name"].asStr()}}));
    }
    return res;
}

Json a_chatHistory(Engine& e, const Json& p) {
    std::string gid = gOf(e, p), cid = IDV(p["channelId"], "channel");
    Json ch = textChannel(e, gid, cid);
    std::vector<Json> msgs = e.rest.history(cid, (int)INT(p["limit"], 60, 1, 100));
    Json rows = Json::array();
    for (size_t i = msgs.size(); i-- > 0;) {
        Json m = msgs[i];
        m["guild_id"] = gid;
        Json r = e.serialize(m);
        r["content"] = readable(e, gid, r["content"].asStr());
        r["deleted"] = false;
        r["edited"] = !m["edited_timestamp"].isNull();
        rows.push(r);
    }
    return jobj(
        {{"channel",
          jobj({{"id", ch["id"].text()}, {"name", ch["name"].asStr()}, {"topic", ch["topic"].asStr()}})},
         {"rows", rows}});
}

/// the picked roles as "<@&1> <@&2>"
std::string rolePings(Engine& e, const std::string& gid, const Json& roles) {
    std::string out;
    for (const Json& r : roles.arr())
        if (r.text() != gid && e.cache.role(gid, r.text()).isObj())
            out += (out.empty() ? "<@&" : " <@&") + r.text() + ">";
    return out;
}

Json a_chatSend(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    Json ch = textChannel(e, gid, p["channelId"]);
    std::string text = STR(p["text"], 2000), pings = rolePings(e, gid, p["roles"]);
    if (!pings.empty())
        text = trim(text).empty() ? pings : pings + "\n" + text;
    if (trim(text).empty())
        throw UserError("Type a message first.");
    // Discord counts letters, not bytes
    if (std::count_if(text.begin(), text.end(), [](char c) { return (c & 0xC0) != 0x80; }) > 2000)
        throw UserError(
            "With that many roles the message is too long for Discord. Pick fewer or write less.");
    Json parse = jarr({"users", "roles"});
    if (truthy(p["pingEveryone"]))
        parse.push("everyone");
    Json m = e.rest.send(ch["id"].text(),
                         jobj({{"content", text}, {"allowed_mentions", jobj({{"parse", parse}})}}));
    e.logAction(BY, gid, "CHAT #" + ch["name"].asStr() + ": " + cut(readable(e, gid, text), 80));
    // without that permission Discord shows the role but pings nobody
    std::vector<std::string> quiet;
    Json me = e.cache.member(gid, e.cache.me()["id"].text());
    if (me.isObj() && !hasPerm(e.cache.perms(gid, me, ch["id"].text()), P::MENTION_EVERYONE))
        for (const Json& r : p["roles"].arr()) {
            Json role = e.cache.role(gid, r.text());
            if (role.isObj() && !role["mentionable"].asBool())
                quiet.push_back(role["name"].asStr());
        }
    return jobj({{"ok", true},
                 {"id", m["id"].text()},
                 {"quiet", quiet.empty() ? ""
                                         : "Sent, but nobody was pinged for " + join(quiet, ", ") +
                                               ". The bot needs the 'Mention everyone' permission."}});
}

Json a_chatEmbed(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    Json ch = textChannel(e, gid, p["channelId"]);
    std::string title = trim(STR(p["title"], 256)), desc = trim(STR(p["description"], 4000));
    if (title.empty() && desc.empty())
        throw UserError("Give the embed a title or some text.");
    long long color = 0x8C3CFF;
    std::string c = STR(p["color"], 10);
    if (!c.empty() && c[0] == '#')
        c = c.substr(1);
    if (c.size() == 6) {
        bool hex = true;
        for (char ch2 : c)
            if (!isxdigit((unsigned char)ch2))
                hex = false;
        if (hex)
            color = std::strtoll(c.c_str(), nullptr, 16);
    }
    Json emb = Json::object();
    if (!title.empty())
        emb["title"] = title;
    if (!desc.empty())
        emb["description"] = desc;
    emb["color"] = color;
    e.rest.send(ch["id"].text(), jobj({{"content", clip(rolePings(e, gid, p["roles"]), 2000)},
                                       {"embeds", jarr({emb})},
                                       {"allowed_mentions", jobj({{"parse", jarr({"roles"})}})}}));
    e.logAction(BY, gid, "EMBED sent to #" + ch["name"].asStr());
    return ok("Embed sent to #" + ch["name"].asStr() + ".");
}

// Channels
Json a_channelList(Engine& e, const Json& p) {
    std::string gid = GID(p["gid"]);
    e.ensureToken();
    std::vector<Json> chans = e.api.channels(gid);
    Json out = Json::array();
    for (const Json& c : chans) {
        if (e.cache.hasGuild(gid)) {
            Json cc = c;
            cc["guild_id"] = gid;
            e.cache.putChannel(gid, cc);
        }
        long long t = c["type"].asInt();
        bool locked = false;
        if (t == 0 || t == 5)
            for (const Json& o : c["permission_overwrites"].arr())
                if (o["id"].text() == gid && o["type"].asInt() == 0 &&
                    (permBits(o["deny"]) & P::SEND_MESSAGES))
                    locked = true;
        out.push(jobj({{"id", c["id"].text()},
                       {"name", c["name"].asStr()},
                       {"type", t},
                       {"parent_id", c["parent_id"].text()},
                       {"position", c["position"].asInt()},
                       {"slowmode", c["rate_limit_per_user"].asInt()},
                       {"locked", locked},
                       {"topic", c["topic"].asStr()}}));
    }
    return out;
}

Json a_chanCreate(Engine& e, const Json& p) {
    std::string gid = gOf(e, p), kind = STR(p["kind"], 10);
    long long type = kind == "text" ? 0 : kind == "voice" ? 2 : kind == "category" ? 4 : -1;
    if (type < 0)
        throw UserError("Pick text, voice or category.");
    std::string name = lower(trim(STR(p["name"], 100)));
    std::string n2;
    bool sp = false;
    for (char c : name) {
        if (isspace((unsigned char)c)) {
            sp = true;
            continue;
        }
        if (sp)
            n2 += kind == "text" ? "-" : " ";
        sp = false;
        n2 += c;
    }
    name = n2;
    if (name.empty())
        throw UserError("Type a name for the channel.");
    Json body = jobj({{"name", kind == "category" ? upper(name) : name}, {"type", type}});
    if (truthy(p["parentId"]) && kind != "category")
        body["parent_id"] = IDV(p["parentId"], "category");
    Json c = e.rest.createChannel(gid, body, mod::cleanReason(BY, "channel created"));
    c["guild_id"] = gid;
    e.cache.apply("CHANNEL_CREATE", c);
    e.logAction(BY, gid, "CHANNEL created " + c["name"].asStr());
    Json r = ok("Created " + kind + " \xE2\x80\x9C" + c["name"].asStr() + "\xE2\x80\x9D.");
    r["id"] = c["id"].text();
    return r;
}

Json a_chanRename(Engine& e, const Json& p) {
    std::string gid = gOf(e, p), cid = IDV(p["channelId"], "channel"), name = trim(STR(p["name"], 100));
    if (name.empty())
        throw UserError("Type the new name.");
    Json c = e.rest.editChannel(cid, jobj({{"name", name}}), mod::cleanReason(BY, "rename"));
    c["guild_id"] = gid;
    e.cache.apply("CHANNEL_UPDATE", c);
    e.logAction(BY, gid, "CHANNEL renamed \xE2\x86\x92 " + name);
    return ok("Renamed to \xE2\x80\x9C" + c["name"].asStr() + "\xE2\x80\x9D.");
}

Json a_chanDelete(Engine& e, const Json& p) {
    std::string gid = gOf(e, p), cid = IDV(p["channelId"], "channel");
    Json c = e.cache.channel(gid, cid);
    std::string nm = c.isObj() ? c["name"].asStr() : cid;
    e.rest.deleteChannel(cid, mod::cleanReason(BY, "channel deleted"));
    e.cache.apply("CHANNEL_DELETE", jobj({{"id", cid}, {"guild_id", gid}}));
    e.logAction(BY, gid, "CHANNEL deleted " + nm);
    return ok("Deleted \xE2\x80\x9C" + nm + "\xE2\x80\x9D.");
}

// Members + bans
Json a_memberList(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    std::string q = lower(trim(STR(p["q"], 100)));
    std::vector<Json> list;
    try {
        list = e.api.members(gid);
    } catch (const ApiError& ex) {
        if (ex.status == 403)
            throw UserError(
                "Discord won't list the members until you switch on \xE2\x80\x9CServer Members Intent\xE2\x80\x9D (Developer Portal \xE2\x86\x92 your app \xE2\x86\x92 Bot \xE2\x86\x92 Privileged Gateway Intents), then press Refresh.");
        throw;
    }
    std::map<std::string, std::string> roleName;
    for (const Json& r : e.cache.roles(gid))
        roleName[r["id"].text()] = r["name"].asStr();
    std::vector<Json> hits;
    for (const Json& m : list) {
        if (!m["user"].isObj())
            continue;
        e.cache.putMember(gid, m);
        if (!q.empty() && lower(m["user"]["username"].asStr()).find(q) == std::string::npos &&
            lower(m["nick"].asStr()).find(q) == std::string::npos &&
            lower(m["user"]["global_name"].asStr()).find(q) == std::string::npos &&
            m["user"]["id"].text() != q)
            continue;
        hits.push_back(m);
    }
    std::sort(hits.begin(), hits.end(), [](const Json& a, const Json& b) {
        return lower(a["user"]["username"].asStr()) < lower(b["user"]["username"].asStr());
    });
    size_t limit = (size_t)INT(p["limit"], 500, 1, 2000);
    if (hits.size() > limit)
        hits.resize(limit);
    Json rows = Json::array();
    for (const Json& m : hits) {
        Json roles = Json::array();
        for (const Json& r : m["roles"].arr()) {
            auto it = roleName.find(r.text());
            if (it != roleName.end())
                roles.push(it->second);
        }
        std::string until = m["communication_disabled_until"].asStr();
        bool active = !until.empty() && parseIso(until) > nowSec();
        std::string disp = !m["nick"].asStr().empty()                  ? m["nick"].asStr()
                           : !m["user"]["global_name"].asStr().empty() ? m["user"]["global_name"].asStr()
                                                                       : m["user"]["username"].asStr();
        rows.push(jobj({{"id", m["user"]["id"].text()},
                        {"name", m["user"]["username"].asStr()},
                        {"display", disp},
                        {"bot", m["user"]["bot"].asBool()},
                        {"joined", m["joined_at"].asStr()},
                        {"roles", roles},
                        {"timeout", active ? until : std::string()}}));
    }
    return jobj({{"rows", rows}, {"total", (long long)list.size()}});
}

Json a_memberMessages(Engine& e, const Json& p) {
    MessageQuery q;
    q.q = IDV(p["uid"], "user ID");
    q.limit = (size_t)INT(p["limit"], 200, 1, 1000);
    return arrayOf(e.store.messages(GID(p["gid"]), q));
}

Json a_banList(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    Json out = Json::array();
    for (const Json& b : e.rest.bans(gid))
        out.push(jobj({{"id", b["user"]["id"].text()},
                       {"name", b["user"]["username"].asStr()},
                       {"reason", b["reason"].asStr()}}));
    return out;
}

// Logs
Json a_actions(Engine& e, const Json& p) {
    return jobj({{"rows", reverseOf(e.store.recentActions((size_t)INT(p["limit"], 300, 1, 5000),
                                                          truthy(p["gid"]) ? GID(p["gid"]) : ""))}});
}

Json a_clearActions(Engine& e, const Json&) {
    e.store.clearActions();
    return true;
}

// Database
Json a_dbStats(Engine& e, const Json& p) {
    StoreStats s = e.store.stats();
    return jobj({{"messages", (long long)s.messages},
                 {"cases", (long long)s.cases},
                 {"notes", (long long)s.notes},
                 {"actions", (long long)s.actions},
                 {"size", s.size},
                 {"here", truthy(p["gid"]) ? (long long)e.store.messageCount(GID(p["gid"])) : 0},
                 {"archive", e.getG("archive", true).asBool(true)},
                 {"file", e.store.dir}});
}

Json a_dbArchive(Engine& e, const Json& p) {
    bool on = truthy(p["on"]);
    e.setG("archive", on);
    return on;
}

Json a_dbDeleteOld(Engine& e, const Json& p) {
    return jobj({{"deleted", (long long)e.store.deleteOldMessages((int)INT(p["days"], 30, 1, 3650))}});
}

Json a_dbClearServer(Engine& e, const Json& p) {
    return jobj({{"deleted", (long long)e.store.deleteMessagesOf(GID(p["gid"]))}});
}

Json a_dbVacuum(Engine& e, const Json&) {
    e.store.vacuum();
    return true;
}

Json a_dbBackup(Engine& e, const Json&) {
    std::string dest = pathJoin(pathJoin(e.home, "backups"), "vanguard_" + stampNow());
    return jobj({{"path", e.store.backupTo(dest)}});
}

// Profile + presence
const char* CDN = "https://cdn.discordapp.com/";

/// a picture from Discord as base64; empty when there is none or it can't be loaded
std::string picture(Engine& e, const std::string& path) {
    HttpRequest q;
    q.method = "GET";
    q.url = CDN + path;
    q.timeoutMs = 10000;
    q.headers = {{"User-Agent", "Vanguard"}};
    HttpResponse r = e.rest.api.net()->http(q);
    return r.status == 200 && r.body.size() < 8000000 ? base64Encode(r.body) : std::string();
}

Json a_profile(Engine& e, const Json&) {
    e.ensureToken();
    Json me = e.rest.me();
    Json app;
    try {
        app = e.rest.application();
    } catch (const ApiError&) {
    }
    long long guilds = 0;
    try {
        guilds = (long long)e.restGuilds().size();
    } catch (const ApiError&) {
    }
    std::string id = me["id"].text(), avatar = me["avatar"].asStr(), banner = me["banner"].asStr();
    std::string face =
        avatar.empty()
            ? "embed/avatars/" + std::to_string((std::strtoull(id.c_str(), nullptr, 10) >> 22) % 6) + ".png"
            : "avatars/" + id + "/" + avatar + ".png?size=256";
    return jobj({{"id", id},
                 {"name", me["username"].asStr()},
                 {"global_name", me["global_name"].asStr()},
                 {"avatar", avatar},
                 {"avatar_image", picture(e, face)},
                 {"banner", banner},
                 {"banner_image",
                  banner.empty() ? "" : picture(e, "banners/" + id + "/" + banner + ".png?size=1024")},
                 {"description", app.isObj() ? app["description"].asStr() : ""},
                 {"tags", app.isObj() && app["tags"].isArr() ? app["tags"] : Json::array()},
                 {"guilds", guilds},
                 {"app_id", app.isObj() ? app["id"].text() : ""},
                 {"status", e.gatewayState()}});
}

bool validAvatar(const std::string& s) {
    static const char* const heads[] = {"data:image/png;base64,", "data:image/jpeg;base64,",
                                        "data:image/gif;base64,"};
    for (const char* h : heads) {
        size_t n = std::strlen(h);
        if (s.compare(0, n, h) != 0 || s.size() == n)
            continue;
        for (size_t i = n; i < s.size(); i++) {
            char c = s[i];
            if (!(isalnum((unsigned char)c) || c == '+' || c == '/' || c == '='))
                return false;
        }
        return true;
    }
    return false;
}

/// "avatar" and "banner": a picture to use, null to take it off, left out = no change
Json pictures(const Json& p, std::vector<std::string>& out) {
    Json patch = Json::object();
    for (const char* k : {"avatar", "banner"}) {
        if (!p.has(k) || (p[k].isStr() && p[k].asStr().empty()))
            continue;
        if (!p[k].isNull() && (!validAvatar(p[k].asStr()) || p[k].asStr().size() > 11000000))
            throw UserError("Pick a PNG, JPG or GIF picture under 8 MB.");
        patch[k] = p[k];
        out.push_back(std::string(k) == "avatar" ? "picture" : "banner");
    }
    return patch;
}

Json tagList(const Json& p) {
    Json tags = Json::array();
    for (const Json& x : p.arr()) {
        std::string t = trim(x.asStr());
        if (t.empty())
            continue;
        if (cpLen(t) > 20)
            throw UserError("The tag \"" + t + "\" is too long: 20 characters at most.");
        tags.push(t);
    }
    if (tags.size() > 5)
        throw UserError("Discord allows 5 tags at most.");
    return tags;
}

Json a_profileSet(Engine& e, const Json& p) {
    e.ensureToken();
    // look at everything before anything is sent
    std::string name = trim(p["username"].asStr());
    if (!name.empty() && (cpLen(name) < 2 || cpLen(name) > 32))
        throw UserError("A bot name needs 2 to 32 characters.");
    std::vector<std::string> out;
    Json look = pictures(p, out), app = Json::object();
    if (p["description"].isStr()) {
        app["description"] = cut(p["description"].asStr(), 400);
        out.push_back("about me");
    }
    if (p["tags"].isArr()) {
        app["tags"] = tagList(p["tags"]);
        out.push_back("tags");
    }
    if (look.size())
        e.rest.editProfile(look);
    if (app.size())
        e.rest.editApplication(app);
    // last: Discord refuses a new name when it was changed too often, and the rest should be saved anyway
    if (!name.empty()) {
        try {
            e.rest.editProfile(jobj({{"username", name}}));
        } catch (const ApiError& x) {
            if (out.empty())
                throw;
            throw UserError("Saved: " + join(out, ", ") + ". The name didn't change: " + x.what());
        }
        out.push_back("name");
    }
    e.cache.setMe(Json());
    e.ensureToken();
    e.logAction(BY, "", "PROFILE updated: " + (out.empty() ? std::string("nothing") : join(out, ", ")));
    return ok(out.empty() ? std::string("Nothing to change.") : "Saved: " + join(out, ", ") + ".");
}

/// how the bot looks in one server
Json a_profileServer(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    e.ensureToken();
    std::string id = e.cache.me()["id"].text(), base = "guilds/" + gid + "/users/" + id;
    Json m = e.rest.call("GET", "/guilds/" + gid + "/members/" + id);
    std::string avatar = m["avatar"].asStr(), banner = m["banner"].asStr();
    return jobj(
        {{"gid", gid},
         {"nick", m["nick"].asStr()},
         {"avatar", avatar},
         {"avatar_image", avatar.empty() ? "" : picture(e, base + "/avatars/" + avatar + ".png?size=256")},
         {"banner", banner},
         {"banner_image", banner.empty() ? "" : picture(e, base + "/banners/" + banner + ".png?size=1024")}});
}

Json a_profileServerSet(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    e.ensureToken();
    std::vector<std::string> out;
    Json patch = pictures(p, out);
    if (p["nick"].isStr()) {
        std::string nick = trim(p["nick"].asStr());
        if (cpLen(nick) > 32)
            throw UserError("A nickname can have 32 characters at most.");
        patch["nick"] = nick.empty() ? Json() : Json(nick);
        out.push_back("nickname");
    }
    if (out.empty())
        return ok("Nothing to change.");
    e.rest.call("PATCH", "/guilds/" + gid + "/members/@me", &patch);
    e.logAction(BY, gid, "PROFILE in this server updated: " + join(out, ", "));
    return ok("Saved for this server: " + join(out, ", ") + ".");
}

Json a_botStatus(Engine& e, const Json&) {
    return jobj({{"cfg", e.statusCfg()}, {"state", e.state()}});
}

Json a_setBotStatus(Engine& e, const Json& p) {
    Json cfg = jobj({{"status", STR(p["status"], 12)},
                     {"type", STR(p["type"], 12)},
                     {"text", STR(p["text"], 128)},
                     {"url", STR(p["url"], 300)}});
    e.setG("status", cfg);
    Json v = e.statusCfg();
    e.setG("status", v);
    e.applyStatus();
    bool live = e.gatewayState() == "online";
    return jobj(
        {{"ok", true},
         {"cfg", v},
         {"live", live},
         {"text", live ? "Status updated on Discord." : "Saved - it is applied when the bot goes online."}});
}

Json richState(Engine& e) {
    Json raw = e.getG("rich");
    Json probs = Json::array();
    for (auto& s : presence::problems(raw))
        probs.push(s);
    Json presets = Json::array();
    for (auto& s : presence::presetNames())
        presets.push(s);
    Json vars = Json::array();
    for (auto& kv : presence::kVariables)
        vars.push(jarr({kv.first, kv.second}));
    return jobj({{"cfg", presence::getCfg(raw)},
                 {"problems", probs},
                 {"state", e.presenceState()},
                 {"presets", presets},
                 {"variables", vars},
                 {"types", jarr({"playing", "listening", "watching", "competing"})}});
}

Json a_rich(Engine& e, const Json&) {
    return richState(e);
}

Json a_setRich(Engine& e, const Json& p) {
    Json cfg = presence::getCfg(p["cfg"]);
    e.setG("rich", cfg);
    e.presence.configure(cfg);
    e.presence.setVars(e.presenceVars(), e.onlineAt > 0 ? (double)(long long)e.onlineAt.load() : 0);
    e.presence.start();
    Json probs = Json::array();
    for (auto& s : presence::problems(cfg))
        probs.push(s);
    return jobj({{"cfg", cfg}, {"problems", probs}, {"state", e.presenceState()}});
}

Json a_richPreview(Engine& e, const Json& p) {
    double now = (double)(long long)nowSec(), on = e.onlineAt;
    int frame = (int)INT(p["frame"], 0, 0, 20);
    return jobj({{"payload", presence::buildPayload(p["cfg"], e.presenceVars(), frame, now,
                                                    on > 0 ? (double)(long long)on : now)}});
}

Json a_richPreset(Engine& e, const Json& p) {
    Json pr = presence::preset(STR(p["name"], 40));
    if (!pr.isObj())
        throw UserError("Unknown preset.");
    Json base = e.getG("rich");
    if (!base.isObj())
        base = Json::object();
    for (const auto& k : pr.keys())
        base[k] = pr[k];
    return presence::getCfg(base);
}

// Bots (several tokens, switch between them)
std::string botsFile(Engine& e) {
    return pathJoin(e.home, "bots.json");
}

std::vector<Json> readBots(Engine& e) {
    std::string t;
    std::vector<Json> out;
    if (!readFile(botsFile(e), t))
        return out;
    Json j = Json::parse(t);
    if (j.isArr())
        for (const Json& b : j.arr())
            if (b.isObj())
                out.push_back(b);
    return out;
}

void writeBots(Engine& e, const std::vector<Json>& list) {
    makeDirs(e.home);
    atomicWrite(botsFile(e), arrayOf(list).dump(2));
}

Json botView(Engine& e, const Json& b) {
    std::string tok = b["token"].isStr() ? secretUnprotect(b["token"].asStr()) : "";
    bool active = !tok.empty() && tok == e.cfg->secretGet("bot_token");
    return jobj({{"id", b["id"].asStr()},
                 {"name", b["name"].asStr()},
                 {"bot_user", b["bot_user"].asStr()},
                 {"created", b["created"].asStr()},
                 {"last_used", b["last_used"].asStr()},
                 {"active", active}});
}

Json botViews(Engine& e, const std::vector<Json>& l) {
    Json a = Json::array();
    for (const Json& b : l)
        a.push(botView(e, b));
    return a;
}

Json a_bots(Engine& e, const Json&) {
    return jobj({{"bots", botViews(e, readBots(e))}});
}

Json a_botAdd(Engine& e, const Json& p) {
    std::string token = trim(STR(p["token"], 600));
    if (token.size() < 30)
        throw UserError("That does not look like a bot token.");
    Api tmp(e.net, token, e.api.base());
    tmp.sleeper = e.api.sleeper;
    Json me;
    try {
        me = tmp.me();
    } catch (const ApiError& ex) {
        if (ex.status == 401)
            throw UserError(
                "Discord says that token is wrong. Copy a fresh one from the Developer Portal (Bot \xE2\x86\x92 Reset Token).");
        throw;
    }
    std::vector<Json> list = readBots(e);
    std::string name = trim(STR(p["name"], 40));
    if (name.empty())
        name = me["username"].asStr();
    for (const Json& b : list)
        if (b["bot_user"].asStr() == me["username"].asStr() && b["token"].isStr() &&
            secretUnprotect(b["token"].asStr()) == token)
            throw UserError("That bot is already in your list.");
    list.push_back(jobj({{"id", randomHex(6)},
                         {"name", name},
                         {"token", secretProtect(token)},
                         {"bot_user", me["username"].asStr()},
                         {"created", isoUtc()},
                         {"last_used", ""}}));
    writeBots(e, list);
    Json r = ok("Added \xE2\x80\x9C" + name + "\xE2\x80\x9D.");
    r["bots"] = botViews(e, list);
    return r;
}

Json a_botRename(Engine& e, const Json& p) {
    std::vector<Json> list = readBots(e);
    std::string id = STR(p["id"], 20);
    bool found = false;
    for (Json& b : list)
        if (b["id"].asStr() == id) {
            std::string n = trim(STR(p["name"], 40));
            if (!n.empty())
                b["name"] = n;
            found = true;
        }
    if (!found)
        throw UserError("Bot not found.");
    writeBots(e, list);
    return jobj({{"bots", botViews(e, list)}});
}

Json a_botRemove(Engine& e, const Json& p) {
    std::string id = STR(p["id"], 20);
    std::vector<Json> list, all = readBots(e);
    for (const Json& b : all)
        if (b["id"].asStr() != id)
            list.push_back(b);
    writeBots(e, list);
    return jobj({{"bots", botViews(e, list)}});
}

Json a_botUse(Engine& e, const Json& p) {
    std::vector<Json> list = readBots(e);
    std::string id = STR(p["id"], 20);
    Json* hit = nullptr;
    for (Json& b : list)
        if (b["id"].asStr() == id)
            hit = &b;
    if (!hit)
        throw UserError("Bot not found.");
    std::string tok = secretUnprotect((*hit)["token"].asStr());
    if (tok.empty())
        throw UserError("Vanguard can't read that saved token any more. Remove the bot and add it again.");
    bool was = e.gatewayWanted();
    e.stop();
    e.cfg->secretSet("bot_token", tok);
    (*hit)["last_used"] = isoUtc();
    writeBots(e, list);
    e.api.token.clear();
    e.cache.setMe(Json());
    std::string name = (*hit)["name"].asStr();
    e.logAction(BY, "", "BOT switched to " + name);
    try {
        e.start();
    } catch (const Cancelled&) {
        throw;
    } catch (const std::exception& ex) {
        e.log("warn", std::string("Couldn't connect after switching bots: ") + ex.what());
    }
    Json r = ok("Switched to \xE2\x80\x9C" + name + "\xE2\x80\x9D - connecting\xE2\x80\xA6");
    r["wasRunning"] = was;
    r["bots"] = botViews(e, list);
    return r;
}

// The optional modules
const ModDef& MOD(const Json& v) {
    const ModDef* m = modules::find(STR(v, 30));
    if (!m)
        throw UserError("Unknown module.");
    return *m;
}

Json a_moduleGet(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    Json out = Json::object();
    for (const Json& id : p["ids"].arr())
        out[MOD(id).id] = e.modules.cfg(gid, MOD(id).id);
    return jobj({{"settings", out}});
}

Json a_moduleSet(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    const ModDef& m = MOD(p["id"]);
    Json c = modules::normalize(m.id, p["cfg"]);
    std::string miss = modules::missing(m.id, c);
    if (!miss.empty())
        throw UserError(miss);
    auto check = [&](const ModField& f, const Json& v) {
        std::string s = v.asStr();
        if (s.empty())
            return;
        if ((f.type == "channel" || f.type == "category") && !e.cache.channel(gid, s).isObj())
            throw UserError(m.name + ": the channel for \xE2\x80\x9C" + f.label +
                            "\xE2\x80\x9D doesn't exist any more. Pick another one.");
        if (f.type == "url" && streamer::cleanUrl(s).empty())
            throw UserError(m.name + ": \xE2\x80\x9C" + clip(s, 80) +
                            "\xE2\x80\x9D is not a link. It should look like https://twitch.tv/yourname");
        if (f.type == "role" && !e.cache.findRole(gid, s).isObj())
            throw UserError(m.name + ": there is no role called \xE2\x80\x9C" + s + "\xE2\x80\x9D.");
    };
    if (c["enabled"].asBool()) {
        if (premium::needs(m.id))
            e.needPremium(m.id.c_str());
        for (const auto& f : m.fields)
            check(f, c[f.key]);
        for (const Json& x : c["items"].arr())
            for (const auto& f : m.item)
                check(f, x[f.key]);
    }
    e.modules.save(gid, m.id, c);
    e.learnMembers(gid);
    e.logAction(BY, gid, upper(m.name) + (c["enabled"].asBool() ? " ON" : " OFF") + " (saved)");
    return c;
}

Json a_modulePost(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return e.modules.postPanel(gid, MOD(p["id"]).id, IDV(p["channelId"], "channel"), BY);
}

// title and game: only for this stream, the saved ones stay
Json a_streamLive(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return e.modules.goLive(gid, STR(p["title"], 200), STR(p["game"], 200), BY);
}

Json a_streamEnd(Engine& e, const Json& p) {
    return e.modules.endLive(gOf(e, p), BY);
}

Json a_streamState(Engine& e, const Json& p) {
    return e.modules.live(GID(p["gid"]));
}

Json a_streamLink(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    Json ch = textChannel(e, gid, p["channelId"]);
    return e.modules.postLink(gid, ch["id"].text(), STR(p["url"], 500), STR(p["title"], 250),
                              STR(p["text"], 3000), BY);
}

// The saved copy of a server, and what was deleted
Json a_guardState(Engine& e, const Json& p) {
    return e.guard.state(gOf(e, p));
}

Json a_guardSave(Engine& e, const Json& p) {
    return e.guard.saveNow(gOf(e, p));
}

Json a_guardRebuild(Engine& e, const Json& p) {
    return e.guard.rebuild(gOf(e, p), p["ids"], BY);
}

Json a_guardCancel(Engine& e, const Json& p) {
    return e.guard.cancel(gOf(e, p));
}

Json a_guardRoles(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return e.guard.giveRolesBack(gid, IDV(p["userId"], "user"), BY);
}

/// which command needs which level, and staff roles that can do more by hand than their level allows
Json a_staffInfo(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    Json levels = Json::array();
    for (int l = staff::HELPER; l <= staff::ADMIN; l++) {
        Json names = Json::array();
        for (const auto& c : interactions::commands())
            if (staff::needed(c.name) == l)
                names.push(std::string(c.name));
        levels.push(jobj({{"name", staff::nameOf(l)}, {"commands", names}}));
    }
    return jobj({{"levels", levels}, {"leaks", staff::leaks(e, gid)}});
}

Json a_tickets(Engine& e, const Json& p) {
    return jobj({{"rows", e.modules.tickets(GID(p["gid"]))}});
}

Json a_ticketClose(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return ok(e.modules.closeTicket(gid, IDV(p["channelId"], "channel"), BY));
}

// read by number, never by a path from outside
Json a_ticketText(Engine& e, const Json& p) {
    std::string gid = GID(p["gid"]), t;
    long long no = INT(p["no"], 0, 1, 1000000000);
    if (!readFile(
            pathJoin(pathJoin(pathJoin(e.home, "transcripts"), safeName(gid)), fmt("ticket-%04lld.txt", no)),
            t))
        throw UserError("There is no saved transcript for that ticket.");
    return jobj({{"body", t}});
}

Json a_massBan(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return e.modules.massBan(gid, STR(p["ids"], 20000), trim(STR(p["reason"], 400)),
                             (int)INT(p["deleteDays"], 0, 0, 7), BY);
}

Json a_recentJoins(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    try {
        return e.modules.recentJoins(gid, INT(p["minutes"], 10, 1, 10080), INT(p["maxAge"], 0, 0, 3650));
    } catch (const ApiError& ex) {
        if (ex.status == 403)
            throw UserError(
                "Discord won't list the members until you switch on \xE2\x80\x9CServer Members Intent\xE2\x80\x9D in the Developer Portal.");
        throw;
    }
}

Json a_cleanJoins(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return e.modules.cleanJoins(gid, INT(p["minutes"], 10, 1, 10080), INT(p["maxAge"], 0, 0, 3650),
                                STR(p["action"], 10), trim(STR(p["reason"], 400)), BY);
}

Json a_voice(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return e.modules.voice(gid, findUser(e, gid, p["user"]), STR(p["what"], 20), STR(p["channelId"], 40), BY);
}

Json a_insights(Engine& e, const Json& p) {
    return e.modules.insights(GID(p["gid"]), INT(p["days"], 30, 1, 3650));
}

// Music
Json a_music(Engine& e, const Json& p) {
    return e.music.state(GID(p["gid"]));
}

Json a_musicLibrary(Engine& e, const Json& p) {
    return e.music.library(STR(p["search"], 200));
}

Json a_musicPlay(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    Track t = e.music.find(STR(p["id"], 200));
    return ok(e.music.play(gid, IDV(p["channelId"], "voice channel"), {t}, truthy(p["next"])));
}

Json a_musicPlayAll(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return ok(e.music.playAll(gid, IDV(p["channelId"], "voice channel"), ""));
}

Json a_musicDo(Engine& e, const Json& p) {
    return ok(e.music.control(GID(p["gid"]), STR(p["what"], 20), p["value"]));
}

Json a_musicFolder(Engine& e, const Json& p) {
    e.music.setFolder(STR(p["path"], 1000));
    return e.music.library("");
}

Json a_musicRescan(Engine& e, const Json&) {
    e.music.rescan();
    return e.music.library("");
}

Json a_musicStation(Engine& e, const Json& p) {
    e.music.addStation(STR(p["name"], 200), STR(p["url"], 1000));
    return ok("Station added.");
}

Json a_musicStationRemove(Engine& e, const Json& p) {
    e.music.removeStation(STR(p["id"], 40));
    return ok("Station removed.");
}

// Levels, giveaways, polls
Json a_levels(Engine& e, const Json& p) {
    return jobj({{"rows", e.community.leaderboard(GID(p["gid"]), 200)}});
}

Json a_levelsReset(Engine& e, const Json& p) {
    std::string gid = GID(p["gid"]), uid = truthy(p["userId"]) ? IDV(p["userId"], "user") : "";
    e.community.resetLevels(gid, uid);
    e.logAction(BY, gid, uid.empty() ? "LEVELS reset for everybody" : "LEVELS reset for " + uid);
    return ok(uid.empty() ? "Everybody starts again at level 0." : "Back to level 0.");
}

Json a_giveaways(Engine& e, const Json& p) {
    return jobj({{"rows", e.community.giveaways(GID(p["gid"]))}});
}

Json a_giveawayStart(Engine& e, const Json& p) {
    std::string gid = gOf(e, p), role = truthy(p["role"]) ? IDV(p["role"], "role") : "";
    return ok(e.community.startGiveaway(gid, textChannel(e, gid, p["channelId"])["id"].text(),
                                        STR(p["prize"], 400), mod::parseDuration(STR(p["duration"], 40), 'h'),
                                        INT(p["winners"], 1, 1, 20), role, BY));
}

Json a_giveawayEnd(Engine& e, const Json& p) {
    return ok(e.community.endGiveaway(gOf(e, p), "", IDV(p["id"], "giveaway"), BY));
}

Json a_giveawayReroll(Engine& e, const Json& p) {
    return ok(e.community.reroll(gOf(e, p), "", IDV(p["id"], "giveaway"), BY));
}

Json a_poll(Engine& e, const Json& p) {
    std::string gid = gOf(e, p);
    return ok(e.community.poll(gid, textChannel(e, gid, p["channelId"])["id"].text(),
                               STR(p["question"], 1000), STR(p["answers"], 2000), INT(p["hours"], 24, 1, 768),
                               truthy(p["many"]), BY));
}

// Modules overview
Json a_modules(Engine& e, const Json& p) {
    std::string gid = truthy(p["gid"]) ? GID(p["gid"]) : "";
    Json st = e.state();
    bool on = st["gateway"].asStr() == "online";
    Json cfg = gid.empty() ? mod::getCfg(Json()) : mod::getCfg(e.store.getGs(gid, "modcfg"));
    Json a = gid.empty() ? automodDefaults() : automodNormalize(e.store.getGs(gid, "automod"));
    std::string needs = on ? "" : "needs the bot online";
    bool slash = !e.getG("slash_sig").asStr().empty();
    auto mk = [](const char* id, const char* name, bool isOn, const std::string& note) {
        return jobj({{"id", id}, {"name", name}, {"on", isOn}, {"note", note}});
    };
    Json list = Json::array();
    list.push(mk("moderation", "Moderation feed", on || e.store.messageCount() > 0,
                 on ? "live" : "shows saved messages; live when the bot is online"));
    list.push(
        mk("modtools", "Mod Tools", true, "works over the internet connection, bot need not be online"));
    list.push(mk("cases", "Cases", true, std::to_string(e.store.stats().cases) + " saved"));
    bool ar = cfg["antiraid"]["enabled"].asBool();
    list.push(mk("antiraid", "Anti-Raid & Setup", ar,
                 ar ? (needs.empty() ? "active" : needs) : "switched off in Setup"));
    bool am = a["enabled"].asBool();
    list.push(mk("automod", "Auto Moderation", am,
                 am ? (!needs.empty()           ? needs
                       : st["reduced"].asBool() ? "limited: Message Content switch is off"
                                                : "active")
                    : "switched off"));
    list.push(mk("slash", "Slash commands", slash, slash ? "registered" : "not registered yet"));
    list.push(mk("modbuttons", "Mod Buttons", true, "post the panel from the Mod Buttons page"));
    list.push(mk("database", "Message archive", e.getG("archive", true).asBool(true),
                 "saves messages while the bot is online"));
    list.push(mk("presence", "Rich Presence", presence::getCfg(e.getG("rich"))["enabled"].asBool(),
                 e.presence.status()));
    for (const ModDef& d : modules::defs()) {
        bool m = !gid.empty() && e.modules.on(gid, d.id);
        std::string note = m ? (needs.empty() ? "active" : needs) : d.about;
        list.push(mk(d.id.c_str(), d.name.c_str(), m, note));
    }
    list.push(mk("bulk", "Bulk Actions", true, "ban a list of people, clean up after a raid, control voice"));
    list.push(mk("insights", "Insights", true, "who moderates how much, and who causes trouble"));
    list.push(
        mk("giveaways", "Giveaways & Polls", true, "started from their page, or with /giveaway and /poll"));
    if (!e.premium())
        for (Json& x : list.arrMut())
            if (premium::needs(x["id"].asStr())) {
                x["on"] = false;
                x["locked"] = true;
            }
    return jobj({{"online", on}, {"reduced", st["reduced"].asBool()}, {"list", list}});
}

const std::map<std::string, Fn>& table() {
    static const std::map<std::string, Fn> t = {{"status", a_status},
                                                {"start", a_start},
                                                {"stop", a_stop},
                                                {"pageNow", a_pageNow},
                                                {"guilds", a_guilds},
                                                {"guildInfo", a_guildInfo},
                                                {"feed", a_feed},
                                                {"deleteMessage", a_deleteMessage},
                                                {"lookup", a_lookup},
                                                {"act", a_act},
                                                {"deleteNote", a_deleteNote},
                                                {"purge", a_purge},
                                                {"lockChannel", a_lockChannel},
                                                {"slowmode", a_slowmode},
                                                {"lockdown", a_lockdown},
                                                {"slowmodeAll", a_slowmodeAll},
                                                {"raid", a_raid},
                                                {"raidState", a_raidState},
                                                {"templates", a_templates},
                                                {"setTemplates", a_setTemplates},
                                                {"cases", a_cases},
                                                {"caseGet", a_caseGet},
                                                {"caseToggle", a_caseToggle},
                                                {"caseReason", a_caseReason},
                                                {"casesCsv", a_casesCsv},
                                                {"modcfg", a_modcfg},
                                                {"setModcfg", a_setModcfg},
                                                {"testWelcome", a_testWelcome},
                                                {"automod", a_automod},
                                                {"setAutomod", a_setAutomod},
                                                {"automodTest", a_automodTest},
                                                {"buttons", a_buttons},
                                                {"setButtons", a_setButtons},
                                                {"postButtons", a_postButtons},
                                                {"registerCommands", a_registerCommands},
                                                {"commandList", a_commandList},
                                                {"chatChannels", a_chatChannels},
                                                {"chatHistory", a_chatHistory},
                                                {"chatSend", a_chatSend},
                                                {"chatEmbed", a_chatEmbed},
                                                {"channelList", a_channelList},
                                                {"chanCreate", a_chanCreate},
                                                {"chanRename", a_chanRename},
                                                {"chanDelete", a_chanDelete},
                                                {"memberList", a_memberList},
                                                {"memberMessages", a_memberMessages},
                                                {"banList", a_banList},
                                                {"actions", a_actions},
                                                {"clearActions", a_clearActions},
                                                {"dbStats", a_dbStats},
                                                {"dbArchive", a_dbArchive},
                                                {"dbDeleteOld", a_dbDeleteOld},
                                                {"dbClearServer", a_dbClearServer},
                                                {"dbVacuum", a_dbVacuum},
                                                {"dbBackup", a_dbBackup},
                                                {"profile", a_profile},
                                                {"profileSet", a_profileSet},
                                                {"profileServer", a_profileServer},
                                                {"profileServerSet", a_profileServerSet},
                                                {"botStatus", a_botStatus},
                                                {"setBotStatus", a_setBotStatus},
                                                {"rich", a_rich},
                                                {"setRich", a_setRich},
                                                {"richPreview", a_richPreview},
                                                {"richPreset", a_richPreset},
                                                {"bots", a_bots},
                                                {"botAdd", a_botAdd},
                                                {"botRename", a_botRename},
                                                {"botRemove", a_botRemove},
                                                {"botUse", a_botUse},
                                                {"modules", a_modules},
                                                {"music", a_music},
                                                {"musicLibrary", a_musicLibrary},
                                                {"musicPlay", a_musicPlay},
                                                {"musicPlayAll", a_musicPlayAll},
                                                {"musicDo", a_musicDo},
                                                {"musicFolder", a_musicFolder},
                                                {"musicRescan", a_musicRescan},
                                                {"musicStation", a_musicStation},
                                                {"musicStationRemove", a_musicStationRemove},
                                                {"levels", a_levels},
                                                {"levelsReset", a_levelsReset},
                                                {"giveaways", a_giveaways},
                                                {"giveawayStart", a_giveawayStart},
                                                {"giveawayEnd", a_giveawayEnd},
                                                {"giveawayReroll", a_giveawayReroll},
                                                {"poll", a_poll},
                                                {"moduleGet", a_moduleGet},
                                                {"moduleSet", a_moduleSet},
                                                {"modulePost", a_modulePost},
                                                {"streamLive", a_streamLive},
                                                {"streamEnd", a_streamEnd},
                                                {"streamState", a_streamState},
                                                {"streamLink", a_streamLink},
                                                {"guardState", a_guardState},
                                                {"guardSave", a_guardSave},
                                                {"guardRebuild", a_guardRebuild},
                                                {"guardCancel", a_guardCancel},
                                                {"guardRoles", a_guardRoles},
                                                {"staffInfo", a_staffInfo},
                                                {"tickets", a_tickets},
                                                {"ticketClose", a_ticketClose},
                                                {"ticketText", a_ticketText},
                                                {"massBan", a_massBan},
                                                {"recentJoins", a_recentJoins},
                                                {"cleanJoins", a_cleanJoins},
                                                {"voice", a_voice},
                                                {"insights", a_insights}};
    return t;
}

}  // namespace

Json botInvoke(Engine& e, const std::string& name, const Json& params) {
    auto it = table().find(name);
    if (it == table().end())
        throw UserError("Unknown action.");
    return it->second(e, params.isObj() ? params : Json::object());
}

std::vector<std::string> botApiNames() {
    std::vector<std::string> v;
    for (const auto& kv : table())
        v.push_back(kv.first);
    return v;
}

}  // namespace vg
