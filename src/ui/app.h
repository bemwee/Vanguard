// app.h - the Vanguard window: sidebar, pages, dialogs, toasts. Talks to the program only through a
// Controller (src/app).
#pragma once
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "../app/controller.h"
#include "kit.h"

namespace vg {

enum class Page {
    Dashboard,
    Connect,
    Channels,
    Members,
    Verify,
    Backups,
    Activity,
    Moderation,
    ModTools,
    Cases,
    AntiRaid,
    AutoMod,
    ModButtons,
    Slash,
    EventLog,
    AntiNuke,
    Tickets,
    Reports,
    SelfRoles,
    Replies,
    Schedule,
    Names,
    Streamer,
    Staff,
    Bulk,
    Insights,
    Music,
    Levels,
    Giveaways,
    Rooms,
    Chat,
    SrvChannels,
    SrvMembers,
    Logs,
    Database,
    Bots,
    Profile,
    Presence,
    Modules,
    Customize,
    Info,
    Settings,
    License,
    News,
    Updates,
    Owner,
    Count
};
// "dashboard", "modtools" ... (also the ids of the sidebar entries: "nav.<key>")
const char* PageKey(Page p);

class App;

/// a value asked from the controller on a background thread (cases, members, ...)
struct Fetch {
    struct Box {
        Json data;
        bool loading = false, loaded = false;
        std::string error, key, doneKey;
        double at = -10;
    };

    std::shared_ptr<Box> b = std::make_shared<Box>();

    bool loading() const { return b->loading; }

    bool loaded() const { return b->loaded; }

    // data for exactly this key has arrived
    bool Ready(const std::string& key) const { return b->loaded && b->doneKey == key; }

    const Json& data() const { return b->data; }

    // for instant local changes (a tick) before the next refresh arrives
    Json& mut() { return b->data; }

    const std::string& error() const { return b->error; }

    // starts now (ignored while one is already running)
    void Load(App& a, const std::string& action, const Json& params, const std::string& key = "");
    // starts when `key` is new; true once there is data
    bool Ensure(App& a, const std::string& action, const Json& params, const std::string& key);

    void Reset() { b = std::make_shared<Box>(); }
};

struct PageBase {
    virtual ~PageBase() = default;

    // every time the page is opened
    virtual void Show(App&) {}

    // every frame
    virtual void Draw(App&) = 0;
};

class App {
public:
    explicit App(Controller& c);
    ~App();
    // after the fonts are loaded
    void Init();
    // once per frame, between NewFrame() and Render()
    void Frame(ImVec2 display);
    void GoTo(Page p);

    Page Current() const { return page_; }

    bool QuitRequested() const { return quit_; }

    void RequestQuit() { quit_ = true; }

    // For pages
    Controller& C() { return c_; }

    const Json& St() const { return st_; }

    /// runs an action in the background; errors become a red toast, `toast` (or the action's own "text") a
    /// green one. ok() gets the result.
    void Do(const std::string& action, const Json& params = Json::object(),
            std::function<void(const Json&)> ok = nullptr, const std::string& toast = "");

    // the server chosen for the bot pages ("" = none)
    std::string Gid() const { return gid_; }

    void SetGid(const std::string& g);

    // (id, name)
    const std::vector<std::pair<std::string, std::string>>& BotGuilds() const { return botGuilds_; }

    void RefreshGuilds();

    // after a saved copy was added or removed
    void RefreshSources() { srcRev_++; }

    /// a file chooser (Windows: the standard dialog; tests: a canned answer). Empty string = cancelled.
    /// filter like "*.json;*.csv".
    std::string PickFile(const char* title, const char* filter, bool save = false,
                         const char* suggested = "");
    std::string PickFolder(const char* title);
    // the "Server" row at the top of the bot pages. true when no server is usable yet (the page should stop)
    bool ServerBar(const char* idPrefix, bool withBotButton = true);
    // Source / Target pickers at the top of the restore pages
    void RestoreBar();
    // start/stop the moderation bot
    void BotButton(bool big = false);

    float ContentWidth() const { return contentW_; }

private:
    void DrawSidebar(ImVec2 display);
    void DrawContent(ImVec2 display);
    void DrawBanned(ImVec2 display);
    void DrawUpdateBanner();
    Controller& c_;
    Json st_;
    bool navFollow_ = true;
    Page page_ = Page::Dashboard;
    std::vector<std::unique_ptr<PageBase>> pages_;
    float pageT_ = 1.f, contentW_ = 800.f;
    bool quit_ = false;
    std::string appliedTheme_, appliedShape_;
    // "connect your account?" was shown since the program started
    bool asked_ = false;
    bool motion_ = true;
    // sidebar groups the person folded away ("restore", "server", ...)
    std::set<std::string> folded_;
    std::string gid_;
    std::vector<std::pair<std::string, std::string>> botGuilds_;
    Fetch guildFetch_, botStatus_;
    std::vector<std::string> srcIds_, tgtIds_, srcLabels_, tgtLabels_;
    Fetch srcOptions_;
    long long srcRev_ = -1;
};

}  // namespace vg
