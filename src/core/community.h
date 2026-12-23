// community.h - the parts of the bot that are there for fun: levels, giveaways, polls, and voice rooms that
// members open for themselves.
#pragma once
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>
#include "json.h"

namespace vg {

class Engine;

class Community {
public:
    explicit Community(Engine& e);

    void onMessage(const Json& m);
    void onEvent(const std::string& type, const Json& d);
    // every few seconds
    void tick();
    // writes the levels to disk
    void save();

    // Levels
    static long long xpFor(long long level);
    static long long levelAt(long long xp);
    /// {name, xp, level, rank, into, need}; null when they never wrote anything
    Json rank(const std::string& gid, const std::string& uid) const;
    /// best first
    Json leaderboard(const std::string& gid, size_t max) const;
    void resetLevels(const std::string& gid, const std::string& uid = "");

    // Giveaways. `which` = the message, "" = the newest one in this channel
    std::string startGiveaway(const std::string& gid, const std::string& channelId, const std::string& prize,
                              long long seconds, long long winners, const std::string& roleId,
                              const std::string& by);
    std::string endGiveaway(const std::string& gid, const std::string& channelId, const std::string& which,
                            const std::string& by);
    std::string reroll(const std::string& gid, const std::string& channelId, const std::string& which,
                       const std::string& by);
    std::string enter(const std::string& gid, const Json& member, const std::string& messageId);
    // newest first
    Json giveaways(const std::string& gid) const;

    std::string poll(const std::string& gid, const std::string& channelId, const std::string& question,
                     const std::string& answers, long long hours, bool many, const std::string& by);

    /// one of the rooms this opened? (Anti-Nuke doesn't have to bring those back)
    bool isRoom(const std::string& channelId) const;

private:
    struct Member {
        long long xp = 0;
        std::string name;
        double last = 0;
    };

    void levelUp(const std::string& gid, const Json& m, long long level);
    void finish(const std::string& gid, Json& g);
    Json giveawayMessage(const Json& g) const;
    // picks people who are still here; Discord is asked about each of them
    Json draw(const std::string& gid, const Json& g, long long howMany);
    Json* findGiveaway(Json& all, const std::string& channelId, const std::string& which, bool done);
    void openRoom(const std::string& gid, const Json& cfg, const Json& d);
    void closeRooms(const std::string& gid);
    void tickGiveaways(const std::string& gid);
    Engine& e_;
    mutable std::mutex mu_;
    std::map<std::string, std::map<std::string, Member>> levels_;
    bool dirty_ = false;
    double savedAt_ = 0;
    // giveaways are read, changed and saved in one go
    mutable std::mutex giveMu_, roomMu_;
    // messages whose number of people is out of date
    std::set<std::string> stale_;
    std::map<std::string, std::vector<double>> roomTimes_;
    // room -> when it was opened
    std::map<std::string, double> opened_;
    std::set<std::string> rooms_;
};

}  // namespace vg
