// guard.h - keeps a copy of every protected server (categories, channels, roles) and puts back what a
// griefer deleted: roles and who had them, categories, channels, their settings and their last messages.
//
// Two things are kept per server, in one file:
//   the copy   how the server looked the last time it was quiet. It is never refreshed during an attack.
//   the lost   everything that was deleted, by whom, and whether it is back.
#pragma once
#include <atomic>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include "discord.h"
#include "json.h"
#include "util.h"

namespace vg {

class Engine;
struct Rest;

class Guard {
public:
    explicit Guard(Engine& e);
    ~Guard();

    /// called before the modules see the event
    void onEvent(const std::string& type, const Json& d);
    /// every few seconds: refreshes the copy once a server has been quiet for a while
    void tick();
    void stop();

    // Told by the anti-nuke
    void caught(const std::string& gid, const std::string& uid, bool putBack);
    void stripped(const std::string& gid, const Json& user, const Json& roles);
    bool isCulprit(const std::string& gid, const std::string& uid);
    void forgive(const std::string& gid, const std::string& uid);

    /// a message this class posted itself
    bool isOurs(const Json& message);

    // The window and /rebuild
    Json state(const std::string& gid);
    Json saveNow(const std::string& gid);
    /// ids of lost things; an empty list = everything that is still missing
    Json rebuild(const std::string& gid, const Json& ids, const std::string& by);
    Json cancel(const std::string& gid);
    Json giveRolesBack(const std::string& gid, const std::string& uid, const std::string& by);

    // tests
    double quietSeconds = 120;

private:
    typedef std::map<std::string, Json> ById;

    struct Trace {
        std::string uid;
        double at = 0;
    };

    struct Server {
        ById channels, roles;
        double savedAt = 0, changedAt = 0;
        bool dirty = false, readHistory = false;
        // oldest first
        std::vector<Json> lost, stripped;
        // thing -> who deleted / made / changed it
        std::map<std::string, Trace> deletedBy, madeBy, editedBy;
        // caught people, and when
        std::map<std::string, double> culprits;
        // people whose new channels and edits still have to be undone
        std::set<std::string> undo;
        // after a lost connection: not again before this time
        double retryAt = 0;
        // the rebuild that is running
        bool running = false, cancel = false;
        std::string step;
        long long done = 0, total = 0;
    };

    /// what one rebuild did, for the report
    struct Tally {
        long long channels = 0, roles = 0, messages = 0, files = 0, removed = 0, reverted = 0;
        std::vector<std::string> failed;
    };

    struct Feed;

    // call these with mu_ held
    Server& server(const std::string& gid);
    void writeCopy(const std::string& gid);
    void writeLost(const std::string& gid);
    void takeCopy(const std::string& gid);
    void addLost(const std::string& gid, const std::string& kind, const Json& data, const Json& holders);
    void queue(Server& s, Json& lost);
    bool hasWork(const std::string& gid);
    void blame(const std::string& gid, const std::string& id, const std::string& uid);
    Json* find(Server& s, const std::string& id);
    std::string nowId(Server& s, const std::string& id);

    void compare(const std::string& gid);
    void askAuditLog(const std::string& gid);
    void setState(const std::string& gid, const std::string& id, const std::string& key, const Json& v);
    std::vector<Json> waiting(const std::string& gid, const std::string& state, const std::string& kind);
    void step(const std::string& gid, const std::string& text, long long total);
    void advance(const std::string& gid);
    bool goOn(const std::string& gid);

    // the rebuild, on its own thread
    void wake();
    void loop();
    bool runOne();
    void run(const std::string& gid);
    void removeSpam(const std::string& gid, const std::set<std::string>& who, Tally& t);
    void revertEdits(const std::string& gid, const std::set<std::string>& who, Tally& t);
    void makeRoles(const std::string& gid, Tally& t);
    void makeChannels(const std::string& gid, Tally& t);
    void putInOrder(const std::string& gid);
    void giveHolders(const std::string& gid);
    void rewire(const std::string& gid);
    void bringMessages(const std::string& gid, Tally& t);
    bool openFeed(const std::string& gid, Feed& f, size_t limit);
    void postNext(Feed& f, Tally& t);
    void closeFeed(const std::string& gid, Feed& f);
    bool download(const std::string& url, std::string& data);
    void readHistory(const std::string& gid);
    void report(const std::string& gid, const Tally& t);
    Json channelBody(const std::string& gid, const Json& data);
    Json overwrites(const std::string& gid, const Json& saved);
    Json createChannel(const std::string& gid, Json body);
    uint64_t botPerms(const std::string& gid);

    Engine& e_;
    // its own connection: a long rebuild can be stopped without touching the rest of the bot
    Flag quit_;
    Api api_;
    std::unique_ptr<Rest> rest_;
    std::mutex mu_;
    std::map<std::string, std::unique_ptr<Server>> servers_;
    // webhooks (and channels) our own reposts come from, and until when to look out for them
    std::map<std::string, double> mine_;
    std::mutex threadMu_;
    std::condition_variable cv_;
    std::thread thread_;
    bool work_ = false;
};

}  // namespace vg
