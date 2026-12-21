// app.h - the Vanguard window: sidebar, pages, dialogs, toasts. Talks to the program only through a Controller (src/app).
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
    Dashboard, Connect, Channels, Members, Verify, Backups, Activity,
    Moderation, ModTools, Cases, AntiRaid, AutoMod, ModButtons, Slash,
    EventLog, AntiNuke, Tickets, Reports, SelfRoles, Replies, Schedule, Names, Bulk, Insights,
    Chat, SrvChannels, SrvMembers, Logs, Database,
    Bots, Profile, Presence, Modules, Customize,
    Settings, License, News, Updates, Owner, Count
};
const char* PageKey(Page p);                      // "dashboard", "modtools" ... (also the ids of the sidebar entries: "nav.<key>")

class App;

/// a value asked from the controller on a background thread (cases, members, ...)
struct Fetch {
    struct Box { Json data; bool loading = false, loaded = false; std::string error, key, doneKey; double at = -10; };
    std::shared_ptr<Box> b = std::make_shared<Box>();
    bool loading() const { return b->loading; }
    bool loaded() const { return b->loaded; }
    bool Ready(const std::string& key) const { return b->loaded && b->doneKey == key; }   // data for exactly this key has arrived
    const Json& data() const { return b->data; }
    Json& mut() { return b->data; }                  // for instant local changes (a tick) before the next refresh arrives
    const std::string& error() const { return b->error; }
    void Load(App& a, const std::string& action, const Json& params, const std::string& key = "");     // starts now (ignored while one is already running)
    bool Ensure(App& a, const std::string& action, const Json& params, const std::string& key);        // starts when `key` is new; true once there is data
    void Reset() { b = std::make_shared<Box>(); }
};

struct PageBase {
    virtual ~PageBase() = default;
    virtual void Show(App&) {}                    // every time the page is opened
    virtual void Draw(App&) = 0;                  // every frame
};

class App {
public:
    explicit App(Controller& c);
    ~App();
    void Init();                                  // after the fonts are loaded
    void Frame(ImVec2 display);                   // once per frame, between NewFrame() and Render()
    void GoTo(Page p);
    Page Current() const { return page_; }
    bool QuitRequested() const { return quit_; }
    void RequestQuit() { quit_ = true; }

    // ---- for pages
    Controller& C() { return c_; }
    const Json& St() const { return st_; }
    /// runs an action in the background; errors become a red toast, `toast` (or the action's own "text") a green one. ok() gets the result.
    void Do(const std::string& action, const Json& params = Json::object(), std::function<void(const Json&)> ok = nullptr, const std::string& toast = "");
    std::string Gid() const { return gid_; }      // the server chosen for the bot pages ("" = none)
    void SetGid(const std::string& g);
    const std::vector<std::pair<std::string, std::string>>& BotGuilds() const { return botGuilds_; }   // (id, name)
    void RefreshGuilds();
    void RefreshSources() { srcRev_++; }          // after a saved copy was added or removed
    /// a file chooser (Windows: the standard dialog; tests: a canned answer). Empty string = cancelled. filter like "*.json;*.csv".
    std::string PickFile(const char* title, const char* filter, bool save = false, const char* suggested = "");
    bool ServerBar(const char* idPrefix, bool withBotButton = true);        // the "Server" row at the top of the bot pages. true when no server is usable yet (the page should stop)
    void RestoreBar();                                                       // Source / Target pickers at the top of the restore pages
    void BotButton(bool big = false);                                        // start/stop the moderation bot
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
    float pageT_ = 1.f, contentW_ = 800.f; bool quit_ = false;
    std::string appliedTheme_; bool motion_ = true;
    std::set<std::string> folded_;                 // sidebar groups the person folded away ("restore", "server", ...)
    std::string gid_;
    std::vector<std::pair<std::string, std::string>> botGuilds_;
    Fetch guildFetch_, botStatus_;
    std::vector<std::string> srcIds_, tgtIds_, srcLabels_, tgtLabels_; Fetch srcOptions_; long long srcRev_ = -1;
};

}  // namespace vg
