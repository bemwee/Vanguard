// controller.h - everything the app DOES, with no screen code in it. The window (ImGui pages) only calls this.
//
// Slow work (Discord, GitHub) runs on background threads and reports back through callbacks that are run on the UI thread by pump(),
// so the window never freezes. Every action has a name ("app.connect", "cases", "owner.publish", ...) and takes/returns plain JSON, which
// is also how the tests drive the whole app without a screen.
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include "../core/version.h"
#include "../core/bot.h"
#include "../core/config.h"
#include "../core/license.h"
#include "../core/licensestate.h"
#include "../core/oauth.h"
#include "../core/ownerkit.h"
#include "../core/remote.h"
#include "../core/restore.h"
#include "../core/updater.h"

namespace vg {

/// What only the operating system can do. Windows fills these in; the tests fill in fakes. Every hook is optional.
struct Platform {
    std::string exePath, exeDir;                                                  // the running Vanguard.exe
    std::function<bool(const std::string& url)> openUrl;                          // in the web browser
    std::function<bool(const std::string& path)> openPath;                        // a file or folder, in Explorer
    std::function<std::string(const std::string& title, const std::string& filter)> pickFile;      // "" = cancelled
    std::function<std::string(const std::string& title, const std::string& name)> saveFile;        // "" = cancelled
    std::function<bool(const std::string& exePath)> restart;                      // starts the program again (the caller then closes the window)
};

struct ControllerOptions {
    EngineOptions engine;
    std::string repo = owner::kDefaultRepo;                                       // where releases, news and the ban list live
    std::string publicKeyHex = license::kPublicKeyHex;                            // tests use their own pair
    std::string version = VG_VERSION;
    std::string machineId;                                                        // empty = work it out from this computer
    bool threads = true;                                                          // background polling (news, bans, updates); false in tests
    double pollSeconds = 120;
    std::string legacyActivations;                                                // "" = %APPDATA%\Vanguard\activations.json on Windows
    std::string githubApi = "https://api.github.com", rawBase = "https://raw.githubusercontent.com";
};

class Controller {
public:
    struct Result { bool ok = true; Json data; std::string error; };
    using Done = std::function<void(const Result&)>;

    Controller(Net* net, Config* cfg, const std::string& home, const Platform& plat = Platform(), const ControllerOptions& opt = ControllerOptions());
    ~Controller();

    // ---- calling
    /// Runs one action right here (throws UserError / ApiError for things the person can fix).
    Json call(const std::string& name, const Json& params = Json::object());
    /// Runs it on a background thread; `done` is called from pump() on the UI thread.
    void async(const std::string& name, const Json& params, Done done);
    void pump();                                                                  // UI thread, once per frame
    bool pending() const { return pending_.load() > 0; }
    /// tests: runs until every background action and the running task are finished
    bool settle(int maxMs = 15000);
    static std::vector<std::string> actionNames();

    // ---- state for the screen (cheap, thread-safe)
    Json state();
    std::string machineId() const { return machine_; }

    // ---- logs of the restore tools
    struct LogLine { long long seq; std::string ts, level, text; };
    std::vector<LogLine> logLines(size_t max = 300) const;
    void log(const std::string& level, const std::string& text);

    // ---- pieces the screen may use directly
    Engine& engine() { return *engine_; }
    Config& config() { return *cfg_; }
    LicenseState& license() { return *lic_; }
    const Platform& platform() const { return plat_; }
    std::string home() const { return home_; }
    std::string bannedMessage() const { std::lock_guard<std::mutex> l(mu_); return banned_; }
    void pollNow(bool forceUpdateCheck = false);                                  // news + bans + update (what the background thread does)
    void shutdown();

    // internal use by the action table (kept public so the table can live in controller.cpp as plain functions)
    struct Impl;
    Impl* impl() { return impl_.get(); }

private:
    friend struct Impl;
    Net* net_; Config* cfg_; std::string home_; Platform plat_; ControllerOptions opt_; std::string machine_;
    std::unique_ptr<Engine> engine_; std::unique_ptr<LicenseState> lic_;
    mutable std::mutex mu_; std::string banned_; std::string banNote_;
    std::atomic<int> pending_{0};
    std::unique_ptr<Impl> impl_;
};

}  // namespace vg
