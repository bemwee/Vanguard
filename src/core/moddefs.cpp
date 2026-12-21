// moddefs.cpp - the one description of every optional module: its settings, their defaults and limits. To add
// a setting, add a line here - the window draws it by itself.
#include <algorithm>
#include <cctype>
#include "modcfg.h"
#include "modules.h"
#include "perms.h"
#include "util.h"

namespace vg {
namespace modules {

static ModField sw(const char* k, const char* l, bool d, const char* h = "") {
    return {k, "switch", l, Json(d), 0, 0, h};
}

static ModField num(const char* k, const char* l, long long d, long long lo, long long hi,
                    const char* h = "") {
    return {k, "num", l, Json(d), lo, hi, h};
}

static ModField txt(const char* k, const char* t, const char* l, const char* d = "", const char* h = "") {
    return {k, t, l, Json(d), 0, 0, h};
}

static std::vector<ModDef> build() {
    std::vector<ModDef> d;
    d.push_back(
        {"eventlog",
         "Event Log",
         "Posts what happens in the server to a private channel, so nothing disappears without a trace.",
         {sw("enabled", "Event log on", false), txt("channel", "channel", "Log channel"),
          sw("deletes", "Deleted messages", true, "Shows the text, as long as the message archive is on."),
          sw("edits", "Edited messages", true), sw("joins", "Joins and leaves", true),
          sw("members", "Nickname and role changes", true), sw("bans", "Bans and unbans", true),
          sw("server", "Channels and roles created or deleted", true),
          sw("voice", "Voice channel joins, moves and leaves", false),
          txt("ignore", "text", "Ignore these channels", "", "channel names, comma separated")},
         {},
         "",
         "channel"});
    d.push_back(
        {"antinuke",
         "Anti-Nuke",
         "Stops a rogue or hacked moderator: too many bans, kicks or deletions in a short time and their power is gone.",
         {sw("enabled", "Anti-nuke on", false,
             "The bot needs 'View Audit Log' and a role above your moderators."),
          num("seconds", "Count over (seconds)", 60, 10, 3600), num("bans", "Bans allowed", 5, 1, 100),
          num("kicks", "Kicks allowed", 5, 1, 100), num("channels", "Channel deletions allowed", 3, 1, 100),
          num("roles", "Role deletions allowed", 3, 1, 100),
          num("webhooks", "New webhooks allowed", 4, 1, 100),
          txt("action", "pick:strip roles|kick|ban|alert only", "When someone goes over", "strip roles"),
          txt("channel", "channel", "Alert channel"),
          txt("trusted", "text", "Never act on these people", "",
              "user IDs, comma separated (the owner is always safe)")},
         {},
         "",
         ""});
    d.push_back({"tickets",
                 "Tickets",
                 "Members press a button and get a private channel with your staff.",
                 {sw("enabled", "Tickets on", false), txt("title", "text", "Panel title", "Need help?"),
                  txt("text", "area", "Panel text",
                      "Press the button and a private channel opens for you and our staff."),
                  txt("button", "text", "Button text", "Open a ticket"),
                  txt("category", "category", "Put tickets in this category"),
                  txt("staff", "role", "Staff role"), txt("channel", "channel", "Post closed tickets to"),
                  num("max", "Open tickets per person", 1, 1, 10),
                  txt("welcome", "area", "First message in a ticket",
                      "Hi {mention}, tell us what is going on. Someone will be with you soon.")},
                 {},
                 "",
                 "staff"});
    d.push_back(
        {"reports",
         "Reports",
         "Members report someone with /report, or right-click a message -> Apps. Your team gets a card with buttons.",
         {sw("enabled", "Reports on", false), txt("channel", "channel", "Send reports to"),
          txt("ping", "role", "Ping this role")},
         {},
         "",
         "channel"});
    d.push_back({"suggestions",
                 "Suggestions",
                 "/suggest posts an idea that everyone can vote on.",
                 {sw("enabled", "Suggestions on", false), txt("channel", "channel", "Post suggestions in")},
                 {},
                 "",
                 "channel"});
    d.push_back({"verify",
                 "Verify button",
                 "New members press a button to get in. Keeps simple bots out.",
                 {sw("enabled", "Verify button on", false), txt("role", "role", "Role they get"),
                  txt("title", "text", "Panel title", "Welcome!"),
                  txt("text", "area", "Panel text",
                      "Read the rules, then press the button to see the rest of the server."),
                  txt("button", "text", "Button text", "I agree"),
                  num("min_age", "Account must be at least (days old)", 0, 0, 365, "0 means: don't check.")},
                 {},
                 "",
                 "role"});
    d.push_back(
        {"selfroles",
         "Self-roles",
         "Members pick their own roles with buttons. Roles with moderator powers are refused.",
         {sw("enabled", "Self-roles on", false), txt("title", "text", "Panel title", "Pick your roles"),
          txt("text", "area", "Panel text", "Press a button to get a role. Press it again to remove it.")},
         {txt("role", "role", "Role"), txt("label", "text", "Button text", "", "empty = the role's name")},
         "role",
         "items"});
    d.push_back(
        {"rolekeep",
         "Keep roles",
         "People who leave and come back get their old roles again, so leaving doesn't shake off a 'Muted' role. Moderator roles are never given back.",
         {sw("enabled", "Give roles back on rejoin", false)},
         {},
         "",
         ""});
    d.push_back({"autoreply",
                 "Auto replies",
                 "Answers common questions by itself.",
                 {sw("enabled", "Auto replies on", false),
                  num("cooldown", "Wait between the same answer (seconds)", 15, 0, 3600)},
                 {txt("trigger", "text", "When a message says"),
                  txt("match", "pick:contains|is exactly|starts with", "How", "contains"),
                  txt("reply", "area", "Answer with", "", "{mention} {user} {server}")},
                 "reply",
                 "items",
                 50});
    d.push_back({"tags",
                 "Tags",
                 "Saved texts anyone can post with /tag - rules, links, how-tos.",
                 {sw("enabled", "Tags on", false)},
                 {txt("name", "text", "Name"), txt("text", "area", "Text")},
                 "tag",
                 "items",
                 50});
    d.push_back({"schedule",
                 "Scheduled messages",
                 "Posts a message again and again, for example a reminder of the rules.",
                 {sw("enabled", "Scheduled messages on", false)},
                 {txt("channel", "channel", "Channel"),
                  txt("every", "duration", "Every", "1d", "30m, 6h, 1d, 1w (at least 5m)"),
                  txt("text", "area", "Message")},
                 "message",
                 "items"});
    d.push_back({"sticky",
                 "Sticky messages",
                 "Keeps one message at the bottom of a channel.",
                 {sw("enabled", "Sticky messages on", false)},
                 {txt("channel", "channel", "Channel"), txt("text", "area", "Message")},
                 "sticky message",
                 "items"});
    d.push_back({"autoclean",
                 "Auto clean-up",
                 "Deletes messages in a channel once they reach a certain age. Pinned messages stay.",
                 {sw("enabled", "Auto clean-up on", false)},
                 {txt("channel", "channel", "Channel"),
                  txt("age", "duration", "Delete messages older than", "1d", "30m, 6h, 1d ... up to 13d")},
                 "channel",
                 "items"});
    d.push_back({"names",
                 "Name filter",
                 "Fixes nicknames that are rude or that jump to the top of the member list.",
                 {sw("enabled", "Name filter on", false),
                  sw("dehoist", "Remove leading symbols", true, "Names like !!!Bob"),
                  txt("words", "area", "Words not allowed in names", "", "commas or new lines"),
                  txt("replace", "text", "Replace a bad name with", "Moderated name")},
                 {},
                 "",
                 ""});
    d.push_back({"watch",
                 "Watchlist",
                 "Copies everything a watched member writes to a channel, and tells you when they join.",
                 {sw("enabled", "Watchlist on", false), txt("channel", "channel", "Copy to")},
                 {txt("user", "user", "User ID"), txt("note", "text", "Why")},
                 "person",
                 "channel",
                 100});
    return d;
}

const std::vector<ModDef>& defs() {
    static const std::vector<ModDef> d = build();
    return d;
}

const ModDef* find(const std::string& id) {
    for (const auto& m : defs())
        if (m.id == id)
            return &m;
    return nullptr;
}

static Json cleanField(const ModField& f, const Json& v) {
    if (f.type == "switch")
        return v.isBool() ? v : f.def;
    if (f.type == "num")
        return mod::clampNum(v, f.def.asInt(), f.lo, f.hi);
    if (f.type == "channel" || f.type == "category")
        return mod::idStr(v);
    if (f.type == "user")
        return v.isStr() ? mod::parseId(v.asStr()) : mod::idStr(v);
    if (startsWith(f.type, "pick:")) {
        for (const auto& o : split(f.type.substr(5), '|'))
            if (v.isStr() && v.asStr() == o)
                return v;
        return f.def;
    }
    if (f.type == "duration") {
        std::string t = v.isStr() ? trim(v.asStr()) : "";
        return mod::parseDuration(t, 'h') > 0 ? Json(t) : f.def;
    }
    if (!v.isStr())
        return f.def;
    std::string t = f.type == "area" ? clip(v.asStr(), 1900) : clip(trim(v.asStr()), 200);
    return trim(t).empty() ? f.def : Json(t);
}

Json normalize(const std::string& id, const Json& raw) {
    const ModDef* m = find(id);
    Json out = Json::object();
    if (!m)
        return out;
    for (const auto& f : m->fields)
        out[f.key] = cleanField(f, raw[f.key]);
    if (!m->item.empty()) {
        Json items = Json::array();
        for (const Json& x : raw["items"].arr()) {
            if (!x.isObj() || items.size() >= m->maxItems)
                continue;
            Json it = Json::object();
            for (const auto& f : m->item)
                it[f.key] = cleanField(f, x[f.key]);
            items.push(it);
        }
        out["items"] = items;
    }
    return out;
}

std::string missing(const std::string& id, const Json& cfg) {
    const ModDef* m = find(id);
    if (!m)
        return "Unknown module.";
    if (!cfg["enabled"].asBool())
        return "";
    if (m->needs == "items" && cfg["items"].size() == 0)
        return m->name + ": add at least one " + m->itemName + " first.";
    if (!m->needs.empty() && m->needs != "items" && cfg[m->needs].asStr().empty())
        for (const auto& f : m->fields)
            if (f.key == m->needs)
                return m->name + ": fill in \xE2\x80\x9C" + f.label + "\xE2\x80\x9D first.";
    for (size_t i = 0; i < cfg["items"].size(); i++)
        for (const auto& f : m->item) {
            // these two may stay empty
            if (f.key == "label" || f.key == "note")
                continue;
            if (trim(cfg["items"].at(i)[f.key].asStr()).empty())
                return m->name + ": entry " + std::to_string(i + 1) + " still needs \xE2\x80\x9C" + f.label +
                       "\xE2\x80\x9D.";
        }
    return "";
}

bool riskyRole(uint64_t p) {
    const uint64_t bad = P::ADMINISTRATOR | P::MANAGE_GUILD | P::MANAGE_ROLES | P::MANAGE_CHANNELS |
                         P::KICK_MEMBERS | P::BAN_MEMBERS | P::MANAGE_MESSAGES | P::MODERATE_MEMBERS |
                         P::MENTION_EVERYONE | P::MANAGE_WEBHOOKS | P::MANAGE_NICKNAMES | P::MUTE_MEMBERS |
                         P::DEAFEN_MEMBERS | P::MOVE_MEMBERS;
    return (p & bad) != 0;
}

std::string snowflakeAt(double sec) {
    double ms = sec * 1000.0 - 1420070400000.0;
    return ms <= 0 ? "0" : std::to_string((unsigned long long)ms << 22);
}

std::string dehoist(const std::string& n) {
    size_t i = 0;
    // only what sorts before digits and letters: clan tags like [ABC] and names like _bob stay
    while (i < n.size() && (unsigned char)n[i] < '0')
        i++;
    return trim(n.substr(i));
}

// namespace modules
}  // namespace modules

// namespace vg
}  // namespace vg
