// modules.h - the optional server modules (event log, anti-nuke, tickets, reports, self-roles, scheduled
// messages ...). Every module's settings are described ONCE, in defs(). That one description gives the
// defaults, the clean-up of saved values and the settings card in the window.
#pragma once
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "json.h"

namespace vg {

class Engine;

/// type: "switch" "num" "text" "area" "channel" "voice" "category" "role" "duration" "user", or
/// "pick:one|two|three"
struct ModField {
    std::string key, type, label;
    Json def;
    long long lo = 0, hi = 0;
    std::string hint;
};

struct ModDef {
    std::string id, name, about;
    // the first one is always the "enabled" switch
    std::vector<ModField> fields;
    // a list of these can be added (empty = this module has no list); saved under "items"
    std::vector<ModField> item;
    // "reply", "message" ...
    std::string itemName;
    // the setting that must be filled in before it can be switched on ("" = none, "items" = at least one
    // entry)
    std::string needs;
    size_t maxItems = 25;
};

namespace modules {
const std::vector<ModDef>& defs();
// null when unknown
const ModDef* find(const std::string& id);
// saved (or typed) settings -> complete, valid settings
Json normalize(const std::string& id, const Json& raw);
// "" or a sentence: what must be filled in before it can work
std::string missing(const std::string& id, const Json& cfg);
// a role that must never be handed out by a button
bool riskyRole(uint64_t perms);
// the id a message sent at this moment would have
std::string snowflakeAt(double sec);
// the name without the characters people use to jump to the top of the member list
std::string dehoist(const std::string& name);
}  // namespace modules

class Modules {
public:
    explicit Modules(Engine& e) : e_(e) {}

    Json cfg(const std::string& gid, const std::string& id) const;
    void save(const std::string& gid, const std::string& id, const Json& cfg);

    /// switched on, and allowed to run (some modules need Premium)
    bool on(const std::string& gid, const std::string& id) const;

    // What happens in Discord (called by the engine; `d["_old"]` = what the cache knew before the event)
    void onEvent(const std::string& type, const Json& d);
    // a message Auto Moderation let through
    void onMessage(const Json& m);

    // just before the bot removes someone itself
    void leaving(const std::string& gid, const Json& member) { keepRoles(gid, member); }

    // before = the archived row
    void onEdit(const Json& before, const Json& m);
    // every few seconds: sends the queued log cards, scheduled / sticky messages, clean-up
    void tick();

    // Buttons ("vg:...") - returns the private answer
    std::string button(const Json& it, const std::string& customId);
    // tickets, verify, selfroles, streamer (the links)
    Json postPanel(const std::string& gid, const std::string& id, const std::string& channelId,
                   const std::string& by);

    // Streamer Mode (streamer.cpp)
    Json live(const std::string& gid) const;
    // empty title / game = the saved ones
    Json goLive(const std::string& gid, const std::string& title, const std::string& game,
                const std::string& by);
    Json endLive(const std::string& gid, const std::string& by);
    // the message with all saved links
    Json streamLinks(const std::string& gid) const;
    Json postLink(const std::string& gid, const std::string& channelId, const std::string& url,
                  const std::string& title, const std::string& text, const std::string& by);

    /// deletes one of the bot's own short-lived messages now (or later, see tick)
    void dropMessage(const std::string& channelId, const std::string& messageId);

    // Things people ask for
    std::string report(const std::string& gid, const Json& reporter, const Json& target,
                       const std::string& reason, const std::string& channelId, const Json& message = Json());
    std::string suggest(const std::string& gid, const Json& member, const std::string& text);
    // throws UserError when unknown
    std::string tag(const std::string& gid, const std::string& name) const;
    // newest first
    Json tickets(const std::string& gid) const;
    // member = who asks (null: the panel)
    std::string closeTicket(const std::string& gid, const std::string& channelId, const std::string& by,
                            const Json& member = Json());
    std::string ticketAdd(const std::string& gid, const std::string& channelId, const std::string& uid,
                          const Json& member);
    std::string watch(const std::string& gid, const std::string& uid, const std::string& note, bool add,
                      const std::string& by);
    // the last deleted message there, or null
    Json snipe(const std::string& gid, const std::string& channelId) const;
    Json massBan(const std::string& gid, const std::string& ids, const std::string& reason, int deleteDays,
                 const std::string& by, const Json& actor = Json());
    Json recentJoins(const std::string& gid, long long minutes, long long maxAgeDays);
    Json cleanJoins(const std::string& gid, long long minutes, long long maxAgeDays,
                    const std::string& action, const std::string& reason, const std::string& by);
    Json voice(const std::string& gid, const std::string& uid, const std::string& what,
               const std::string& channelId, const std::string& by, const Json& actor = Json());
    Json insights(const std::string& gid, long long days) const;
    /// one more destructive thing done by this person (from the audit log or a Vanguard command). Trips the
    /// anti-nuke when there are too many.
    void countDestructive(const std::string& gid, const std::string& uid, const std::string& kind,
                          long long times = 1);

    // tests: as if this many seconds had passed for the counters above
    void ageCounters(double seconds) {
        std::lock_guard<std::mutex> l(mu_);
        for (auto& kv : nuke_)
            for (double& t : kv.second)
                t -= seconds;
    }

    /// a card for the alert channel (or the mod-log), and a DM to the owner when there is one
    void alarm(const std::string& gid, const Json& card, const std::string& dm);
    void channelBack(const std::string& gid, const std::string& channelId);

private:
    void queueCard(const std::string& channelId, const Json& embed);
    void logEvent(const std::string& gid, const char* option, const std::string& title, long long colour,
                  const std::vector<std::pair<std::string, std::string>>& fields,
                  const std::string& inChannel = "");
    void flushCards();
    // the owner, the bot itself and the trusted list
    bool trusted(const std::string& gid, const std::string& uid) const;
    void tripped(const std::string& gid, const std::string& uid, const std::string& what);
    // takes every role the bot can reach; returns what is left to say about it
    std::string strip(const std::string& gid, const Json& member, const std::string& why, bool& stopped);
    void auditEntry(const std::string& gid, const Json& d);
    void rememberPanel(const std::string& gid, const std::string& id, const std::string& channelId);
    void checkName(const std::string& gid, const Json& member);
    void keepRoles(const std::string& gid, const Json& old);
    void giveRolesBack(const std::string& gid, const std::string& uid);
    std::string openTicket(const std::string& gid, const Json& member);
    bool isStaff(const std::string& gid, const Json& member) const;
    std::string reportButton(const Json& it, const std::vector<std::string>& part);
    void runSchedule(const std::string& gid);
    void runSticky(const std::string& gid);
    void runClean(const std::string& gid);
    void finishLive(const std::string& gid, const Json& cfg, const Json& live);
    // "!help" from the staff: true = it was one
    bool helpAsked(const Json& m);
    // true = go ahead
    bool cooldown(const std::string& key, double seconds, size_t allowed = 1);
    Engine& e_;
    // everything below
    mutable std::mutex mu_;
    // one ticket / one state change at a time
    std::mutex ticketMu_, stateMu_, liveMu_;
    // channel -> log cards waiting to be sent together
    std::map<std::string, std::vector<Json>> queue_;
    std::map<std::string, std::vector<double>> nuke_, cool_;
    // "gid:uid" -> voice channel
    std::map<std::string, std::string> voice_;
    // wait_: not again before this time
    std::map<std::string, bool> stickyDirty_;
    std::map<std::string, double> wait_;

    // the bot's own messages that go away by themselves
    struct Drop {
        std::string channel, message;
        double at;
    };

    std::vector<Drop> drops_;
    // channel -> the last deleted message
    std::map<std::string, Json> sniped_;
};

}  // namespace vg
