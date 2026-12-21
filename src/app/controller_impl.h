// controller_impl.h - the controller's inside (private to src/app). The action functions live in ctl_*.cpp.
#pragma once
#include "controller.h"
#include "../core/crypto.h"
#include "../core/machineid.h"
#include "../core/version.h"

namespace vg {

struct Controller::Impl {
    explicit Impl(Controller& ctl);
    Controller& c; Net* net; Config& cfg; std::string home;
    using ActionFn = std::function<Json(Impl&, const Json&)>;
    using ActionTable = std::map<std::string, ActionFn>;
    static const ActionTable& table();
    static void addRestore(ActionTable& t);
    static void addApp(ActionTable& t);
    static void addOwner(ActionTable& t);

    // ---------------------------------------------------------------- logging + task runner (the restore tools: one job at a time)
    mutable std::mutex lm; std::deque<LogLine> lines; long long logSeq = 0;
    void log(const std::string& level, const std::string& text);

    std::mutex m;                                          // guards everything below
    std::string busy; std::vector<std::pair<std::string, std::function<void()>>> queued;
    std::thread worker; Flag cancel;
    std::atomic<long long> pDone{0}, pTotal{0}; std::string pText;
    static bool isLoader(const std::string& n) { return n == "Connect" || n == "Load source" || n == "Load active server" || n == "Refresh servers"; }
    bool runTask(const std::string& name, std::function<void()> fn, bool queue = false);
    void taskMain(std::string name, std::function<void()> fn);
    void progress(long long d, long long t, const std::string& x);
    void join();
    std::string busyNow() { std::lock_guard<std::mutex> l(m); return busy; }

    // ---------------------------------------------------------------- the restore tools
    Api api; TokenStore store;
    Json me, app, lastReport; std::string snapLabel;
    std::shared_ptr<const Json> snapP;                     // the loaded source (replaced as a whole, so readers never see half of it)
    std::shared_ptr<const Json> getSnap() { std::lock_guard<std::mutex> l(m); return snapP; }
    std::unique_ptr<Api> verifyApi; std::atomic<long long> rev{1};                 // rev goes up whenever something the pages show has changed
    std::vector<Json> guilds, targetChannels; bool targetLoaded = false;
    std::unique_ptr<CallbackServer> server;
    bool connected() { std::lock_guard<std::mutex> l(m); return me.isObj(); }
    std::string snapKey();
    void connectTask(); void loadSource(); void loadTarget();
    Json sourceOptions(); Json channelsView(const std::string& filter);
    Json membersView(const std::string& text, const std::string& status, size_t limit);
    std::vector<std::string> selectedMemberIds(); std::string preflight(const std::string& what);
    std::vector<std::string> includedChannelIds();
    std::string redirectProblem(); std::string verifyLink(); bool verifyPublic();
    bool startVerify(); void stopVerify(); bool verifyRunning() { return server && server->running(); }
    std::string memberStatus(const Json& m);
    Json allMembers();
    long long mcRev = -1, mcVals[3] = {0, 0, 0};
    void memberCounts(long long out[3]);                  // [ticked and verified, verified, everybody]

    // ---------------------------------------------------------------- licence, news, bans, updates
    std::unique_ptr<Updater> updater;
    Json news; std::set<std::string> seen; bool newsReachable = true; double lastPoll = 0, lastUpdateCheck = 0;
    UpdateInfo upd; bool updChecking = false, updInstalling = false; std::string updError, updProgress, updInstalled;
    Json licCache; double licAt = 0;
    Json licenseStatus(bool fresh = false);
    void loadSeen(); void saveSeen();
    void checkBan(bool log = true);
    std::mutex pollMu;                                     // news / ban / update polling runs one at a time
    void poll(bool forceUpdate);
    Json checkUpdate(bool manual);
    Json installUpdate();
    Json updateView();

    // ---------------------------------------------------------------- owner panel
    owner::OwnerConfig ownerCfg; bool ownerLoaded = false; std::string ownerProblem;
    std::vector<std::string> ownerLog; bool ownerKeyOk = false; std::string ownerPub; std::atomic<bool> ownerBusy{false};
    void ownerSay(const std::string& s);
    void loadOwner();
    std::unique_ptr<owner::Kit> kit();
    bool ownerVisible();
    Json ownerState();

    // ---------------------------------------------------------------- background polling
    std::thread poller; std::atomic<bool> stop{false}; std::mutex pm; std::condition_variable pcv;
    // ---------------------------------------------------------------- the job pool for async()
    std::mutex jm; std::condition_variable jcv; std::deque<std::function<void()>> jobs; std::vector<std::thread> pool; bool poolStop = false;
    std::mutex dm; std::vector<std::function<void()>> doneQ;
    Json invoke(const std::string& name, const Json& params);
    Json cachedState; double stateAt = 0; std::mutex sm;
    bool shut = false;
};

// small helpers used by every ctl_*.cpp
std::string pstr(const Json& p, const char* k, size_t max = 4000);
bool pbool(const Json& p, const char* k, bool d = false);
long long pint(const Json& p, const char* k, long long d, long long lo, long long hi);

}  // namespace vg
