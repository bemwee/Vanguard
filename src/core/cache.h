// cache.h - what the gateway has told us about the servers the bot is in. Thread-safe: every getter returns a
// copy.
#pragma once
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>
#include "json.h"

namespace vg {

struct GuildCache {
    std::string id, name, ownerId;
    long long memberCount = 0;
    std::string icon;
    bool unavailable = false;
    std::map<std::string, Json> roles, channels, members;
    // who is in which voice channel
    std::map<std::string, std::string> voice;
    // false = Discord hasn't told us yet
    bool voiceKnown = false;
};

class Cache {
public:
    void clear();
    /// Feed one gateway dispatch event in. Returns the guild id it touched (or "").
    std::string apply(const std::string& type, const Json& d);
    bool hasGuild(const std::string& gid) const;
    // full copy (can be big)
    bool guild(const std::string& gid, GuildCache& out) const;
    std::vector<std::string> guildIds() const;
    bool guildBasics(const std::string& gid, std::string& name, std::string& owner, long long& members,
                     size_t& channels, size_t& roles) const;
    std::string guildName(const std::string& gid) const;
    std::string ownerId(const std::string& gid) const;
    // null when unknown
    Json member(const std::string& gid, const std::string& uid) const;
    void putMember(const std::string& gid, const Json& m);
    // forget one member (after a kick / ban); the count follows the gateway event
    void dropMember(const std::string& gid, const std::string& uid);
    void patchMember(const std::string& gid, const std::string& uid, const std::string& key,
                     const Json& value);
    void setMemberRoles(const std::string& gid, const std::string& uid, const Json& roles);
    Json channel(const std::string& gid, const std::string& cid) const;
    void putChannel(const std::string& gid, const Json& c);
    void patchChannel(const std::string& gid, const std::string& cid, const std::string& key,
                      const Json& value);
    Json role(const std::string& gid, const std::string& rid) const;
    std::vector<Json> roles(const std::string& gid) const;
    std::vector<Json> channels(const std::string& gid) const;
    std::vector<Json> members(const std::string& gid) const;
    // the ids of everyone who has this role
    Json holders(const std::string& gid, const std::string& rid) const;
    // "" = not in voice
    std::string voiceChannel(const std::string& gid, const std::string& uid) const;
    std::vector<std::string> inVoice(const std::string& gid, const std::string& cid) const;
    bool knowsVoice(const std::string& gid) const;
    // type 0/5 sorted by position
    std::vector<Json> textChannels(const std::string& gid) const;
    // by <@&id>, id or name; null if none
    Json findRole(const std::string& gid, const std::string& query) const;
    uint64_t perms(const std::string& gid, const Json& member, const std::string& channelId = "") const;
    // highest role position; owner = infinity
    double top(const std::string& gid, const Json& member) const;
    Json me() const;
    void setMe(const Json& m);
    std::string appId() const;
    void setAppId(const std::string& id);
    size_t guildCount() const;
    // [{id,name,members,channels,roles,icon}] sorted by name
    std::vector<Json> guildSummaries() const;

private:
    uint64_t permsLocked(const GuildCache& g, const Json& member, const Json* channel) const;
    mutable std::mutex mu_;
    std::map<std::string, GuildCache> guilds_;
    Json me_;
    std::string appId_;
};

}  // namespace vg
