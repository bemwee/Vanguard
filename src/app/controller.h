// controller.h - everything the app DOES, with no screen code in it. The window (ImGui pages) only calls
// this.
//
// Slow work (Discord, GitHub) runs on background threads and reports back through callbacks that are run on
// the UI thread by pump(), so the window never freezes. Every action has a name ("app.connect", "cases",
// "owner.publish", ...) and takes/returns plain JSON, which is also how the tests drive the whole app without
// a screen.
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
#include "accounts.h"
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

/// What only the operating system can do. Windows fills these in; the tests fill in fakes. Every hook is
/// optional.
struct Platform {
    // the running Vanguard.exe
    std::string exePath, exeDir;
    // in the web browser
    std::function<bool(const std::string& url)> openUrl;
    // a file or folder, in Explorer
    std::function<bool(const std::string& path)> openPath;
    // "" = cancelled
    std::function<std::string(const std::string& title, const std::string& filter)> pickFile;
    // "" = cancelled
    std::function<std::string(const std::string& title, const std::string& name)> saveFile;
    // "" = cancelled
    std::function<std::string(const std::string& title)> pickFolder;
    // starts the program again (the caller then closes the window)
    std::function<bool(const std::string& exePath)> restart;
    /// a PNG / JPEG / GIF / WebP file's contents -> w x h pixels, 4 bytes each (red, green, blue, alpha)
    std::function<bool(const std::string& file, int w, int h, std::string& pixels)> decodeImage;
};

struct ControllerOptions {
    EngineOptions engine;
    // where releases, news and the ban list live
    std::string repo = owner::kDefaultRepo;
    // tests use their own pair
    std::string publicKeyHex = license::kPublicKeyHex;
    std::string version = VG_VERSION;
    // empty = work it out from this computer
    std::string machineId;
    // background polling (news, bans, updates); false in tests
    bool threads = true;
    double pollSeconds = 120;
    SignInIds signIn = builtInIds();
    // offer "Continue with Discord / Google" when the program starts
    bool askSignIn = false;
    // "" = %APPDATA%\Vanguard\activations.json on Windows
    std::string legacyActivations;
    std::string githubApi = "https://api.github.com", rawBase = "https://raw.githubusercontent.com";
};

class Controller {
public:
    struct Result {
        bool ok = true;
        Json data;
        std::string error;
    };

    using Done = std::function<void(const Result&)>;

    Controller(Net* net, Config* cfg, const std::string& home, const Platform& plat = Platform(),
               const ControllerOptions& opt = ControllerOptions());
    ~Controller();

    // Calling
    /// Runs one action right here (throws UserError / ApiError for things the person can fix).
    Json call(const std::string& name, const Json& params = Json::object());
    /// Runs it on a background thread; `done` is called from pump() on the UI thread.
    void async(const std::string& name, const Json& params, Done done);
    // UI thread, once per frame
    void pump();

    bool pending() const { return pending_.load() > 0; }

    /// tests: runs until every background action and the running task are finished
    bool settle(int maxMs = 15000);
    static std::vector<std::string> actionNames();

    // State for the screen (cheap, thread-safe)
    Json state();

    std::string machineId() const { return machine_; }

    // Logs of the restore tools
    struct LogLine {
        long long seq;
        std::string ts, level, text;
    };

    std::vector<LogLine> logLines(size_t max = 300) const;
    void log(const std::string& level, const std::string& text);

    // Pieces the screen may use directly
    Engine& engine() { return *engine_; }

    Config& config() { return *cfg_; }

    LicenseState& license() { return *lic_; }

    const Platform& platform() const { return plat_; }

    std::string home() const { return home_; }

    std::string bannedMessage() const {
        std::lock_guard<std::mutex> l(mu_);
        return banned_;
    }

    // news + bans + update (what the background thread does)
    void pollNow(bool forceUpdateCheck = false);
    void shutdown();

    // internal use by the action table (kept public so the table can live in controller.cpp as plain
    // functions)
    struct Impl;

    Impl* impl() { return impl_.get(); }

private:
    friend struct Impl;
    Net* net_;
    Config* cfg_;
    std::string home_;
    Platform plat_;
    ControllerOptions opt_;
    std::string machine_;
    // the engine asks it, so it goes last
    std::unique_ptr<LicenseState> lic_;
    std::unique_ptr<Engine> engine_;
    mutable std::mutex mu_;
    std::string banned_;
    std::string banNote_;
    std::atomic<int> pending_{0};
    std::unique_ptr<Impl> impl_;
};

}  // namespace vg
