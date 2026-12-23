// interactions.cpp - Discord slash commands (/warn, /ban, ...) and the Mod Buttons panel (buttons + pop-up
// forms). Every reply is private (only the person who used it sees it). Punishments go through the same
// Moderator as the panel.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include "bot.h"
#include "staff.h"

namespace vg {
namespace interactions {

enum { T_STRING = 3, T_INTEGER = 4, T_BOOLEAN = 5, T_USER = 6, T_CHANNEL = 7, T_ROLE = 8 };

static Json opt(int type, const char* name, const char* desc, bool required, Json extra = Json()) {
    Json o = jobj({{"type", type}, {"name", name}, {"description", desc}, {"required", required}});
    if (extra.isObj())
        for (const auto& k : extra.keys())
            o[k] = extra[k];
    return o;
}

static Json MEMBER() {
    return opt(T_USER, "member", "Who", true);
}

static Json REASON() {
    return opt(T_STRING, "reason", "Why", false);
}

const std::vector<CommandDef>& commands() {
    static const std::vector<CommandDef> c = {
        {"warn", "Warn a member (saved as a case, DMs them)", jarr({MEMBER(), REASON()}), "moderate_members"},
        {"warnings", "Show a member's warnings", jarr({MEMBER()}), "moderate_members"},
        {"clearwarns", "Forgive all active warnings of a member", jarr({MEMBER()}), "moderate_members"},
        {"note", "Add a private moderator note about a member",
         jarr({MEMBER(), opt(T_STRING, "text", "The note", true)}), "moderate_members"},
        {"notes", "Show the private notes about a member", jarr({MEMBER()}), "moderate_members"},
        {"timeout", "Time a member out for a number of minutes",
         jarr({MEMBER(),
               opt(T_INTEGER, "minutes", "Minutes (max 40320 = 28 days)", true,
                   jobj({{"min_value", 1}, {"max_value", 40320}})),
               REASON()}),
         "moderate_members"},
        {"untimeout", "Remove a member's timeout", jarr({MEMBER()}), "moderate_members"},
        {"kick", "Kick a member", jarr({MEMBER(), REASON()}), "kick_members"},
        {"ban", "Ban a member",
         jarr({MEMBER(), REASON(),
               opt(T_INTEGER, "delete_days", "Delete their messages from the last N days (0-7)", false,
                   jobj({{"min_value", 0}, {"max_value", 7}}))}),
         "ban_members"},
        {"tempban", "Ban a member for a while - they're un-banned automatically",
         jarr({MEMBER(), opt(T_STRING, "duration", "How long, e.g. 30m, 12h, 3d, 1w", true), REASON()}),
         "ban_members"},
        {"softban", "Ban + instantly un-ban: wipes their last day of messages", jarr({MEMBER(), REASON()}),
         "ban_members"},
        {"unban", "Un-ban a user by ID", jarr({opt(T_STRING, "user_id", "The user ID", true), REASON()}),
         "ban_members"},
        {"nick", "Change a member's nickname",
         jarr({MEMBER(),
               opt(T_STRING, "nickname", "New nickname (empty = reset)", false, jobj({{"max_length", 32}}))}),
         "manage_nicknames"},
        {"role", "Give or take a role",
         jarr({MEMBER(), opt(T_ROLE, "role", "The role", true),
               opt(T_BOOLEAN, "give", "True = give it, False = take it away", false)}),
         "manage_roles"},
        {"userinfo", "Account age, join date, roles and moderation history of a member", jarr({MEMBER()}),
         "moderate_members"},
        {"case", "Look up a moderation case by its number",
         jarr({opt(T_INTEGER, "number", "Case number", true, jobj({{"min_value", 1}}))}), "moderate_members"},
        {"purge", "Delete the last N messages in this channel",
         jarr({opt(T_INTEGER, "amount", "How many messages to check (1-500)", true,
                   jobj({{"min_value", 1}, {"max_value", 500}})),
               opt(T_USER, "only_user", "Only delete this person's messages", false),
               opt(T_BOOLEAN, "only_bots", "Only delete bot messages", false)}),
         "manage_messages"},
        {"lock", "Lock this channel (everyone can't send)", Json::array(), "manage_channels"},
        {"unlock", "Unlock this channel", Json::array(), "manage_channels"},
        {"slowmode", "Set slowmode seconds for this channel (0 = off)",
         jarr({opt(T_INTEGER, "seconds", "Seconds (0-21600)", true,
                   jobj({{"min_value", 0}, {"max_value", 21600}}))}),
         "manage_channels"},
        {"lockdown", "Lock EVERY text channel (emergency)", Json::array(), "manage_channels"},
        {"unlockdown", "Lift the lockdown of every text channel", Json::array(), "manage_channels"},
        {"raidmode", "Turn raid mode on or off (new joiners are punished while it's on)",
         jarr({opt(T_BOOLEAN, "enabled", "On or off", true),
               opt(T_INTEGER, "minutes", "How long it stays on (default 10)", false,
                   jobj({{"min_value", 1}, {"max_value", 1440}}))}),
         "manage_guild"},
        {"stats", "Show server + bot stats", Json::array(), "manage_messages"},
        {"automod", "Turn Auto Moderation on or off", jarr({opt(T_BOOLEAN, "enabled", "On or off", true)}),
         "manage_guild"},
        {"reason", "Change the reason of a case",
         jarr({opt(T_INTEGER, "number", "Case number", true, jobj({{"min_value", 1}})),
               opt(T_STRING, "text", "The new reason", true, jobj({{"max_length", 400}}))}),
         "moderate_members"},
        {"watch", "Watch a member: everything they write is copied to your watchlist channel",
         jarr({MEMBER(), REASON()}), "moderate_members"},
        {"unwatch", "Stop watching a member", jarr({MEMBER()}), "moderate_members"},
        {"modstats", "Who on your team did how much",
         jarr({opt(T_INTEGER, "days", "How many days back (default 30)", false,
                   jobj({{"min_value", 1}, {"max_value", 365}}))}),
         "moderate_members"},
        {"snipe", "Show the last deleted message in this channel", Json::array(), "manage_messages"},
        {"say", "Let the bot say something in this channel",
         jarr({opt(T_STRING, "text", "What to say", true, jobj({{"max_length", 1900}}))}), "manage_messages"},
        {"vmute", "Mute a member in voice", jarr({MEMBER()}), "mute_members"},
        {"vunmute", "Unmute a member in voice", jarr({MEMBER()}), "mute_members"},
        {"vdeafen", "Deafen a member in voice", jarr({MEMBER()}), "deafen_members"},
        {"vundeafen", "Undeafen a member in voice", jarr({MEMBER()}), "deafen_members"},
        {"vkick", "Disconnect a member from voice", jarr({MEMBER()}), "move_members"},
        {"vmove", "Move a member to another voice channel",
         jarr({MEMBER(),
               opt(T_CHANNEL, "channel", "Where to", true, jobj({{"channel_types", jarr({2, 13})}}))}),
         "move_members"},
        {"massban", "Ban many people at once by ID (raids)",
         jarr({opt(T_STRING, "ids", "User IDs, separated by spaces (up to 200)", true), REASON()}),
         "manage_guild"},
        {"cleanjoins", "Kick or ban everyone who joined in the last minutes",
         jarr({opt(T_INTEGER, "minutes", "Joined in the last ... minutes", true,
                   jobj({{"min_value", 1}, {"max_value", 1440}})),
               opt(T_STRING, "action", "What to do with them", true,
                   jobj({{"choices", jarr({jobj({{"name", "kick"}, {"value", "kick"}}),
                                           jobj({{"name", "ban"}, {"value", "ban"}})})}})),
               opt(T_INTEGER, "max_age_days", "Only accounts younger than ... days", false,
                   jobj({{"min_value", 1}, {"max_value", 3650}}))}),
         "manage_guild"},
        {"serverinfo", "Facts about this server", Json::array(), nullptr},
        {"report", "Report a member to the moderators",
         jarr({MEMBER(), opt(T_STRING, "reason", "What happened", true, jobj({{"max_length", 900}}))}),
         nullptr},
        {"suggest", "Suggest something for this server",
         jarr({opt(T_STRING, "idea", "Your idea", true, jobj({{"max_length", 1500}}))}), nullptr},
        {"tag", "Post a saved text (rules, links, how-tos)", jarr({opt(T_STRING, "name", "Which one", true)}),
         nullptr},
        {"ticket", "Close this ticket, or add someone to it",
         jarr({opt(T_STRING, "action", "close or add", true,
                   jobj({{"choices", jarr({jobj({{"name", "close"}, {"value", "close"}}),
                                           jobj({{"name", "add"}, {"value", "add"}})})}})),
               opt(T_USER, "member", "Who to add", false)}),
         nullptr},
        {"live", "Tell the server that the stream is on",
         jarr({opt(T_STRING, "title", "Stream title (empty = the saved one)", false,
                   jobj({{"max_length", 200}})),
               opt(T_STRING, "game", "Game or topic (empty = the saved one)", false,
                   jobj({{"max_length", 200}}))}),
         "manage_guild"},
        {"offline", "The stream is over: update the live post", Json::array(), "manage_guild"},
        {"links", "Show the streamer's links", Json::array(), nullptr},
        {"play", "Play a song or a radio station in your voice channel",
         jarr({opt(T_STRING, "song", "Start typing and pick one", true,
                   jobj({{"autocomplete", true}, {"max_length", 200}}))}),
         nullptr},
        {"skip", "Skip this song", Json::array(), nullptr},
        {"stop", "Stop the music and empty the queue", Json::array(), nullptr},
        {"pause", "Pause the music", Json::array(), nullptr},
        {"resume", "Go on playing", Json::array(), nullptr},
        {"queue", "What is playing, and what comes next", Json::array(), nullptr},
        {"volume", "How loud the music is",
         jarr({opt(T_INTEGER, "percent", "0 to 200, 100 is the original", true,
                   jobj({{"min_value", 0}, {"max_value", 200}}))}),
         nullptr},
        {"loop", "Repeat the song or the whole queue",
         jarr({opt(T_STRING, "what", "What to repeat", true,
                   jobj({{"choices", jarr({jobj({{"name", "nothing"}, {"value", "off"}}),
                                           jobj({{"name", "this song"}, {"value", "song"}}),
                                           jobj({{"name", "the queue"}, {"value", "queue"}})})}}))}),
         nullptr},
        {"shuffle", "Mix the queue", Json::array(), nullptr},
        {"leave", "Send the bot out of the voice channel", Json::array(), nullptr},
        {"rank", "Your level, or somebody else's", jarr({opt(T_USER, "member", "Who", false)}), nullptr},
        {"leaderboard", "The most active members", Json::array(), nullptr},
        {"giveaway", "Start a giveaway in this channel",
         jarr({opt(T_STRING, "prize", "What can people win?", true, jobj({{"max_length", 200}})),
               opt(T_STRING, "duration", "How long, e.g. 30m, 12h, 3d, 1w", true),
               opt(T_INTEGER, "winners", "How many winners (default 1)", false,
                   jobj({{"min_value", 1}, {"max_value", 20}})),
               opt(T_ROLE, "role", "Only for people with this role", false)}),
         "manage_guild"},
        {"giveaway-end", "End the giveaway in this channel now",
         jarr({opt(T_STRING, "message_id", "Which one (empty = the newest here)", false)}), "manage_guild"},
        {"giveaway-reroll", "Draw another winner",
         jarr({opt(T_STRING, "message_id", "Which one (empty = the newest here)", false)}), "manage_guild"},
        {"poll", "Start a poll in this channel",
         jarr({opt(T_STRING, "question", "The question", true, jobj({{"max_length", 300}})),
               opt(T_STRING, "answers", "2 to 10 answers, with commas between them", true,
                   jobj({{"max_length", 600}})),
               opt(T_INTEGER, "hours", "How long it runs (default 24)", false,
                   jobj({{"min_value", 1}, {"max_value", 768}})),
               opt(T_BOOLEAN, "many", "People can pick more than one answer", false)}),
         "manage_messages"},
        {"rebuild", "Put back channels and roles that were deleted (after a grief)", Json::array(),
         "manage_guild"},
        {"help", "Show the commands you can use", Json::array(), nullptr},
    };
    return c;
}

Json definitions() {
    Json out = Json::array();
    for (const auto& c : commands())
        out.push(jobj({{"name", c.name},
                       {"description", c.description},
                       {"options", c.options},
                       {"dm_permission", false}}));
    // right-click a message / a person -> Apps
    out.push(jobj({{"name", "Report message"}, {"type", 3}, {"dm_permission", false}}));
    out.push(jobj({{"name", "User info"}, {"type", 2}, {"dm_permission", false}}));
    return out;
}

static uint64_t permBit(const std::string& p) {
    static const std::map<std::string, uint64_t> bits = {
        {"moderate_members", P::MODERATE_MEMBERS}, {"kick_members", P::KICK_MEMBERS},
        {"ban_members", P::BAN_MEMBERS},           {"manage_messages", P::MANAGE_MESSAGES},
        {"manage_nicknames", P::MANAGE_NICKNAMES}, {"manage_channels", P::MANAGE_CHANNELS},
        {"manage_guild", P::MANAGE_GUILD},         {"manage_roles", P::MANAGE_ROLES},
        {"mute_members", P::MUTE_MEMBERS},         {"deafen_members", P::DEAFEN_MEMBERS},
        {"move_members", P::MOVE_MEMBERS}};
    auto i = bits.find(p);
    return i == bits.end() ? 0 : i->second;
}

// Shared helpers
bool allowed(Engine& e, const Json& it, const std::string& perm) {
    if (perm.empty())
        return true;
    const Json& m = it["member"];
    if (!m.isObj())
        return false;
    if (hasPerm(m["permissions"], permBit(perm)))
        return true;
    // kicking and banning always need the real Discord permission
    if (perm == "moderate_members" || perm == "manage_messages" || perm == "manage_nicknames") {
        std::set<std::string> names;
        for (auto& r : split(e.store.getGs(it["guild_id"].text(), "buttons")["roles"].asStr(), ',')) {
            std::string n = lower(trim(r));
            if (!n.empty())
                names.insert(n);
        }
        if (!names.empty())
            for (const auto& rid : m["roles"].arr()) {
                Json r = e.cache.role(it["guild_id"].text(), rid.text());
                if (names.count(rid.text()) || (r.isObj() && names.count(lower(r["name"].asStr()))))
                    return true;
            }
    }
    return false;
}

struct Ctx {
    Engine& e;
    Json it;
    bool deferred = false;
};

static void reply(Ctx& c, const std::string& content, const Json& extra = Json()) {
    Json body = jobj({{"flags", 64}, {"allowed_mentions", jobj({{"parse", Json::array()}})}});
    if (!content.empty())
        body["content"] = content;
    if (extra.isObj())
        for (const auto& k : extra.keys())
            body[k] = extra[k];
    try {
        if (c.deferred) {
            std::string app = c.e.cache.appId();
            if (app.empty())
                app = c.it["application_id"].text();
            c.e.rest.editReply(app, c.it["token"].asStr(), body);
        } else {
            c.e.rest.respond(c.it["id"].text(), c.it["token"].asStr(), jobj({{"type", 4}, {"data", body}}));
            c.deferred = true;
        }
    } catch (const std::exception& ex) {
        c.e.log("warn", std::string("Couldn't answer a Discord command: ") + ex.what());
    }
}

static void defer(Ctx& c) {
    try {
        c.e.rest.respond(c.it["id"].text(), c.it["token"].asStr(),
                         jobj({{"type", 5}, {"data", jobj({{"flags", 64}})}}));
        c.deferred = true;
    } catch (const std::exception& ex) {
        c.e.log("warn", std::string("Couldn't answer a Discord command: ") + ex.what());
    }
}

static std::string oops(const std::exception& e) {
    if (dynamic_cast<const UserError*>(&e) || dynamic_cast<const ApiError*>(&e))
        return std::string("\xE2\x9D\x8C ") + e.what();
    return "\xE2\x9D\x8C Something went wrong - check the Vanguard log.";
}

/// commands that only read what is already in memory answer at once; everything else says "thinking..."
/// first, because Discord gives up after 3 seconds
static bool isQuick(const std::string& n) {
    for (const char* q :
         {"help",       "case",  "stats",   "automod", "tag",  "snipe",      "modstats", "reason",
          "serverinfo", "links", "play",    "skip",    "stop", "pause",      "resume",   "queue",
          "volume",     "loop",  "shuffle", "leave",   "rank", "leaderboard"})
        if (n == q)
            return true;
    return false;
}

static const char* OK = "\xE2\x9C\x85 ";

static std::string who(const Json& it) {
    return it["member"]["user"]["username"].asStr();
}

static Json infoEmbed(Engine& e, const std::string& gid, const std::string& uid) {
    Json i = e.mod.userInfo(gid, uid);
    std::string hist;
    for (size_t k = 0; k < i["history"].keys().size(); k++)
        hist += (hist.empty() ? "" : ", ") + std::to_string(i["history"].values()[k].asInt()) + "\xC3\x97 " +
                i["history"].keys()[k];
    std::vector<std::string> rn;
    for (auto& r : i["roles"].arr())
        rn.push_back(r.asStr());
    return jobj(
        {{"embeds",
          jarr({jobj({{"title", i["name"].asStr()},
                      {"color", 0x8C3CFF},
                      {"fields",
                       jarr({jobj({{"name", "ID"}, {"value", "`" + i["id"].text() + "`"}, {"inline", true}}),
                             jobj({{"name", "Account created"},
                                   {"value", i["created"].asStr() + " (" +
                                                 std::to_string(i["age_days"].asInt()) + " days ago)"},
                                   {"inline", true}}),
                             jobj({{"name", "Joined server"},
                                   {"value", i["joined"].isStr() ? i["joined"].asStr() : "\xE2\x80\x94"},
                                   {"inline", true}}),
                             jobj({{"name", "Roles"},
                                   {"value", mod::shortText(rn.empty() ? "none" : join(rn, ", "), 500)}}),
                             jobj({{"name", "Timed out until"},
                                   {"value", i["timeout"].isStr() ? i["timeout"].asStr() : "no"},
                                   {"inline", true}}),
                             jobj({{"name", "History"}, {"value", hist.empty() ? "clean record" : hist}}),
                             jobj({{"name", "Active warnings"},
                                   {"value", std::to_string(i["active_warns"].asInt())},
                                   {"inline", true}})})}})})}});
}

/// every command this person may use, with what it does
static Json helpCard(Engine& e, const Json& it) {
    static const std::pair<const char*, std::vector<const char*>> groups[] = {
        {"Members",
         {"warn", "warnings", "clearwarns", "note", "notes", "timeout", "untimeout", "kick", "ban", "tempban",
          "softban", "unban", "nick", "role", "userinfo", "watch", "unwatch"}},
        {"Cases", {"case", "reason", "modstats"}},
        {"Voice", {"vmute", "vunmute", "vdeafen", "vundeafen", "vkick", "vmove"}},
        {"Channels", {"purge", "lock", "unlock", "slowmode", "snipe", "say"}},
        {"Emergency", {"lockdown", "unlockdown", "raidmode", "massban", "cleanjoins", "automod", "rebuild"}},
        {"Streaming", {"live", "offline"}},
        {"Fun", {"giveaway", "giveaway-end", "giveaway-reroll", "poll", "rank", "leaderboard"}},
        {"Music", {"play", "queue", "skip", "pause", "resume", "stop", "volume", "loop", "shuffle", "leave"}},
        {"Everyone", {"report", "suggest", "tag", "links", "ticket", "serverinfo", "stats", "help"}}};
    std::string t, gid = it["guild_id"].text();
    for (const auto& g : groups) {
        std::string l;
        if (std::string(g.first) == "Music" && !e.modules.on(gid, "music"))
            continue;
        for (const char* n : g.second) {
            if (premium::needsCommand(n) && !e.premium())
                continue;
            for (const auto& d : commands())
                if (std::string(d.name) == n && staff::mayUse(e, it, n, d.perm ? d.perm : ""))
                    l += "`/" + std::string(n) + "` " + d.description + "\n";
        }
        if (!l.empty())
            t += "**" + std::string(g.first) + "**\n" + l + "\n";
    }
    t += "Right-click a message or a person \xE2\x86\x92 Apps for *Report message* and *User info*.";
    Json card =
        jobj({{"title", "Commands you can use"}, {"color", 0x8C3CFF}, {"description", clip(t, 4096)}});
    int level = staff::level(e, gid, it["member"]);
    if (e.modules.on(gid, "staff") && level != staff::NOBODY)
        card["footer"] = jobj({{"text", std::string("Your staff level: ") + staff::nameOf(level)}});
    return jobj({{"embeds", jarr({card})}});
}

Json statsEmbed(Engine& e, const std::string& gid) {
    std::string name, owner;
    long long members = 0;
    size_t nc = 0, nr = 0;
    bool have = e.cache.guildBasics(gid, name, owner, members, nc, nr);
    bool am = e.automod.settings(gid)["enabled"].asBool();
    long long up = (long long)(nowSec() - e.startedAt);
    long long ping = e.gatewayLatency();
    return jobj(
        {{"title", "\xF0\x9F\x93\x8A " + (have ? name : gid)},
         {"color", 0x23A55A},
         {"fields",
          jarr(
              {jobj({{"name", "Members"}, {"value", have ? std::to_string(members) : "?"}, {"inline", true}}),
               jobj({{"name", "Channels"}, {"value", have ? std::to_string(nc) : "?"}, {"inline", true}}),
               jobj({{"name", "Roles"}, {"value", have ? std::to_string(nr) : "?"}, {"inline", true}}),
               jobj({{"name", "Bot ping"},
                     {"value", ping ? std::to_string(ping) + " ms" : "\xE2\x80\x94"},
                     {"inline", true}}),
               jobj({{"name", "Bot uptime"},
                     {"value", std::to_string(up / 3600) + "h " + std::to_string((up % 3600) / 60) + "m"},
                     {"inline", true}}),
               jobj({{"name", "Auto Moderation"},
                     {"value", am ? "ON \xF0\x9F\x9F\xA2" : "OFF \xE2\x9A\xAB"},
                     {"inline", true}}),
               jobj({{"name", "Raid mode"},
                     {"value", e.raid.active(gid) ? "ON \xF0\x9F\x9A\xA8" : "off"},
                     {"inline", true}})})},
         {"footer", jobj({{"text", "Vanguard"}})}});
}

// the music commands and what the player calls them
static const std::pair<const char*, const char*> kMusic[] = {
    {"play", "song"},      {"skip", ""},     {"stop", ""},    {"pause", ""}, {"resume", ""},
    {"volume", "percent"}, {"loop", "what"}, {"shuffle", ""}, {"leave", ""}};

static Json rankCard(Engine& e, const std::string& gid, const std::string& uid) {
    e.needPremium("levels");
    if (!e.modules.on(gid, "levels"))
        throw UserError("Levels are not switched on in this server.");
    Json r = e.community.rank(gid, uid);
    if (!r.isObj())
        throw UserError("<@" + uid + "> has no points yet.");
    long long into = r["into"].asInt(), need = std::max(1LL, r["need"].asInt());
    std::string bar;
    for (int i = 0; i < 12; i++)
        bar += i < into * 12 / need ? "\xE2\x96\xB0" : "\xE2\x96\xB1";
    return jobj(
        {{"embeds", jarr({jobj({{"title", r["name"].asStr()},
                                {"color", 0x8C3CFF},
                                {"description", "**Level " + r["level"].text() + "** \xC2\xB7 number " +
                                                    r["rank"].text() + " in this server\n" + bar + " " +
                                                    commas(into) + " / " + commas(need)}})})}});
}

static Json leaderboardCard(Engine& e, const std::string& gid) {
    e.needPremium("levels");
    if (!e.modules.on(gid, "levels"))
        throw UserError("Levels are not switched on in this server.");
    std::string t;
    const Json rows = e.community.leaderboard(gid, 15);
    for (const Json& r : rows.arr())
        t += "**" + r["rank"].text() + ".** <@" + r["id"].asStr() + "> \xC2\xB7 level " + r["level"].text() +
             " (" + commas(r["xp"].asInt()) + " points)\n";
    return jobj({{"embeds", jarr({jobj({{"title", "Most active members"},
                                        {"color", 0x8C3CFF},
                                        {"description", t.empty() ? "Nobody has any points yet." : t}})})}});
}

static Act baseAct(Ctx& c) {
    Act a;
    a.gid = c.it["guild_id"].text();
    a.by = who(c.it);
    a.source = "slash";
    a.actor = c.it["member"];
    return a;
}

// Slash commands
static void runCommand(Ctx& c) {
    Engine& e = c.e;
    const Json& it = c.it;
    std::string name = it["data"]["name"].asStr();
    const CommandDef* def = nullptr;
    for (const auto& d : commands())
        if (name == d.name)
            def = &d;
    if (!def) {
        reply(c, "\xE2\x9D\x8C I do not know that command (it may be from an older version).");
        return;
    }
    if (it["guild_id"].isNull() || !it["member"].isObj()) {
        reply(c, "\xE2\x9D\x8C Use this in a server.");
        return;
    }
    if (!staff::mayUse(e, it, name, def->perm ? def->perm : "")) {
        reply(c, "\xE2\x9B\x94 You don't have permission to use this command.");
        return;
    }
    std::map<std::string, Json> v;
    for (const auto& o : it["data"]["options"].arr())
        v[o["name"].asStr()] = o["value"];
    auto S = [&](const char* k) {
        auto i = v.find(k);
        return i == v.end() ? std::string() : i->second.text();
    };
    auto N = [&](const char* k, long long d = 0) {
        auto i = v.find(k);
        return i == v.end() ? d : i->second.asInt(d);
    };
    auto B = [&](const char* k, bool d) {
        auto i = v.find(k);
        return i == v.end() ? d : i->second.asBool(d);
    };
    std::string gid = it["guild_id"].text(), by = who(it);
    Moderator& M = e.mod;
    try {
        if (!isQuick(name) && name != "say") {
            defer(c);
            e.ensureGuild(gid);
        }
        Act a = baseAct(c);
        a.uid = S("member");
        a.reason = S("reason");
        auto done = [&](const Json& r) {
            reply(c, std::string(OK) + r["text"].asStr());
        };
        if (name == "warn")
            done(M.warn(a));
        else if (name == "clearwarns")
            done(M.clearWarns(gid, S("member"), by));
        else if (name == "note") {
            Resolved r = M.resolve(gid, S("member"));
            done(M.addNote(gid, r.user["id"].text(), Moderator::name(r.user), S("text"), by));
        } else if (name == "warnings") {
            Resolved r = M.resolve(gid, S("member"));
            CaseQuery q;
            q.userId = r.user["id"].text();
            q.action = "warn";
            q.limit = 15;
            auto rows = e.store.listCases(gid, q);
            if (rows.empty())
                reply(c, Moderator::name(r.user) + " has no warnings.");
            else {
                std::string t = "**Warnings for " + Moderator::name(r.user) + "** (" +
                                std::to_string(e.store.countActiveWarns(gid, q.userId)) + " active)\n";
                for (auto& w : rows) {
                    bool act = w["active"].asInt() == 1;
                    t += "#" + w["case_no"].text() + " " + (act ? "" : "~~") +
                         mod::shortText(w["reason"].asStr().empty() ? "no reason" : w["reason"].asStr(), 90) +
                         (act ? "" : "~~") + " \xE2\x80\x94 " + w["moderator"].asStr() + "\n";
                }
                reply(c, trim(t));
            }
        } else if (name == "notes") {
            Resolved r = M.resolve(gid, S("member"));
            auto rows = e.store.listNotes(gid, r.user["id"].text());
            if (rows.empty())
                reply(c, "No notes about " + Moderator::name(r.user) + ".");
            else {
                std::string t = "**Notes about " + Moderator::name(r.user) + "**\n";
                for (size_t i = 0; i < rows.size() && i < 10; i++)
                    t += "\xE2\x80\xA2 " + mod::shortText(rows[i]["note"].asStr(), 150) + " \xE2\x80\x94 " +
                         rows[i]["author"].asStr() + "\n";
                reply(c, trim(t));
            }
        } else if (name == "timeout") {
            a.seconds = N("minutes") * 60;
            done(M.timeout(a));
        } else if (name == "untimeout")
            done(M.untimeout(a));
        else if (name == "kick")
            done(M.kick(a));
        else if (name == "ban") {
            a.deleteDays = (int)N("delete_days");
            done(M.ban(a));
        } else if (name == "tempban") {
            long long sec = mod::parseDuration(S("duration"), 'h');
            if (!sec)
                throw UserError("Write the time like 30m, 12h, 3d or 1w.");
            a.seconds = sec;
            done(M.tempban(a));
        } else if (name == "softban")
            done(M.softban(a));
        else if (name == "unban") {
            a.uid = mod::parseId(S("user_id"));
            done(M.unban(a));
        } else if (name == "nick")
            done(M.nick(a, S("nickname")));
        else if (name == "role")
            done(M.role(a, S("role"), B("give", true)));
        else if (name == "userinfo") {
            reply(c, "", infoEmbed(e, gid, S("member")));
        } else if (name == "case") {
            Json cs = e.store.getCase(gid, N("number"));
            if (!cs.isObj())
                throw UserError("There is no case #" + std::to_string(N("number")) + ".");
            Json fields = jarr(
                {jobj({{"name", "User"},
                       {"value", cs["user_name"].asStr() + " (`" + cs["user_id"].text() + "`)"},
                       {"inline", true}}),
                 jobj({{"name", "Moderator"},
                       {"value", cs["moderator"].asStr().empty() ? "\xE2\x80\x94" : cs["moderator"].asStr()},
                       {"inline", true}}),
                 jobj({{"name", "When"}, {"value", cs["ts"].asStr()}, {"inline", true}})});
            if (cs["expires"].isStr())
                fields.push(jobj({{"name", "Until"}, {"value", cs["expires"].asStr()}, {"inline", true}}));
            fields.push(jobj({{"name", "Status"},
                              {"value", cs["active"].asInt() ? "active" : "revoked / finished"},
                              {"inline", true}}));
            fields.push(jobj(
                {{"name", "Reason"},
                 {"value",
                  mod::shortText(cs["reason"].asStr().empty() ? "No reason given" : cs["reason"].asStr())}}));
            reply(c, "",
                  jobj({{"embeds", jarr({jobj({{"title", "Case #" + cs["case_no"].text() + " \xC2\xB7 " +
                                                             upper(cs["action"].asStr())},
                                               {"color", mod::actionColor(cs["action"].asStr())},
                                               {"fields", fields}})})}}));
        } else if (name == "purge") {
            Moderator::PurgeArgs p;
            p.gid = gid;
            p.channelId = it["channel_id"].text();
            p.limit = (int)N("amount");
            p.by = by;
            if (!S("only_user").empty()) {
                p.mode = "from a user";
                p.userId = S("only_user");
            } else if (B("only_bots", false))
                p.mode = "bots only";
            done(M.purge(p));
        } else if (name == "lock" || name == "unlock")
            done(M.lockChannel(gid, it["channel_id"].text(), name == "lock", by));
        else if (name == "slowmode")
            done(M.slowmode(gid, it["channel_id"].text(), N("seconds"), by));
        else if (name == "lockdown" || name == "unlockdown")
            done(M.lockdown(gid, name == "lockdown", by));
        else if (name == "raidmode")
            done(B("enabled", false) ? e.raid.start(gid, N("minutes", 10), "started by " + by, false, by)
                                     : e.raid.end(gid, "switched off by " + by, by));
        else if (name == "stats")
            reply(c, "", jobj({{"embeds", jarr({statsEmbed(e, gid)})}}));
        else if (name == "automod") {
            Json s = automodNormalize(e.store.getGs(gid, "automod"));
            s["enabled"] = B("enabled", false);
            e.store.setGs(gid, "automod", s);
            e.emit("automod_changed", jobj({{"guild_id", gid}, {"enabled", s["enabled"]}}));
            e.logAction(by, gid, std::string("AUTOMOD turned ") + (s["enabled"].asBool() ? "ON" : "OFF"));
            reply(c, std::string("\xF0\x9F\xA4\x96 Auto Moderation is now **") +
                         (s["enabled"].asBool() ? "ON \xF0\x9F\x9F\xA2" : "OFF \xE2\x9A\xAB") + "**");
        } else if (name == "help")
            reply(c, "", helpCard(e, it));
        else if (name == "reason") {
            long long no = N("number");
            if (!e.store.getCase(gid, no).isObj())
                throw UserError("There is no case #" + std::to_string(no) + ".");
            e.store.setCaseReason(gid, no, clip(S("text"), 1000));
            e.logAction(by, gid, "CASE #" + std::to_string(no) + " reason edited");
            reply(c, std::string(OK) + "Case #" + std::to_string(no) + " has a new reason.");
        } else if (name == "watch" || name == "unwatch")
            reply(c, std::string(OK) + e.modules.watch(gid, S("member"), S("reason"), name == "watch", by));
        else if (name == "modstats") {
            Json s = e.modules.insights(gid, N("days", 30));
            std::string t =
                "**Last " + std::to_string(N("days", 30)) + " days: " + s["total"].text() + " actions**\n";
            for (size_t i = 0; i < s["mods"].size() && i < 15; i++) {
                const Json& m = s["mods"].at(i);
                t += "**" + clip(m["name"].asStr(), 60) + "** " + m["total"].text() + " (" +
                     m["warn"].text() + " warns, " + m["timeout"].text() + " timeouts, " + m["kick"].text() +
                     " kicks, " + m["ban"].text() + " bans)\n";
            }
            reply(c, clip(trim(t), 1950));
        } else if (name == "snipe") {
            Json m = e.modules.snipe(gid, it["channel_id"].text());
            if (!m.isObj())
                throw UserError(
                    "No deleted message is remembered in this channel (it must be saved in the archive, and deleted while the bot was online).");
            reply(c, "**" + m["author"].asStr() + "** (" + m["ts"].asStr().substr(0, 16) + ")\n" +
                         (m["content"].asStr().empty() ? "(no text)" : clip(m["content"].asStr(), 1800)));
        } else if (name == "say") {
            defer(c);
            e.rest.send(
                it["channel_id"].text(),
                jobj({{"content", S("text")}, {"allowed_mentions", jobj({{"parse", jarr({"users"})}})}}));
            e.logAction(by, gid, "SAY: " + clip(S("text"), 100));
            reply(c, std::string(OK) + "Sent.");
        } else if (name == "vmute" || name == "vunmute" || name == "vdeafen" || name == "vundeafen" ||
                   name == "vkick" || name == "vmove")
            done(e.modules.voice(gid, S("member"), name == "vkick" ? "disconnect" : name.substr(1),
                                 S("channel"), by, it["member"]));
        else if (name == "massban")
            done(e.modules.massBan(gid, S("ids"), S("reason"), 1, by, it["member"]));
        else if (name == "cleanjoins")
            done(e.modules.cleanJoins(gid, N("minutes", 10), N("max_age_days"), S("action"), "", by));
        else if (name == "serverinfo") {
            std::string sn, owner;
            long long members = 0;
            size_t nc = 0, nr = 0;
            if (!e.cache.guildBasics(gid, sn, owner, members, nc, nr))
                throw UserError("I'm still loading this server - try again in a moment.");
            reply(
                c, "",
                jobj({{"embeds",
                       jarr({jobj(
                           {{"title", sn},
                            {"color", 0x8C3CFF},
                            {"fields",
                             jarr({jobj({{"name", "Owner"}, {"value", "<@" + owner + ">"}, {"inline", true}}),
                                   jobj({{"name", "Members"},
                                         {"value", std::to_string(members)},
                                         {"inline", true}}),
                                   jobj({{"name", "Channels"},
                                         {"value", std::to_string(nc)},
                                         {"inline", true}}),
                                   jobj({{"name", "Roles"}, {"value", std::to_string(nr)}, {"inline", true}}),
                                   jobj({{"name", "Created"},
                                         {"value", isoUtc(mod::createdAt(gid)).substr(0, 10)},
                                         {"inline", true}})})}})})}}));
        } else if (name == "report") {
            Resolved r = M.resolve(gid, S("member"));
            reply(c, std::string(OK) +
                         e.modules.report(gid, it["member"], r.user, S("reason"), it["channel_id"].text()));
        } else if (name == "suggest")
            reply(c, std::string(OK) + e.modules.suggest(gid, it["member"], S("idea")));
        // the one answer everybody should see
        else if (name == "tag")
            reply(c, e.modules.tag(gid, S("name")), jobj({{"flags", 0}}));
        else if (name == "queue") {
            e.needPremium("music");
            if (!e.modules.on(gid, "music"))
                throw UserError("Music is not switched on in this server.");
            Json post = e.music.card(gid);
            post["flags"] = 0;
            reply(c, "", post);
        } else if (name == "rank") {
            Json post =
                rankCard(e, gid, S("member").empty() ? it["member"]["user"]["id"].text() : S("member"));
            post["flags"] = 0;
            reply(c, "", post);
        } else if (name == "leaderboard") {
            Json post = leaderboardCard(e, gid);
            post["flags"] = 0;
            reply(c, "", post);
        } else if (name == "giveaway") {
            long long sec = mod::parseDuration(S("duration"), 'h');
            reply(c, OK + e.community.startGiveaway(gid, it["channel_id"].text(), S("prize"), sec,
                                                    N("winners", 1), S("role"), by));
        } else if (name == "giveaway-end")
            reply(c, OK + e.community.endGiveaway(gid, it["channel_id"].text(), S("message_id"), by));
        else if (name == "giveaway-reroll")
            reply(c, OK + e.community.reroll(gid, it["channel_id"].text(), S("message_id"), by));
        else if (name == "poll")
            reply(c, OK + e.community.poll(gid, it["channel_id"].text(), S("question"), S("answers"),
                                           N("hours", 24), B("many", false), by));
        else if (name == "rebuild")
            done(e.guard.rebuild(gid, Json(), by));
        else if (name == "live")
            done(e.modules.goLive(gid, S("title"), S("game"), by));
        else if (name == "offline")
            done(e.modules.endLive(gid, by));
        else if (name == "links") {
            Json post = e.modules.streamLinks(gid);
            post["flags"] = 0;
            reply(c, "", post);
        } else if (name == "ticket") {
            if (S("action") == "add") {
                if (S("member").empty())
                    throw UserError("Pick who to add.");
                reply(c, std::string(OK) +
                             e.modules.ticketAdd(gid, it["channel_id"].text(), S("member"), it["member"]));
            }
            // the channel - and with it this answer - is gone now
            else
                e.modules.closeTicket(gid, it["channel_id"].text(), by, it["member"]);
        } else {
            for (const auto& m : kMusic)
                if (name == m.first) {
                    std::string said =
                        e.music.command(gid, it["member"], name, *m.second ? v[m.second] : Json());
                    // everybody in the channel hears it, so everybody may know who it was
                    reply(c, "\xF0\x9F\x8E\xB5 " + said, jobj({{"flags", 0}}));
                    return;
                }
            reply(c, "\xE2\x9D\x8C Not available.");
        }
    } catch (const Cancelled&) {
        throw;
    } catch (const std::exception& ex) {
        if (!dynamic_cast<const UserError*>(&ex) && !dynamic_cast<const ApiError*>(&ex))
            e.log("error", "/" + name + " failed: " + ex.what());
        reply(c, oops(ex));
    }
}

// Mod Buttons panel
struct Btn {
    const char* id;
    const char* label;
    const char* emoji;
    int style;
    const char* perm;
};

static const std::vector<std::vector<Btn>>& buttons() {
    static const std::vector<std::vector<Btn>> b = {
        {{"timeout", "Timeout", "\xE2\x8F\xB1", 2, "moderate_members"},
         {"untimeout", "Untimeout", "\xE2\x9C\x85", 2, "moderate_members"},
         {"kick", "Kick", "\xF0\x9F\x91\xA2", 4, "kick_members"},
         {"ban", "Ban", "\xF0\x9F\x94\xA8", 4, "ban_members"}},
        {{"lock", "Lock", "\xF0\x9F\x94\x92", 2, "manage_channels"},
         {"unlock", "Unlock", "\xF0\x9F\x94\x93", 2, "manage_channels"},
         {"slowmode", "Slowmode", "\xF0\x9F\x90\xA2", 2, "manage_channels"},
         {"purge", "Purge", "\xF0\x9F\xA7\xB9", 2, "manage_messages"}},
        {{"automod", "Auto Moderation ON/OFF", "\xF0\x9F\xA4\x96", 1, "manage_guild"},
         {"stats", "Stats", "\xF0\x9F\x93\x8A", 3, "manage_messages"}}};
    return b;
}

static const Btn* btnById(const std::string& id) {
    for (auto& row : buttons())
        for (auto& b : row)
            if (id == b.id)
                return &b;
    return nullptr;
}

Json panelMessage() {
    Json rows = Json::array();
    for (auto& row : buttons()) {
        Json comps = Json::array();
        for (auto& b : row)
            comps.push(jobj({{"type", 2},
                             {"style", b.style},
                             {"label", b.label},
                             {"emoji", jobj({{"name", b.emoji}})},
                             {"custom_id", std::string("sh_panel:") + b.id}}));
        rows.push(jobj({{"type", 1}, {"components", comps}}));
    }
    return jobj(
        {{"embeds",
          jarr({jobj(
              {{"title", "\xF0\x9F\x9B\xA1 Moderation Panel"},
               {"color", 0x5865F2},
               {"description",
                "Staff only. Click a button to moderate this server.\nReplies are **only visible to you**."},
               {"fields",
                jarr(
                    {jobj(
                         {{"name", "Members"},
                          {"value",
                           "\xE2\x8F\xB1 Timeout \xC2\xB7 \xF0\x9F\x91\xA2 Kick \xC2\xB7 \xF0\x9F\x94\xA8 Ban \xC2\xB7 \xE2\x9C\x85 Untimeout"}}),
                     jobj(
                         {{"name", "Channels"},
                          {"value",
                           "\xF0\x9F\x94\x92 Lock \xC2\xB7 \xF0\x9F\x94\x93 Unlock \xC2\xB7 \xF0\x9F\x90\xA2 Slowmode \xC2\xB7 \xF0\x9F\xA7\xB9 Purge"}}),
                     jobj({{"name", "Bot"},
                           {"value",
                            "\xF0\x9F\xA4\x96 Auto Moderation ON/OFF \xC2\xB7 \xF0\x9F\x93\x8A Stats"}})})},
               {"footer", jobj({{"text", "Vanguard"}})}})})},
         {"components", rows}});
}

static Json field(const char* id, const char* label, const Json& extra = Json()) {
    Json c = jobj({{"type", 4},
                   {"custom_id", id},
                   {"label", label},
                   {"style", 1},
                   {"required", true},
                   {"max_length", 100}});
    if (extra.isObj())
        for (const auto& k : extra.keys())
            c[k] = extra[k];
    return jobj({{"type", 1}, {"components", jarr({c})}});
}

Json modalFor(const std::string& action) {
    static const std::map<std::string, std::string> titles = {
        {"timeout", "Timeout a member"},   {"kick", "Kick a member"},   {"ban", "Ban a member"},
        {"untimeout", "Remove a timeout"}, {"lock", "Lock a channel"},  {"unlock", "Unlock a channel"},
        {"slowmode", "Set slowmode"},      {"purge", "Delete messages"}};
    Json rows = Json::array();
    if (action == "timeout" || action == "kick" || action == "ban" || action == "untimeout") {
        rows.push(field("who", "User (ID, @mention or username)"));
        if (action == "timeout")
            rows.push(field("minutes", "Minutes (max 40320 = 28 days)",
                            jobj({{"value", "10"}, {"max_length", 5}})));
        if (action != "untimeout")
            rows.push(
                field("reason", "Reason", jobj({{"required", false}, {"style", 2}, {"max_length", 300}})));
    } else {
        rows.push(field("chan", "Channel (empty = this channel)", jobj({{"required", false}})));
        if (action == "slowmode")
            rows.push(
                field("num", "Seconds (0 = off, max 21600)", jobj({{"value", "10"}, {"max_length", 5}})));
        if (action == "purge")
            rows.push(
                field("num", "How many messages? (max 500)", jobj({{"value", "20"}, {"max_length", 3}})));
    }
    auto t = titles.find(action);
    return jobj({{"type", 9},
                 {"data", jobj({{"custom_id", "sh_modal:" + action},
                                {"title", t == titles.end() ? action : t->second},
                                {"components", rows}})}});
}

static std::string findUserId(Engine& e, const std::string& gid, const std::string& text) {
    std::string t = trim(text), id = mod::parseId(t);
    if (!id.empty())
        return id;
    std::string q = t;
    if (!q.empty() && q[0] == '@')
        q = q.substr(1);
    if (q.empty())
        return "";
    std::string lq = lower(q);
    for (const Json& m : e.cache.members(gid))
        if (lower(m["user"]["username"].asStr()) == lq || lower(m["nick"].asStr()) == lq)
            return m["user"]["id"].text();
    try {
        Json r = e.rest.searchMembers(gid, q, 1);
        if (r.size() > 0)
            return r.at(0)["user"]["id"].text();
    } catch (const ApiError&) {
    }
    return "";
}

static std::string findChannelId(Engine& e, const std::string& gid, const std::string& text,
                                 const std::string& dflt) {
    std::string t = trim(text);
    if (t.empty())
        return dflt;
    std::string id = mod::parseId(t);
    if (!id.empty())
        return e.cache.channel(gid, id).isObj() ? id : "";
    std::string n = lower(t[0] == '#' ? t.substr(1) : t);
    for (const Json& c : e.cache.textChannels(gid))
        if (lower(c["name"].asStr()) == n)
            return c["id"].text();
    return "";
}

static void runComponent(Ctx& c) {
    Engine& e = c.e;
    const Json& it = c.it;
    std::string id = it["data"]["custom_id"].asStr().substr(9);
    const Btn* b = btnById(id);
    if (!b || it["guild_id"].isNull() || !it["member"].isObj()) {
        reply(c, "\xE2\x9D\x8C That button is not available any more.");
        return;
    }
    if (!staff::mayUse(e, it, id, b->perm)) {
        reply(c, "\xE2\x9B\x94 You don't have permission to use this button.");
        return;
    }
    std::string gid = it["guild_id"].text();
    try {
        e.ensureGuild(gid);
    } catch (const std::exception& ex) {
        reply(c, oops(ex));
        return;
    }
    if (id == "automod") {
        Json s = automodNormalize(e.store.getGs(gid, "automod"));
        s["enabled"] = !s["enabled"].asBool();
        e.store.setGs(gid, "automod", s);
        e.emit("automod_changed", jobj({{"guild_id", gid}, {"enabled", s["enabled"]}}));
        e.logAction(who(it), gid,
                    std::string("AUTOMOD turned ") + (s["enabled"].asBool() ? "ON" : "OFF") + " (button)");
        reply(c, std::string("\xF0\x9F\xA4\x96 Auto Moderation is now **") +
                     (s["enabled"].asBool() ? "ON \xF0\x9F\x9F\xA2" : "OFF \xE2\x9A\xAB") + "**");
        return;
    }
    if (id == "stats") {
        reply(c, "", jobj({{"embeds", jarr({statsEmbed(e, gid)})}}));
        return;
    }
    try {
        e.rest.respond(it["id"].text(), it["token"].asStr(), modalFor(id));
        c.deferred = false;
    } catch (const std::exception& ex) {
        e.log("warn", std::string("Couldn't open the pop-up: ") + ex.what());
    }
}

static void runModal(Ctx& c) {
    Engine& e = c.e;
    const Json& it = c.it;
    std::string action = it["data"]["custom_id"].asStr().substr(9);
    const Btn* b = btnById(action);
    if (!b || it["guild_id"].isNull() || !it["member"].isObj()) {
        reply(c, "\xE2\x9D\x8C That form is not available any more.");
        return;
    }
    if (!staff::mayUse(e, it, action, b->perm)) {
        reply(c, "\xE2\x9B\x94 You don't have permission to use this.");
        return;
    }
    std::map<std::string, std::string> v;
    for (const auto& row : it["data"]["components"].arr())
        for (const auto& col : row["components"].arr())
            v[col["custom_id"].asStr()] = trim(col["value"].asStr());
    std::string gid = it["guild_id"].text(), by = who(it) + " (mod panel)";
    Moderator& M = e.mod;
    try {
        defer(c);
        e.ensureGuild(gid);
        auto done = [&](const Json& r) {
            reply(c, std::string(OK) + r["text"].asStr());
        };
        if (action == "timeout" || action == "kick" || action == "ban" || action == "untimeout") {
            std::string uid = findUserId(e, gid, v["who"]);
            if (uid.empty())
                throw UserError("Member not found.");
            Act a;
            a.gid = gid;
            a.uid = uid;
            a.by = by;
            a.source = "buttons";
            a.actor = it["member"];
            a.reason = v["reason"];
            if (action == "timeout") {
                char* end = nullptr;
                double mins = std::strtod(v["minutes"].c_str(), &end);
                if (v["minutes"].empty() || *end || !(mins >= 1))
                    throw UserError("Minutes must be a number.");
                a.seconds = (long long)std::min(40320.0, std::trunc(mins)) * 60;
                done(M.timeout(a));
            } else if (action == "untimeout")
                done(M.untimeout(a));
            else if (action == "kick")
                done(M.kick(a));
            else
                done(M.ban(a));
            return;
        }
        std::string ch = findChannelId(e, gid, v["chan"], it["channel_id"].text());
        if (ch.empty())
            throw UserError("Text channel not found.");
        double n = 0;
        if (!v["num"].empty()) {
            char* end = nullptr;
            n = std::strtod(v["num"].c_str(), &end);
            if (*end)
                n = std::nan("");
        }
        if ((action == "slowmode" || action == "purge") && !(n == n))
            throw UserError("Please type a number.");
        if (action == "lock" || action == "unlock")
            done(M.lockChannel(gid, ch, action == "lock", by));
        else if (action == "slowmode")
            done(M.slowmode(gid, ch, (long long)n, by));
        else {
            Moderator::PurgeArgs p;
            p.gid = gid;
            p.channelId = ch;
            p.limit = (int)std::max(1.0, std::min(500.0, std::trunc(n)));
            p.by = by;
            done(M.purge(p));
        }
    } catch (const Cancelled&) {
        throw;
    } catch (const std::exception& ex) {
        if (!dynamic_cast<const UserError*>(&ex) && !dynamic_cast<const ApiError*>(&ex))
            e.log("error", std::string("Mod panel form failed: ") + ex.what());
        reply(c, oops(ex));
    }
}

/// the buttons of the modules (tickets, verify, self-roles, reports) and right-click -> Apps
static void runModule(Ctx& c, const std::string& customId) {
    Engine& e = c.e;
    const Json& it = c.it;
    std::string gid = it["guild_id"].text();
    if (gid.empty() || !it["member"].isObj()) {
        reply(c, "\xE2\x9D\x8C Use this in a server.");
        return;
    }
    defer(c);
    try {
        e.ensureGuild(gid);
        // a closed ticket has no channel left to answer in
        if (!customId.empty()) {
            std::string r = e.modules.button(it, customId);
            if (customId != "vg:ticket:close")
                reply(c, std::string(OK) + r);
            return;
        }
        std::string target = it["data"]["target_id"].text();
        if (it["data"]["type"].asInt() == 2) {
            if (!staff::mayUse(e, it, "userinfo", "moderate_members")) {
                reply(c, "\xE2\x9B\x94 You don't have permission to use this command.");
                return;
            }
            reply(c, "", infoEmbed(e, gid, target));
            return;
        }
        Json m = it["data"]["resolved"]["messages"][target];
        if (!m["author"].isObj())
            throw UserError("That message can't be reported.");
        reply(c, std::string(OK) + e.modules.report(gid, it["member"], m["author"], "Reported message",
                                                    it["channel_id"].text(), m));
    } catch (const Cancelled&) {
        throw;
    } catch (const std::exception& ex) {
        if (!dynamic_cast<const UserError*>(&ex) && !dynamic_cast<const ApiError*>(&ex))
            e.log("error", std::string("A button failed: ") + ex.what());
        reply(c, oops(ex));
    }
}

/// the button under a !help: only the person who asked gets the list, then the button goes away
static void runHelp(Ctx& c, const std::string& askedBy) {
    if (c.it["guild_id"].isNull() || !c.it["member"].isObj())
        return;
    if (c.it["member"]["user"]["id"].text() != askedBy) {
        reply(c, "This one belongs to somebody else. Use `/help` for your own list.");
        return;
    }
    reply(c, "", helpCard(c.e, c.it));
    c.e.modules.dropMessage(c.it["channel_id"].text(), c.it["message"]["id"].text());
}

/// Discord asks for suggestions while somebody types a song
static void suggest(Engine& e, const Json& it) {
    std::string gid = it["guild_id"].text(), typed;
    for (const Json& o : it["data"]["options"].arr())
        if (o["focused"].asBool())
            typed = o["value"].text();
    Json list = !gid.empty() && e.modules.on(gid, "music") ? e.music.suggestions(typed) : Json::array();
    e.rest.respond(it["id"].text(), it["token"].asStr(),
                   jobj({{"type", 8}, {"data", jobj({{"choices", list}})}}));
}

void handle(Engine& e, const Json& it) {
    Ctx c{e, it, false};
    try {
        long long type = it["type"].asInt();
        std::string cid = it["data"]["custom_id"].asStr();
        if (type == 4)
            suggest(e, it);
        else if (type == 2 && it["data"]["type"].asInt(1) != 1)
            runModule(c, "");
        else if (type == 2)
            runCommand(c);
        else if (type == 3 && startsWith(cid, "vg:help:"))
            runHelp(c, cid.substr(8));
        else if (type == 3 && startsWith(cid, "vg:"))
            runModule(c, cid);
        else if (type == 3 && startsWith(cid, "sh_panel:"))
            runComponent(c);
        else if (type == 5 && startsWith(cid, "sh_modal:"))
            runModal(c);
    } catch (const Cancelled&) {
    } catch (const std::exception& ex) {
        e.log("error", std::string("Interaction failed: ") + ex.what());
    }
}

}  // namespace interactions
}  // namespace vg
