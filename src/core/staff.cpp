// staff.cpp - who may use which command, by staff role.
#include "staff.h"
#include <algorithm>
#include <map>
#include "bot.h"
#include "modutil.h"

namespace vg {
using namespace modutil;

namespace staff {

int needed(const std::string& command) {
    static const std::map<std::string, int> levels = [] {
        std::map<std::string, int> m;
        // looking things up, and the mildest punishment
        for (const char* c : {"warn", "warnings", "note", "notes", "userinfo", "case", "snipe", "stats"})
            m[c] = HELPER;
        // things that can be undone
        for (const char* c :
             {"timeout", "untimeout", "clearwarns", "reason", "nick",    "purge",    "slowmode",
              "lock",    "unlock",    "say",        "watch",  "unwatch", "modstats", "vmute",
              "vunmute", "vdeafen",   "vundeafen",  "vkick",  "vmove",   "poll"})
            m[c] = MODERATOR;
        // people lose their place in the server
        for (const char* c : {"kick", "ban", "tempban", "softban", "unban", "raidmode", "live", "offline",
                              "giveaway", "giveaway-end", "giveaway-reroll"})
            m[c] = SENIOR;
        // the whole server at once
        for (const char* c :
             {"role", "lockdown", "unlockdown", "massban", "cleanjoins", "automod", "rebuild"})
            m[c] = ADMIN;
        return m;
    }();
    auto it = levels.find(command);
    return it == levels.end() ? NOBODY : it->second;
}

const char* nameOf(int level) {
    static const char* const names[] = {"nobody", "helper", "moderator", "senior moderator", "admin"};
    return names[std::max(0, std::min(4, level))];
}

int levelOf(const std::string& name) {
    for (int i = HELPER; i <= ADMIN; i++)
        if (name == nameOf(i))
            return i;
    return NOBODY;
}

static bool isAdmin(Engine& e, const std::string& gid, const Json& member) {
    // the cache knows the roles; a command also brings the permissions along
    return member["user"]["id"].text() == e.cache.ownerId(gid) ||
           hasPerm(member["permissions"], P::ADMINISTRATOR) ||
           hasPerm(e.cache.perms(gid, member), P::ADMINISTRATOR);
}

int level(Engine& e, const std::string& gid, const Json& member) {
    if (isAdmin(e, gid, member))
        return ADMIN;
    Json c = e.modules.cfg(gid, "staff");
    int best = NOBODY;
    for (const Json& x : c["items"].arr())
        if (hasRole(member, x["role"].asStr()))
            best = std::max(best, levelOf(x["level"].asStr()));
    return best;
}

/// "/ban, purge" names this command?
static bool listed(const std::string& list, const std::string& command) {
    for (std::string w : words(list)) {
        if (w[0] == '/')
            w = trim(w.substr(1));
        if (w == command)
            return true;
    }
    return false;
}

bool mayUse(Engine& e, const Json& it, const std::string& command, const std::string& perm) {
    std::string gid = it["guild_id"].text();
    const Json& member = it["member"];
    int need = needed(command);
    Json c = e.modules.cfg(gid, "staff");
    if (!c["enabled"].asBool())
        return interactions::allowed(e, it, perm);
    if (need == NOBODY)
        return true;
    if (!member.isObj())
        return false;
    if (isAdmin(e, gid, member))
        return true;
    // one of their staff roles has to allow it
    for (const Json& x : c["items"].arr()) {
        if (!hasRole(member, x["role"].asStr()) || listed(x["never"].asStr(), command))
            continue;
        if (levelOf(x["level"].asStr()) >= need || listed(x["also"].asStr(), command))
            return true;
    }
    return false;
}

Json leaks(Engine& e, const std::string& gid) {
    static const struct {
        uint64_t bit;
        int need;
        const char* what;
    } powers[] = {{P::ADMINISTRATOR, ADMIN, "everything (Administrator)"},
                  {P::MANAGE_GUILD, ADMIN, "change the server"},
                  {P::MANAGE_ROLES, ADMIN, "manage roles"},
                  {P::MANAGE_CHANNELS, ADMIN, "delete channels"},
                  {P::MANAGE_WEBHOOKS, ADMIN, "make webhooks"},
                  {P::BAN_MEMBERS, SENIOR, "ban"},
                  {P::KICK_MEMBERS, SENIOR, "kick"}};

    Json out = Json::array(), c = e.modules.cfg(gid, "staff");
    for (const Json& x : c["items"].arr()) {
        Json r = e.cache.role(gid, x["role"].asStr());
        uint64_t bits = permBits(r["permissions"]);
        int has = levelOf(x["level"].asStr());
        std::vector<std::string> can;
        for (const auto& p : powers)
            if ((bits & p.bit) && has < p.need)
                can.push_back(p.what);
        if (r.isObj() && !can.empty())
            out.push(jobj({{"role", r["name"].asStr()}, {"can", join(can, ", ")}}));
    }
    return out;
}

}  // namespace staff
}  // namespace vg
