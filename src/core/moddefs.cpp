// moddefs.cpp - the one description of every optional module: its settings, their defaults and limits. To add
// a setting, add a line here - the window draws it by itself.
#include <algorithm>
#include <cctype>
#include "modcfg.h"
#include "modules.h"
#include "perms.h"
#include "streamer.h"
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
         "Stops a rogue or hacked admin: too many deletions, bans or kicks and their roles are gone. Then it puts back what they deleted.",
         {sw("enabled", "Anti-nuke on", false,
             "The bot needs 'View Audit Log' and a role above your moderators."),
          num("seconds", "Count over (seconds)", 60, 10, 3600), num("bans", "Bans allowed", 5, 1, 100),
          num("kicks", "Kicks allowed", 5, 1, 100), num("channels", "Channel deletions allowed", 2, 0, 100),
          num("roles", "Role deletions allowed", 2, 0, 100),
          num("webhooks", "New webhooks allowed", 4, 1, 100),
          num("made", "New channels or roles allowed", 10, 1, 100),
          num("edits", "Channel or role changes allowed", 15, 1, 100),
          txt("action", "pick:strip roles|kick|ban|alert only", "When someone goes over", "strip roles"),
          sw("rebuild", "Put back what they deleted", true,
             "Categories, channels, roles and who had them. The bot needs 'Manage Channels' and 'Manage Roles'."),
          num("messages", "Messages to bring back per channel", 100, 0, 1000,
              "Posted again with the name and picture of whoever wrote them (needs 'Manage Webhooks'). 0 = none."),
          sw("files", "Bring pictures and files back too", true,
             "As long as Discord still has them, up to 10 MB."),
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
    d.push_back(
        {"streamer",
         "Streamer Mode",
         "Tells your server when you go live, with a picture and a Watch button, and keeps all your links in one card.",
         {sw("enabled", "Streamer Mode on", false),
          txt("url", "url", "Your stream", "", "twitch.tv/yourname, or YouTube, Kick, TikTok ..."),
          txt("channel", "channel", "Post it in"),
          txt("name", "text", "Your name", "", "as viewers know you"),
          txt("title", "text", "Stream title", "", "What's on today?"),
          txt("game", "text", "Game or topic", "", "may stay empty"),
          txt("text", "area", "Message", "I just went live. Come and hang out!"),
          txt("ping", "role", "Ping this role"),
          sw("everyone", "Ping @everyone instead", false, "The bot needs permission to mention everyone."),
          txt("colour", "pick:automatic|purple|red|green|blue|orange|pink", "Colour", "automatic"),
          txt("image", "url", "Picture link", "", "empty = the live picture from Twitch or YouTube"),
          txt("button", "text", "Button text", "Watch now")},
         {txt("name", "text", "Name", "", "YouTube, Discord, Merch ..."),
          txt("url", "url", "Link", "", "https://...")},
         "link",
         "url|channel",
         25});
    d.push_back(
        {"staff",
         "Staff Levels",
         "Give your staff roles a level. Helpers get the harmless commands, higher levels get kick, ban and the rest.",
         {sw("enabled", "Staff levels on", false,
             "The bot then only takes staff commands from these roles, the owner and Discord administrators."),
          sw("help", "Answer !help", true,
             "Staff who type !help get a button that shows their own commands, only to them.")},
         {txt("role", "role", "Staff role"),
          txt("level", "pick:helper|moderator|senior moderator|admin", "Level", "helper"),
          txt("also", "text", "Also allow", "", "e.g. timeout, purge"),
          txt("never", "text", "Never allow", "", "e.g. say, nick")},
         "staff role",
         "items",
         15});
    d.push_back(
        {"music",
         "Music in Discord",
         "Lets people use /play, /skip, /queue and the other music commands. The player on this page works either way.",
         {sw("enabled", "Music commands on", false),
          txt("choose", "pick:everyone|DJ role|moderators", "Who can add songs", "everyone"),
          txt("control", "pick:everyone|DJ role|moderators", "Who can skip, stop and change the volume",
              "everyone"),
          txt("dj", "role", "DJ role", "", "People with this role can always do everything here."),
          num("leave", "Leave the channel after (minutes)", 5, 0, 1440,
              "When nobody is listening or nothing is playing. 0 = never.")},
         {},
         "",
         ""});
    d.push_back(
        {"levels",
         "Levels",
         "Members collect points by chatting and go up in level. Give them a role for it if you like.",
         {sw("enabled", "Levels on", false), num("points", "Points per message", 20, 1, 100),
          num("wait", "Wait between points (seconds)", 60, 5, 3600),
          sw("announce", "Congratulate people", true),
          txt("channel", "channel", "Post it in", "", "nothing picked = where they are chatting"),
          txt("text", "area", "Message", "Nice one {mention}, you reached level {level}!"),
          txt("ignore", "text", "No points in these channels", "", "channel names, comma separated")},
         {num("level", "From level", 5, 1, 500), txt("role", "role", "Give this role")},
         "reward",
         "",
         30});
    d.push_back(
        {"rooms",
         "Voice Rooms",
         "Whoever joins the lobby gets a voice channel of their own. It disappears when the last one leaves.",
         {sw("enabled", "Voice rooms on", false, "The bot needs 'Manage Channels' and 'Move Members'."),
          txt("lobby", "voice", "Lobby", "", "The new rooms appear in the same category."),
          txt("name", "text", "Name of the rooms", "{user}'s room"),
          num("limit", "People per room (0 = no limit)", 0, 0, 99),
          sw("owner", "They may rename and change their room", true)},
         {},
         "",
         "lobby"});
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
    if (f.type == "channel" || f.type == "voice" || f.type == "category")
        return mod::idStr(v);
    if (f.type == "user")
        return v.isStr() ? mod::parseId(v.asStr()) : mod::idStr(v);
    if (startsWith(f.type, "pick:")) {
        for (const auto& o : split(f.type.substr(5), '|'))
            if (v.isStr() && v.asStr() == o)
                return v;
        return f.def;
    }
    if (f.type == "url") {
        // something that isn't a link is kept as typed, so the window can say what is wrong with it
        std::string t = v.isStr() ? clip(trim(v.asStr()), 500) : "", u = streamer::cleanUrl(t);
        return u.empty() ? t : u;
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
    if (m->needs != "items")
        for (const std::string& need : split(m->needs, '|'))
            for (const auto& f : m->fields)
                if (f.key == need && cfg[need].asStr().empty())
                    return m->name + ": fill in \xE2\x80\x9C" + f.label + "\xE2\x80\x9D first.";
    for (size_t i = 0; i < cfg["items"].size(); i++)
        for (const auto& f : m->item) {
            // these may stay empty
            if (f.key == "label" || f.key == "note" || f.key == "also" || f.key == "never")
                continue;
            if (trim(cfg["items"].at(i)[f.key].text()).empty())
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
    // only what sorts before digits and letters: clan tags like [ABC] and names like _bob stay
    size_t i = 0;
    while (i < n.size() && (unsigned char)n[i] < '0')
        i++;
    return trim(n.substr(i));
}

}  // namespace modules
}  // namespace vg
