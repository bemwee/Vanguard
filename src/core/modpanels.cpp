// modpanels.cpp - the modules members talk to: ticket / verify / self-role panels, reports, suggestions,
// tags.
#include <algorithm>
#include "bot.h"
#include "modutil.h"
#include "staff.h"

namespace vg {
using namespace modutil;

// Panels + buttons
Json Modules::postPanel(const std::string& gid, const std::string& id, const std::string& cid,
                        const std::string& by) {
    if (id != "tickets" && id != "verify" && id != "selfroles" && id != "streamer")
        throw UserError("This module has no panel to post.");
    Json ch = e_.cache.channel(gid, cid);
    if (!ch.isObj() || (ch["type"].asInt() != 0 && ch["type"].asInt() != 5))
        throw UserError("Pick a text channel.");
    Json c = cfg(gid, id);
    if (!c["enabled"].asBool())
        throw UserError("Switch the module on and save it first.");
    std::string miss = modules::missing(id, c);
    if (!miss.empty())
        throw UserError(miss);
    if (id == "streamer") {
        e_.rest.send(cid, streamLinks(gid));
        rememberPanel(gid, id, cid);
        e_.logAction(by, gid, "LINKS posted in #" + ch["name"].asStr());
        return jobj({{"ok", true}, {"text", "Your links are in #" + ch["name"].asStr() + "."}});
    }
    auto safeRole = [&](const std::string& name) {
        Json r = e_.cache.findRole(gid, name);
        if (!r.isObj())
            throw UserError("No role called \xE2\x80\x9C" + name + "\xE2\x80\x9D.");
        if (modules::riskyRole(permBits(r["permissions"])) || r["managed"].asBool())
            throw UserError(
                "\xE2\x80\x9C" + r["name"].asStr() +
                "\xE2\x80\x9D has moderator powers or belongs to a bot, so a button can't hand it out.");
        return r;
    };
    Json comps = Json::array();
    if (id == "tickets")
        comps.push(row({btn("vg:ticket:open", c["button"].asStr(), 1)}));
    else if (id == "verify") {
        safeRole(c["role"].asStr());
        comps.push(row({btn("vg:verify", c["button"].asStr(), 3)}));
    } else {
        std::vector<Json> line;
        std::set<std::string> seen;
        for (const Json& x : c["items"].arr()) {
            // Discord refuses two buttons with the same id
            Json r = safeRole(x["role"].asStr());
            if (!seen.insert(r["id"].text()).second)
                continue;
            line.push_back(btn("vg:role:" + r["id"].text(),
                               x["label"].asStr().empty() ? r["name"].asStr() : x["label"].asStr(), 2));
            if (line.size() == 5) {
                comps.push(row(line));
                line.clear();
            }
        }
        if (!line.empty())
            comps.push(row(line));
    }
    e_.rest.send(cid, jobj({{"embeds", jarr({jobj({{"title", c["title"].asStr()},
                                                   {"description", c["text"].asStr()},
                                                   {"color", PURPLE}})})},
                            {"components", comps}}));
    rememberPanel(gid, id, cid);
    e_.logAction(by, gid, upper(id) + " panel posted in #" + ch["name"].asStr());
    return jobj({{"ok", true}, {"text", "Posted in #" + ch["name"].asStr() + "."}});
}

void Modules::rememberPanel(const std::string& gid, const std::string& id, const std::string& cid) {
    std::lock_guard<std::mutex> l(stateMu_);
    Json p = e_.store.getGs(gid, "panels");
    if (!p.isObj())
        p = Json::object();
    p[id] = cid;
    e_.store.setGs(gid, "panels", p);
}

/// a deleted channel was rebuilt: its button panels and sticky message are posted again
void Modules::channelBack(const std::string& gid, const std::string& cid) {
    const Json p = e_.store.getGs(gid, "panels");
    for (const std::string& id : p.keys()) {
        if (p[id].asStr() != cid)
            continue;
        try {
            postPanel(gid, id, cid, "\xF0\x9F\x9B\xA1 Anti-Nuke");
        } catch (const Cancelled&) {
            throw;
        } catch (const std::exception& ex) {
            e_.log("warn", "The " + id + " panel couldn't be posted again: " + ex.what());
        }
    }
    std::lock_guard<std::mutex> l(mu_);
    stickyDirty_[gid + ":" + cid] = true;
}

bool Modules::isStaff(const std::string& gid, const Json& m) const {
    if (hasPerm(m["permissions"], P::MANAGE_MESSAGES))
        return true;
    Json s = e_.cache.findRole(gid, cfg(gid, "tickets")["staff"].asStr());
    return s.isObj() && hasRole(m, s["id"].text());
}

std::string Modules::button(const Json& it, const std::string& customId) {
    std::string gid = it["guild_id"].text();
    const Json& me = it["member"];
    std::string uid = me["user"]["id"].text(), uname = me["user"]["username"].asStr();
    std::vector<std::string> p = split(customId, ':');
    std::string kind = p.size() > 1 ? p[1] : "", arg = p.size() > 2 ? p[2] : "";
    Act a;
    a.gid = gid;
    a.uid = uid;
    if (kind == "ticket" && arg == "open")
        return openTicket(gid, me);
    if (kind == "ticket" && arg == "close")
        return closeTicket(gid, it["channel_id"].text(), uname, me);
    if (kind == "ticket" && arg == "claim") {
        if (!isStaff(gid, me))
            throw UserError("Only staff can claim a ticket.");
        e_.rest.send(it["channel_id"].text(),
                     jobj({{"content", "\xF0\x9F\x99\x8B <@" + uid + "> is taking care of this ticket."},
                           {"allowed_mentions", noPings()}}));
        return "It's yours.";
    }
    if (kind == "give")
        return e_.community.enter(gid, me, it["message"]["id"].text());
    if (kind == "music") {
        std::string said = e_.music.command(gid, me, arg, Json());
        // the next song needs a moment before the card can show it
        if (arg == "skip")
            sleepMs(300);
        try {
            e_.rest.editMessage(it["channel_id"].text(), it["message"]["id"].text(), e_.music.card(gid));
        } catch (const ApiError&) {
            // the answer below is enough
        }
        return said;
    }
    if (kind == "verify") {
        Json c = cfg(gid, "verify");
        if (!c["enabled"].asBool())
            throw UserError("Verification is switched off right now.");
        long long need = c["min_age"].asInt();
        if (need > 0 && mod::accountAgeDays(uid) < (double)need)
            throw UserError("Your Discord account is too new for this server (it must be " +
                            std::to_string(need) + " days old). Please ask a moderator.");
        Json r = e_.cache.findRole(gid, c["role"].asStr());
        if (!r.isObj())
            throw UserError("The role to give doesn't exist any more - please tell a moderator.");
        if (modules::riskyRole(permBits(r["permissions"])))
            throw UserError(
                "That role has moderator powers, so I won't give it to everyone. Please tell a moderator.");
        if (hasRole(me, r["id"].text()))
            return "You are already verified.";
        a.by = "\xE2\x9C\x85 Verify";
        e_.mod.role(a, r["id"].text(), true);
        return "You're in - welcome!";
    }
    if (kind == "role") {
        Json c = cfg(gid, "selfroles");
        if (!c["enabled"].asBool())
            throw UserError("Self-roles are switched off right now.");
        bool listed = false;
        for (const Json& x : c["items"].arr())
            if (e_.cache.findRole(gid, x["role"].asStr())["id"].text() == arg)
                listed = true;
        Json r = e_.cache.role(gid, arg);
        if (!listed || !r.isObj())
            throw UserError("That role isn't on offer any more.");
        // checked on every press: roles change
        if (modules::riskyRole(permBits(r["permissions"])))
            throw UserError("That role has moderator powers, so it can't be picked.");
        bool give = !hasRole(me, arg);
        a.by = "\xF0\x9F\x8E\xAD Self-roles";
        e_.mod.role(a, arg, give);
        return give ? "You now have **" + r["name"].asStr() + "**."
                    : "Took **" + r["name"].asStr() + "** away.";
    }
    if (kind == "report")
        return reportButton(it, p);
    throw UserError("That button is not available any more.");
}

// Tickets
Json Modules::tickets(const std::string& gid) const {
    Json a = Json::array();
    const Json all = e_.store.getGs(gid, "tickets");
    for (size_t i = all.size(); i-- > 0;)
        a.push(all.at(i));
    return a;
}

/// what people may do in a ticket - only things the bot may do itself, or Discord refuses the whole channel
static uint64_t ticketPerms(Engine& e, const std::string& gid) {
    const uint64_t want =
        P::VIEW_CHANNEL | P::SEND_MESSAGES | P::READ_MESSAGE_HISTORY | P::ATTACH_FILES | P::EMBED_LINKS;
    Json me = e.cache.member(gid, e.cache.me()["id"].text());
    return me.isObj() ? want & e.cache.perms(gid, me) : want;
}

std::string Modules::openTicket(const std::string& gid, const Json& member) {
    Json c = cfg(gid, "tickets");
    if (!c["enabled"].asBool())
        throw UserError("Tickets are switched off right now.");
    std::string uid = member["user"]["id"].text(), uname = member["user"]["username"].asStr(), open;
    long long mine = 0, no = 1;
    // two quick presses must not open two tickets
    std::lock_guard<std::mutex> one(ticketMu_);
    const Json before = e_.store.getGs(gid, "tickets");
    for (const Json& t : before.arr()) {
        no = std::max(no, t["no"].asInt() + 1);
        if (t["open"].asBool() && t["user"].asStr() == uid &&
            e_.cache.channel(gid, t["channel"].asStr()).isObj()) {
            mine++;
            open = t["channel"].asStr();
        }
    }
    if (mine >= c["max"].asInt())
        throw UserError("You already have an open ticket: <#" + open + ">");
    if (!cooldown("tk:" + gid + ":" + uid, 600, 5))
        throw UserError("You opened a lot of tickets just now. Please wait a few minutes.");
    Json staff = e_.cache.findRole(gid, c["staff"].asStr());
    const uint64_t see = ticketPerms(e_, gid);
    auto allow = [](const std::string& id, int type, uint64_t yes, uint64_t no_) {
        return jobj(
            {{"id", id}, {"type", type}, {"allow", std::to_string(yes)}, {"deny", std::to_string(no_)}});
    };
    Json ow = jarr({allow(gid, 0, 0, P::VIEW_CHANNEL), allow(uid, 1, see, 0),
                    allow(e_.cache.me()["id"].text(), 1, see, 0)});
    if (staff.isObj())
        ow.push(allow(staff["id"].text(), 0, see, 0));
    Json body = jobj({{"name", fmt("ticket-%04lld", no)},
                      {"type", 0},
                      {"topic", "Ticket of " + uname + " (" + uid + ")"},
                      {"permission_overwrites", ow}});
    if (e_.cache.channel(gid, c["category"].asStr())["type"].asInt() == 4)
        body["parent_id"] = c["category"].asStr();
    Json ch = e_.rest.createChannel(gid, body, mod::cleanReason(uname, "ticket"));
    std::string cid = ch["id"].text();
    ch["guild_id"] = gid;
    e_.cache.putChannel(gid, ch);
    {
        std::lock_guard<std::mutex> l(stateMu_);
        Json all = e_.store.getGs(gid, "tickets");
        if (!all.isArr())
            all = Json::array();
        all.push(jobj({{"no", no},
                       {"channel", cid},
                       {"user", uid},
                       {"name", uname},
                       {"open", true},
                       {"ts", isoUtc()}}));
        while (all.size() > 1000)
            all.arrMut().erase(all.arrMut().begin());
        e_.store.setGs(gid, "tickets", all);
    }
    Json roles = Json::array();
    std::string text =
        mod::render(c["welcome"].asStr(),
                    {{"mention", "<@" + uid + ">"}, {"user", uname}, {"server", e_.mod.guildName(gid)}});
    if (staff.isObj()) {
        text = "<@&" + staff["id"].text() + ">\n" + text;
        roles.push(staff["id"].text());
    }
    e_.rest.send(cid, jobj({{"content", clip(text, 1990)},
                            {"allowed_mentions", jobj({{"users", jarr({uid})}, {"roles", roles}})},
                            {"components", jarr({row({btn("vg:ticket:claim", "Claim", 2),
                                                      btn("vg:ticket:close", "Close ticket", 4)})})}}));
    e_.logAction(uname, gid, "TICKET #" + std::to_string(no) + " opened");
    return "Your ticket is open: <#" + cid + ">";
}

std::string Modules::closeTicket(const std::string& gid, const std::string& cid, const std::string& by,
                                 const Json& member) {
    std::lock_guard<std::mutex> one(ticketMu_);
    Json t;
    {
        const Json all = e_.store.getGs(gid, "tickets");
        for (const Json& x : all.arr())
            if (x["channel"].asStr() == cid && x["open"].asBool())
                t = x;
    }
    if (!t.isObj())
        throw UserError("This is not an open ticket.");
    if (member.isObj() && member["user"]["id"].text() != t["user"].asStr() && !isStaff(gid, member))
        throw UserError("Only staff or the person who opened it can close a ticket.");
    std::vector<Json> msgs;
    std::string before;
    // the last 1000 messages
    for (int page = 0; page < 10; page++) {
        std::vector<Json> p;
        try {
            p = e_.rest.history(cid, 100, before);
        } catch (const ApiError& ex) {
            if (ex.status == 404)
                break;
            throw;
        }
        msgs.insert(msgs.end(), p.begin(), p.end());
        if (p.size() < 100)
            break;
        before = p.back()["id"].text();
    }
    std::string text = "Ticket #" + t["no"].text() + " of " + t["name"].asStr() + " (" + t["user"].asStr() +
                       ")\nOpened " + t["ts"].asStr() + ", closed " + isoUtc() + " by " + by + "\n\n";
    for (size_t i = msgs.size(); i-- > 0;) {
        const Json& m = msgs[i];
        text += "[" + m["timestamp"].asStr().substr(0, 16) + "] " + m["author"]["username"].asStr() + ": " +
                m["content"].asStr();
        for (const Json& f : m["attachments"].arr())
            text += " <" + f["url"].asStr() + ">";
        text += "\n";
    }
    std::string dir = pathJoin(pathJoin(e_.home, "transcripts"), safeName(gid)),
                file = pathJoin(dir, fmt("ticket-%04lld.txt", t["no"].asInt()));
    makeDirs(dir);
    if (!writeFile(file, text))
        throw UserError("The transcript couldn't be saved, so the ticket stays open. Is the disk full?");
    try {
        e_.rest.deleteChannel(cid, mod::cleanReason(by, "ticket closed"));
    } catch (const ApiError& ex) {
        if (ex.status != 404)
            throw;
    }
    e_.cache.apply("CHANNEL_DELETE", jobj({{"id", cid}, {"guild_id", gid}}));
    {
        std::lock_guard<std::mutex> l(stateMu_);
        Json all = e_.store.getGs(gid, "tickets");
        for (Json& x : all.arrMut())
            if (x["channel"].asStr() == cid) {
                x["open"] = false;
                x["closed_by"] = by;
                x["closed"] = isoUtc();
                x["file"] = file;
            }
        e_.store.setGs(gid, "tickets", all);
    }
    std::string last = text;
    if (last.size() > 1500) {
        size_t s = last.size() - 1500;
        while (s < last.size() && ((unsigned char)last[s] & 0xC0) == 0x80)
            s++;
        last = "...\n" + last.substr(s);
    }
    queueCard(cfg(gid, "tickets")["channel"].asStr(),
              embed("Ticket #" + t["no"].text() + " closed", BLUE,
                    {{"Opened by", "<@" + t["user"].asStr() + ">"},
                     {"Closed by", by},
                     {"Messages", std::to_string(msgs.size())}},
                    "```\n" + replaceAll(last, "```", "'''") + "\n```"));
    e_.logAction(by, gid, "TICKET #" + t["no"].text() + " closed");
    return "Ticket #" + t["no"].text() + " is closed.";
}

std::string Modules::ticketAdd(const std::string& gid, const std::string& cid, const std::string& uid,
                               const Json& member) {
    bool open = false;
    const Json all = e_.store.getGs(gid, "tickets");
    for (const Json& x : all.arr())
        if (x["channel"].asStr() == cid && x["open"].asBool())
            open = true;
    if (!open)
        throw UserError("Use this inside an open ticket.");
    if (!isStaff(gid, member))
        throw UserError("Only staff can add people to a ticket.");
    Resolved r = e_.mod.resolve(gid, uid);
    if (!r.member.isObj())
        throw UserError("That user is not in the server.");
    e_.rest.setOverwrite(cid, r.user["id"].text(),
                         jobj({{"type", 1}, {"allow", std::to_string(ticketPerms(e_, gid))}, {"deny", "0"}}),
                         mod::cleanReason(member["user"]["username"].asStr(), "added to ticket"));
    return "Added " + Moderator::name(r.user) + " to this ticket.";
}

// Reports + suggestions + tags
std::string Modules::report(const std::string& gid, const Json& reporter, const Json& target,
                            const std::string& reason, const std::string& cid, const Json& msg) {
    Json c = cfg(gid, "reports");
    if (!c["enabled"].asBool() || c["channel"].asStr().empty())
        throw UserError("Reports are not switched on in this server.");
    std::string rid = reporter["user"]["id"].text(), tid = target["id"].text();
    if (rid == tid)
        throw UserError("You can't report yourself.");
    if (!cooldown("rp:" + gid + ":" + rid, 600, 5))
        throw UserError("You sent a lot of reports just now. Please wait a few minutes.");
    std::vector<Json> b = {btn("vg:report:done", "Mark as handled", 3)};
    if (!target["bot"].asBool())
        b.push_back(btn("vg:report:timeout:" + tid, "Time out 1 hour", 2));
    if (msg.isObj())
        b.push_back(btn("vg:report:delete:" + cid + ":" + msg["id"].text(), "Delete the message", 4));
    Json em = embed("\xF0\x9F\x9A\xA9 New report", 0xFF9F43,
                    {{"Reported", userTag(target)},
                     {"By", userTag(reporter["user"])},
                     {"Where", "<#" + cid + ">"},
                     {"Active warnings", std::to_string(e_.store.countActiveWarns(gid, tid))},
                     {"Reason", reason},
                     {"Message", msg["content"].asStr()},
                     {"Link", msg.isObj() ? messageLink(gid, cid, msg["id"].text()) : ""}});
    Json body =
        jobj({{"embeds", jarr({em})}, {"components", jarr({row(b)})}, {"allowed_mentions", noPings()}});
    Json ping = e_.cache.findRole(gid, c["ping"].asStr());
    if (ping.isObj()) {
        body["content"] = "<@&" + ping["id"].text() + ">";
        body["allowed_mentions"] = jobj({{"roles", jarr({ping["id"].text()})}});
    }
    try {
        e_.rest.send(c["channel"].asStr(), body);
    } catch (const ApiError& ex) {
        e_.log("warn", std::string("A report couldn't be posted: ") + ex.what());
        throw UserError("Your report couldn't be delivered - please message a moderator directly.");
    }
    e_.logAction(reporter["user"]["username"].asStr(), gid,
                 "REPORT about " + target["username"].asStr() + ": " + clip(reason, 120));
    return "Thank you - the moderators have your report.";
}

std::string Modules::reportButton(const Json& it, const std::vector<std::string>& p) {
    std::string gid = it["guild_id"].text(), what = p.size() > 2 ? p[2] : "",
                by = it["member"]["user"]["username"].asStr(), result;
    std::string command = what == "delete" ? "purge" : what == "timeout" ? "timeout" : "warn";
    if (!staff::mayUse(e_, it, command, what == "delete" ? "manage_messages" : "moderate_members"))
        throw UserError("You don't have permission to use this button.");
    if (what == "done")
        result = "Handled by " + by;
    else if (what == "timeout" && p.size() > 3) {
        Act a;
        a.gid = gid;
        a.uid = p[3];
        a.by = by;
        a.source = "report";
        a.reason = "Reported by a member";
        a.seconds = 3600;
        a.actor = it["member"];
        result = e_.mod.timeout(a)["text"].asStr() + " By " + by;
    } else if (what == "delete" && p.size() > 4) {
        if (!e_.cache.channel(gid, p[3]).isObj())
            throw UserError("That channel is gone.");
        try {
            e_.rest.deleteMessage(p[3], p[4], mod::cleanReason(by, "reported message"));
        } catch (const ApiError& ex) {
            if (ex.status != 404)
                throw;
        }
        e_.store.markDeleted(p[4]);
        e_.logAction(by, gid, "DELETE reported message " + p[4]);
        result = "Message deleted by " + by;
    } else
        throw UserError("That button is not available any more.");
    // show everyone in the channel that it is dealt with
    Json em = it["message"]["embeds"].at(0);
    if (em.isObj() && !it["message"]["id"].text().empty()) {
        if (!em["fields"].isArr())
            em["fields"] = Json::array();
        em["color"] = GREEN;
        if (em["fields"].size() < 25)
            em["fields"].push(jobj({{"name", "Result"}, {"value", clip(result, 1000)}}));
        Json patch = jobj({{"embeds", jarr({em})}});
        if (what == "done")
            patch["components"] = Json::array();
        try {
            e_.rest.editMessage(it["channel_id"].text(), it["message"]["id"].text(), patch);
        } catch (const ApiError&) {
        }
    }
    return result;
}

std::string Modules::suggest(const std::string& gid, const Json& member, const std::string& text) {
    Json c = cfg(gid, "suggestions");
    std::string cid = c["channel"].asStr();
    if (!c["enabled"].asBool() || cid.empty())
        throw UserError("Suggestions are not switched on in this server.");
    if (trim(text).empty())
        throw UserError("Type your idea first.");
    if (!cooldown("sg:" + gid + ":" + member["user"]["id"].text(), 600, 3))
        throw UserError("You sent a few suggestions just now. Please wait a few minutes.");
    Json m = e_.rest.send(cid, jobj({{"embeds", jarr({embed("\xF0\x9F\x92\xA1 Suggestion", PURPLE,
                                                            {{"From", userTag(member["user"])}}, text)})},
                                     {"allowed_mentions", noPings()}}));
    for (const char* em : {"\xF0\x9F\x91\x8D", "\xF0\x9F\x91\x8E"}) {
        try {
            e_.rest.react(cid, m["id"].text(), em);
        } catch (const ApiError&) {
        }
    }
    return "Posted your suggestion in <#" + cid + ">.";
}

std::string Modules::tag(const std::string& gid, const std::string& nameIn) const {
    Json c = cfg(gid, "tags");
    if (!c["enabled"].asBool())
        throw UserError("Tags are not switched on in this server.");
    std::string n = lower(trim(nameIn));
    std::vector<std::string> all;
    for (const Json& x : c["items"].arr()) {
        if (lower(trim(x["name"].asStr())) == n)
            return x["text"].asStr();
        all.push_back(x["name"].asStr());
    }
    throw UserError("No tag called \xE2\x80\x9C" + clip(n, 60) +
                    "\xE2\x80\x9D. There are: " + clip(join(all, ", "), 900));
}

}  // namespace vg
