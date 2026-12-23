// bot.h - the moderation bot: REST helpers, cache, store, the actions a moderator can take, auto-mod,
// anti-raid, slash commands + buttons, presence.
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include "cache.h"
#include "config.h"
#include "discord.h"
#include "gateway.h"
#include "guard.h"
#include "modcfg.h"
#include "modules.h"
#include "audio.h"
#include "community.h"
#include "music.h"
#include "perms.h"
#include "premium.h"
#include "store.h"

namespace vg {

class Engine;

// REST helpers
struct Rest {
    explicit Rest(Api& a) : api(a) {}

    Api& api;
    Json call(const std::string& m, const std::string& path, const Json* body = nullptr,
              const std::vector<std::pair<std::string, std::string>>& params = {},
              const std::string& reason = "");

    Json me() { return api.me(); }

    Json getUser(const std::string& uid) { return call("GET", "/users/" + uid); }

    // null when not in the server
    Json getMember(const std::string& gid, const std::string& uid);
    Json searchMembers(const std::string& gid, const std::string& q, int limit = 5);
    Json ban(const std::string& gid, const std::string& uid, const std::string& reason,
             long long deleteSeconds = 0);
    Json unban(const std::string& gid, const std::string& uid, const std::string& reason);
    // null when not banned
    Json getBan(const std::string& gid, const std::string& uid);
    std::vector<Json> bans(const std::string& gid);

    Json kick(const std::string& gid, const std::string& uid, const std::string& reason) {
        return call("DELETE", "/guilds/" + gid + "/members/" + uid, nullptr, {}, reason);
    }

    Json editMember(const std::string& gid, const std::string& uid, const Json& patch,
                    const std::string& reason) {
        return call("PATCH", "/guilds/" + gid + "/members/" + uid, &patch, {}, reason);
    }

    Json addRole(const std::string& gid, const std::string& uid, const std::string& rid,
                 const std::string& reason) {
        return call("PUT", "/guilds/" + gid + "/members/" + uid + "/roles/" + rid, nullptr, {}, reason);
    }

    Json removeRole(const std::string& gid, const std::string& uid, const std::string& rid,
                    const std::string& reason) {
        return call("DELETE", "/guilds/" + gid + "/members/" + uid + "/roles/" + rid, nullptr, {}, reason);
    }

    Json createDM(const std::string& uid) {
        Json b = jobj({{"recipient_id", uid}});
        return call("POST", "/users/@me/channels", &b);
    }

    Json send(const std::string& cid, const Json& payload) {
        return call("POST", "/channels/" + cid + "/messages", &payload);
    }

    Json send(const std::string& cid, const std::string& text) {
        Json b = jobj({{"content", text}});
        return send(cid, b);
    }

    Json dm(const std::string& uid, const std::string& text) {
        Json ch = createDM(uid);
        return send(ch["id"].text(), text);
    }

    std::vector<Json> history(const std::string& cid, int limit = 50, const std::string& before = "");

    Json deleteMessage(const std::string& cid, const std::string& mid, const std::string& reason = "") {
        return call("DELETE", "/channels/" + cid + "/messages/" + mid, nullptr, {}, reason);
    }

    Json bulkDelete(const std::string& cid, const std::vector<std::string>& ids,
                    const std::string& reason = "");

    Json bulkBan(const std::string& gid, const Json& ids, long long deleteSeconds,
                 const std::string& reason) {
        Json b = jobj({{"user_ids", ids}, {"delete_message_seconds", deleteSeconds}});
        return call("POST", "/guilds/" + gid + "/bulk-ban", &b, {}, reason);
    }

    Json editMessage(const std::string& cid, const std::string& mid, const Json& patch) {
        return call("PATCH", "/channels/" + cid + "/messages/" + mid, &patch);
    }

    Json react(const std::string& cid, const std::string& mid, const std::string& emoji) {
        return call("PUT",
                    "/channels/" + cid + "/messages/" + mid + "/reactions/" + urlEncode(emoji) + "/@me");
    }

    Json editChannel(const std::string& cid, const Json& patch, const std::string& reason = "") {
        return call("PATCH", "/channels/" + cid, &patch, {}, reason);
    }

    Json deleteChannel(const std::string& cid, const std::string& reason = "") {
        return call("DELETE", "/channels/" + cid, nullptr, {}, reason);
    }

    Json createChannel(const std::string& gid, const Json& payload, const std::string& reason = "") {
        return call("POST", "/guilds/" + gid + "/channels", &payload, {}, reason);
    }

    Json setOverwrite(const std::string& cid, const std::string& id, const Json& body,
                      const std::string& reason = "") {
        return call("PUT", "/channels/" + cid + "/permissions/" + id, &body, {}, reason);
    }

    Json deleteOverwrite(const std::string& cid, const std::string& id, const std::string& reason = "") {
        return call("DELETE", "/channels/" + cid + "/permissions/" + id, nullptr, {}, reason);
    }

    Json setCommands(const std::string& appId, const Json& cmds) {
        return call("PUT", "/applications/" + appId + "/commands", &cmds);
    }

    Json respond(const std::string& id, const std::string& token, const Json& body) {
        return call("POST", "/interactions/" + id + "/" + token + "/callback", &body);
    }

    Json editReply(const std::string& appId, const std::string& token, const Json& body) {
        return call("PATCH", "/webhooks/" + appId + "/" + token + "/messages/@original", &body);
    }

    Json editProfile(const Json& patch) { return call("PATCH", "/users/@me", &patch); }

    Json application() { return api.application(); }

    Json editApplication(const Json& patch) { return call("PATCH", "/applications/@me", &patch); }
};

// Moderator actions
struct Act {
    std::string gid, uid, reason, by = "Panel", source = "panel";
    // -1 = use the server's setting, 0/1 = force
    int dm = -1;
    long long seconds = 0;
    int deleteDays = 0;
    // the member who clicked/typed (checked against), or null for the panel
    Json actor;
};

struct Resolved {
    Json user, member;
};

class Moderator {
public:
    explicit Moderator(Engine& e) : e_(e) {}

    Json cfg(const std::string& gid) const;
    std::string guildName(const std::string& gid) const;
    // cached or fetched; null when not in the server
    Json member(const std::string& gid, const std::string& uid);
    Resolved resolve(const std::string& gid, const std::string& uid);
    static std::string name(const Json& user);
    void checkCanAct(const std::string& gid, const Json& member, const Json& actor);
    Json record(const std::string& gid, const Json& user, const std::string& action,
                const std::string& reason, const std::string& by, const std::string& source,
                const std::string& expires = "", const std::string& duration = "");
    bool postModlog(const std::string& gid, const Json& c);
    Json warn(const Act& a);
    Json timeout(const Act& a);
    Json untimeout(const Act& a);
    Json kick(const Act& a);
    Json ban(const Act& a);
    Json tempban(const Act& a);
    Json softban(const Act& a);
    Json unban(const Act& a);
    Json nick(const Act& a, const std::string& nick);
    Json role(const Act& a, const std::string& role, bool add);
    Json addNote(const std::string& gid, const std::string& uid, const std::string& name,
                 const std::string& note, const std::string& by);
    Json clearWarns(const std::string& gid, const std::string& uid, const std::string& by);

    struct PurgeArgs {
        std::string gid, channelId, mode = "all", userId, text, by = "Panel";
        int limit = 50;
    };

    Json purge(const PurgeArgs& p);
    /// tri-state for @everyone "send messages": 1 allow, 0 deny, -1 neutral. Returns the previous state.
    int setEveryoneSend(const std::string& gid, const Json& channel, int state, const std::string& by);
    Json lockChannel(const std::string& gid, const std::string& cid, bool lock,
                     const std::string& by = "Panel");
    Json slowmode(const std::string& gid, const std::string& cid, long long seconds,
                  const std::string& by = "Panel");
    Json lockdown(const std::string& gid, bool lock, const std::string& by = "Panel");
    Json slowmodeAll(const std::string& gid, long long seconds, const std::string& by = "Panel");
    Json userInfo(const std::string& gid, const std::string& uid);

private:
    bool wantsDm(const std::string& gid, int dm) const {
        return dm < 0 ? cfg(gid)["dm_on_action"].asBool() : dm == 1;
    }

    bool dmUser(const Json& user, const std::string& text);
    void ban_(const std::string& gid, const Json& user, const Json& member, const std::string& reason,
              const std::string& by, int deleteDays, int dm, const Json& actor);
    Engine& e_;
};

// Auto moderation
struct AutoModSettings;
Json automodDefaults();
Json automodNormalize(const Json& raw);

class AutoMod {
public:
    explicit AutoMod(Engine& e) : e_(e) {}

    Json settings(const std::string& gid) const;
    // m = MESSAGE_CREATE / MESSAGE_UPDATE data; true = caught
    bool check(const Json& m, bool edited = false);
    // forgets people who have been quiet for a long time
    void tick();
    /// the reason a message is caught, or "" (also advances the spam / duplicate counters)
    std::string find(const Json& m, const Json& s, uint64_t bits = 0, bool countIt = true);

private:
    void punish(const Json& m, const Json& s, const std::string& reason, const Json& ch);
    Engine& e_;
    std::mutex mu_;
    std::map<std::string, std::vector<double>> recent_;
    std::map<std::string, std::vector<std::pair<double, std::string>>> history_;
    std::map<std::string, std::vector<double>> strikes_;
};

// Anti-raid, welcome, auto-role
class Raid {
public:
    // picks up raid modes / lockdowns that were running when the program closed
    explicit Raid(Engine& e);
    void onJoin(const Json& d);
    void onLeave(const Json& d);
    Json start(const std::string& gid, long long minutes, const std::string& why, bool lock = false,
               const std::string& by = "\xF0\x9F\x9B\xA1 Anti-Raid");
    Json end(const std::string& gid, const std::string& why = "time is up",
             const std::string& by = "\xF0\x9F\x9B\xA1 Anti-Raid");
    void tick();
    bool active(const std::string& gid) const;
    // {on, until, left, locked}
    Json state(const std::string& gid) const;
    std::vector<std::string> activeGuilds() const;

    // tests: move the end of raid mode
    void setUntil(const std::string& gid, double t) {
        std::lock_guard<std::mutex> l(mu_);
        if (until_.count(gid))
            until_[gid] = t;
    }

    // channel id -> previous tri-state
    std::map<std::string, int>& lockPrev(const std::string& gid);
    // call with prevMu held
    void savePrev(const std::string& gid);
    std::mutex prevMu;

private:
    void saveState();
    std::string punish(const std::string& gid, const Json& member, const std::string& action,
                       const std::string& why);
    Engine& e_;
    mutable std::mutex mu_;
    std::map<std::string, std::vector<double>> joins_;
    std::map<std::string, double> until_;
    std::set<std::string> locked_;
    std::map<std::string, std::map<std::string, int>> prev_;
};

// Slash commands + mod buttons
namespace interactions {
struct CommandDef {
    const char* name;
    const char* description;
    Json options;
    const char* perm;
};

const std::vector<CommandDef>& commands();
// what is registered with Discord
Json definitions();
// the Mod Buttons message
Json panelMessage();
Json modalFor(const std::string& action);
bool allowed(Engine& e, const Json& it, const std::string& perm);
// INTERACTION_CREATE
void handle(Engine& e, const Json& it);
Json statsEmbed(Engine& e, const std::string& gid);
}  // namespace interactions

// Presence (bot status + Rich Presence)
namespace presence {
extern const std::vector<std::pair<std::string, std::string>> kVariables;
Json defaults();
Json getCfg(const Json& raw);
// null if unknown
Json preset(const std::string& name);
std::vector<std::string> presetNames();
std::vector<std::string> problems(const Json& cfg);
Json buildPayload(const Json& cfg, const std::vector<std::pair<std::string, std::string>>& values, int frame,
                  double appStart, double botStart);
std::string fmtUptime(double sec);
bool validClientId(const std::string& id);
// playing 0, listening 2, watching 3, competing 5; -1 unknown
long long activityType(const std::string& t);
}  // namespace presence

/// a connection to the Discord app on this computer (named pipe / unix socket). Windows + Linux versions are
/// in ipc_*.cpp; the tests use a fake.
class IpcClient {
public:
    virtual ~IpcClient() {}

    virtual bool connect(const std::string& clientId, std::string& err, bool& badId) = 0;
    // null activity clears the card
    virtual bool setActivity(const Json& activity, std::string& err, bool& discordSaidNo) = 0;
    virtual void close() = 0;
    virtual bool alive() = 0;
};

// the real one (named pipe on Windows, unix socket elsewhere)
std::unique_ptr<IpcClient> makeIpcClient();
// looks for discord-ipc-N in this folder (tests)
std::unique_ptr<IpcClient> makeIpcClientIn(const std::string& dir);

namespace presence {
std::string ipcFrame(int op, const Json& body);
}

class PresenceManager {
public:
    using Factory = std::function<std::unique_ptr<IpcClient>()>;
    explicit PresenceManager(Factory f = nullptr);

    ~PresenceManager() { stop(); }

    void configure(const Json& raw);
    void setVars(const std::vector<std::pair<std::string, std::string>>& v, double botStart);
    // one step (called every second by a thread, or directly by tests)
    void tick(double now = -1);
    void start();
    void stop();
    std::string status() const;
    std::string detail() const;
    long long updates() const;
    Json last() const;
    long long retryMs = 10000, minGapMs = 4000;

private:
    void set(const std::string& s, const std::string& d = "");
    Factory factory_;
    mutable std::mutex mu_;
    std::mutex tickMu_;
    bool reset_ = false;
    Json cfg_;
    std::vector<std::pair<std::string, std::string>> vars_;
    double botStart_ = 0, appStart_ = 0;
    std::unique_ptr<IpcClient> client_;
    std::string clientIdUsed_, status_ = "off", detail_, lastKey_;
    Json last_;
    long long updates_ = 0;
    int frame_ = 0;
    double lastSent_ = 0, nextTry_ = 0;
    std::thread th_;
    std::atomic<bool> run_{false};
};

// The engine
struct EngineOptions {
    // tests: connect here instead of asking Discord
    std::string gatewayUrl;
    int tickMs = 5000;
    std::vector<int> backoffMs = {1000, 2000, 5000, 10000, 30000};
    int gatewayRecvMs = 250;
    // false: no worker / ticker threads (the gateway then runs events inline)
    bool threads = true;
    // tests: a fake Discord app
    PresenceManager::Factory presenceFactory;
    // music files; without it only radio works
    AudioOpener openAudio;
    // does this computer have a Premium key? (nobody to ask = no)
    std::function<bool()> premium;
};

struct BotEvent {
    long long seq = 0;
    std::string name;
    Json data;
};

class Engine {
public:
    Engine(Net* net, Config* cfg, const std::string& home, const EngineOptions& opt = EngineOptions());
    ~Engine();
    Net* net;
    Config* cfg;
    std::string home;
    EngineOptions opt;
    Api api;
    Rest rest;
    Cache cache;
    Store store;
    Moderator mod;
    AutoMod automod;
    Raid raid;
    Modules modules;
    Community community;
    Guard guard;
    PresenceManager presence;
    Music music;

    // The panel's whitelist of actions (see botapi.cpp). Throws UserError / ApiError for things the person
    // can fix.
    Json invoke(const std::string& name, const Json& params);
    // Connection
    // makes sure REST works
    void ensureToken();
    // from the gateway cache, or fetched over REST
    void ensureGuild(const std::string& gid, bool refresh = false);
    Json start();
    Json stop();
    void shutdown();
    Json state() const;
    // one gateway event, handled right here (also used by tests)
    void dispatch(const std::string& type, const Json& data);
    // lifts temp bans, ends raid mode, feeds presence, saves the log
    void tick();
    // until the event queue is empty and no command is being answered
    void waitIdle(int maxMs = 5000);
    // Logging + events for the UI
    void log(const std::string& level, const std::string& text);
    Json logAction(const std::string& by, const std::string& gid, const std::string& text);
    void emit(const std::string& name, const Json& data);
    std::vector<BotEvent> drainEvents(long long afterSeq, size_t max = 500) const;

    struct LogLine {
        long long seq;
        std::string ts, level, text;
    };

    std::vector<LogLine> logLines(long long afterSeq = 0, size_t max = 400) const;
    // the UI can listen (called from any thread)
    std::function<void(const std::string& level, const std::string& text)> onLog;

    Json getG(const std::string& key, const Json& d = Json()) const { return store.getGs("0", key, d); }

    void setG(const std::string& key, const Json& v) { store.setGs("0", key, v); }

    bool premium() const { return opt.premium && opt.premium(); }

    // throws UserError without a Premium key
    void needPremium(const char* moduleId) const {
        if (!premium())
            throw UserError(vg::premium::refusal(moduleId));
    }

    // Status
    Json statusCfg() const;
    Json statusPayload() const;
    void applyStatus();
    // asks Discord for the full member list when a module needs it
    void learnMembers(const std::string& gid);
    std::vector<std::pair<std::string, std::string>> presenceVars() const;
    Json presenceState() const;
    // a message as the archive stores it
    Json serialize(const Json& m) const;

    int intents() const {
        return intents::GUILDS | intents::GUILD_MODERATION | intents::GUILD_VOICE_STATES |
               intents::GUILD_MESSAGES | (reduced ? 0 : intents::PRIVILEGED);
    }

    bool registerCommands(bool force = false);
    Json guildList() const;

    std::string error() const {
        std::lock_guard<std::mutex> l(errMu_);
        return lastError_;
    }

    void setError(const std::string& e) {
        std::lock_guard<std::mutex> l(errMu_);
        lastError_ = e;
    }

    void setPage(const std::string& p) {
        std::lock_guard<std::mutex> l(errMu_);
        page_ = p;
    }

    std::string page() const {
        std::lock_guard<std::mutex> l(errMu_);
        return page_;
    }

    std::string versionText = "12";
    std::atomic<bool> reduced{false};
    std::atomic<long long> msgCount{0};
    std::atomic<double> startedAt{0}, onlineAt{0};
    long long gatewayLatency() const;
    // into a voice channel, or out of voice (""); false = the bot is offline
    bool joinVoice(const std::string& gid, const std::string& channelId);
    std::string gatewayState() const;
    bool gatewayWanted() const;

    Json appInfo() const {
        std::lock_guard<std::mutex> l(errMu_);
        return appInfo_;
    }

    // the servers the bot is in (REST, kept for 30 s)
    std::vector<Json> restGuilds(bool force = false);
    // starts the background thread + Rich Presence (the app calls this at launch)
    void begin();

private:
    void connect(const std::string& token);
    void handle(const std::string& type, const Json& d, const std::string& gid);
    // adds "_old": what the cache knew before this event
    Json withOld(const std::string& type, const Json& d) const;
    void onGateway(const std::string& type, const Json& d);
    void onMessage(const Json& m);
    void onUpdate(const Json& m);
    void fetchMe(const std::string& gid);
    void workerLoop();
    void tickerLoop();
    void enqueue(const std::string& t, const Json& d);
    void spawnInteraction(const Json& d);
    void startThreads();
    void stopThreads();
    void stopGateway();
    std::mutex qmu_;
    std::condition_variable qcv_;
    std::deque<std::pair<std::string, Json>> q_;
    bool busy_ = false;
    std::thread worker_, ticker_;
    std::atomic<bool> threadsRun_{false};
    std::atomic<int> inflight_{0};
    std::mutex inflightMu_;
    std::condition_variable inflightCv_;
    mutable std::mutex evMu_;
    std::deque<BotEvent> events_;
    long long evSeq_ = 0;
    std::deque<LogLine> logs_;
    long long logSeq_ = 0;
    std::map<std::string, double> fetched_;
    std::mutex fetchMu_;
    std::vector<Json> mg_;
    double mgAt_ = 0;
    std::atomic<bool> ticking_{false}, restartGateway_{false};
    mutable std::atomic<long long> rev_{0};
    mutable std::mutex gwMu_;
    std::unique_ptr<Gateway> gateway_;
    mutable std::mutex errMu_;
    std::string lastError_, page_ = "dashboard", usedToken_;
    Json appInfo_;
};

// The actions the panel can ask for (botapi.cpp)
Json botInvoke(Engine& e, const std::string& name, const Json& params);
std::vector<std::string> botApiNames();

}  // namespace vg
