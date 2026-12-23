// uirig.h - runs the real Vanguard window (src/ui) with no screen: a simulated clock, mouse and keyboard, on
// top of the same fake Discord/GitHub the controller tests use. A test clicks things by the ids the widgets
// register (click("nav.members")), types into inputs, and checks what was drawn (seen("Connect your bot")).
#pragma once
#include <algorithm>
#include <set>
#include "imgui.h"
#include "../t.h"
#include "../ctlrig.h"
#include "../fake_voice.h"
#include "../../src/ui/app.h"
#include "../../src/ui/pages.h"
#include "../../src/ui/theme.h"

namespace uirig {
using namespace vg;

// fonts are built once for the whole test run
inline ImFontAtlas* sharedAtlas() {
    static ImFontAtlas* a = nullptr;
    if (!a) {
        a = new ImFontAtlas();
        ImGuiContext* tmp = ImGui::CreateContext(a);
        LoadFonts(1.f);
        unsigned char* px;
        int w, h;
        a->GetTexDataAsRGBA32(&px, &w, &h);
        ImGui::DestroyContext(tmp);
    }
    return a;
}

/// guild "1" "Test Server" the way the bot tests have it: owner 10, bot 900 (admin role 60), mod 11, alice 21
/// / bob 22 (role 70), boss 23 (role 80)
inline void seedModGuild(fake::Discord& d) {
    d.addGuild("1", "Test Server", "10");
    d.addRole("1", "50", "Mod", 5,
              std::to_string((1ULL << 40) | (1ULL << 1) | (1ULL << 2) | (1ULL << 13) | (1ULL << 27) |
                             (1ULL << 10) | (1ULL << 11)));
    d.addRole("1", "60", "Vanguard", 10, "8");
    d.addRole("1", "70", "Member", 1, "0");
    d.addRole("1", "80", "Boss", 20, "0");
    d.addChannel("1", "100", "general", 0, "", 1);
    d.addChannel("1", "101", "modlog", 0, "", 2);
    d.addChannel("1", "102", "Voice", 2, "", 3);
    d.addChannel("1", "103", "Info", 4, "", 0);
    d.addMember("1", "10", "owner");
    d.addMember("1", "900", "RestoreBot", {"60"}, true);
    d.addMember("1", "11", "modguy", {"50"});
    d.addMember("1", "21", "alice", {"70"});
    d.addMember("1", "22", "bob", {"70"}, false, "Bobby");
    d.addMember("1", "23", "boss", {"80"});
}

/// a second computer: a customer's copy of Vanguard talking to the same fake GitHub as the owner's window
struct Customer {
    Config cfg;
    Platform plat;
    ControllerOptions opt;
    std::string dir, home, exe;
    std::unique_ptr<Controller> c;
    std::vector<std::string> restarts;

    Customer(crig::Rig& r, const std::string& name, const std::string& machine)
        : cfg(r.td.file(name + ".json")) {
        dir = r.td.file(name + "_app");
        home = r.td.file(name + "_data");
        makeDirs(dir);
        exe = pathJoin(dir, "Vanguard.exe");
        writeFile(exe, orig::fakeExe("12.2.3"));
        plat.exeDir = dir;
        plat.exePath = exe;
        plat.restart = [this](const std::string& p) {
            restarts.push_back(p);
            return true;
        };
        opt = r.opt;
        opt.machineId = machine;
        opt.legacyActivations = r.td.file(name + "_legacy.json");
        opt.threads = false;
        c.reset(new Controller(&r.net, &cfg, home, plat, opt));
    }

    Json call(const std::string& n, const Json& p = Json::object()) { return c->call(n, p); }

    Json st() { return c->state(); }
};

struct Ui {
    crig::Rig r;
    std::unique_ptr<App> app;
    ImGuiContext* ctx = nullptr;
    float W = 1280.f, H = 800.f;
    ImVec2 mouse{-100.f, -100.f};
    bool down = false;
    long long frames = 0;
    // canned answers for the file chooser, by dialog title
    std::map<std::string, std::string> picks;
    std::vector<std::string> pickAsked;
    std::set<std::string> dups;
    std::string clip;
    std::vector<std::string> missing;

    /// seed = the standard old/new servers; pages = start the app right away
    explicit Ui(bool seed = true) : r(seed, false) {
        r.plat.pickFile = [this](const std::string& title, const std::string&) {
            pickAsked.push_back(title);
            auto it = picks.find(title);
            return it == picks.end() ? std::string() : it->second;
        };
        r.plat.pickFolder = [this](const std::string& title) {
            pickAsked.push_back(title);
            auto it = picks.find(title);
            return it == picks.end() ? std::string() : it->second;
        };
        r.plat.saveFile = [this](const std::string& title, const std::string& name) {
            pickAsked.push_back(title);
            auto it = picks.find(title);
            return it == picks.end() ? std::string() : it->second;
            (void)name;
        };
        r.boot();
        if (seed)
            r.seedLogins();
        ctx = ImGui::CreateContext(sharedAtlas());
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        // a clipboard of its own: tests run side by side and must not touch the real one
        io.ClipboardUserData = &clip;
        io.SetClipboardTextFn = [](void* c, const char* t) {
            *(std::string*)c = t;
        };
        io.GetClipboardTextFn = [](void* c) {
            return ((std::string*)c)->c_str();
        };
        io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
        io.DisplaySize = ImVec2(W, H);
        ApplyTheme("crimson");
        ApplyShape("classic");
        CaptureText(true);
        app.reset(new App(*r.c));
        app->Init();
    }

    ~Ui() {
        app.reset();
        CaptureText(false);
        ImGui::DestroyContext(ctx);
    }

    // Time
    void frame() {
        ImGuiIO& io = ImGui::GetIO();
        io.DeltaTime = 1.f / 60.f;
        io.DisplaySize = ImVec2(W, H);
        io.AddMousePosEvent(mouse.x, mouse.y);
        io.AddMouseButtonEvent(0, down);
        ImGui::NewFrame();
        app->Frame(ImVec2(W, H));
        ImGui::Render();
        for (const std::string& d : DebugPoints().dups)
            dups.insert(d);
        frames++;
    }

    void run(int n) {
        for (int i = 0; i < n; i++)
            frame();
    }

    void secs(double s) { run((int)(s * 60.0 + 0.5)); }

    /// frames until nothing is running in the background, then a few more so what arrived gets drawn
    bool settle(int maxMs = 8000) {
        long long end = nowMs() + maxMs;
        while (nowMs() < end) {
            frame();
            if (!r.c->pending() && r.c->state()["busy"].asStr().empty()) {
                run(6);
                if (!r.c->pending())
                    return true;
            }
            sleepMs(2);
        }
        return false;
    }

    /// like settle(), but also lets a page's own background answers (several in a row) arrive
    void idle(int rounds = 3) {
        for (int i = 0; i < rounds; i++) {
            settle();
        }
    }

    // Looking
    bool has(const std::string& id) { return DebugPoints().count(id) > 0; }

    bool seen(const std::string& part) { return TextSeen(part); }

    ImVec2 at(const std::string& id) {
        auto it = DebugPoints().find(id);
        return it == DebugPoints().end() ? ImVec2(-1.f, -1.f) : it->second;
    }

    Json st() { return r.c->state(); }

    Page page() const { return app->Current(); }

    // Doing
    void go(Page p) {
        app->GoTo(p);
        secs(0.4);
        settle();
    }

    /// scrolls the sidebar or the page (whichever holds the widget) until the widget is on screen
    bool reveal(const std::string& id) {
        for (int i = 0; i < 80; i++) {
            if (!has(id))
                frame();
            if (!has(id))
                return false;
            ImVec2 p = at(id);
            if (p.y >= 8.f && p.y <= H - 8.f && p.x >= 0.f && p.x <= W)
                return true;
            mouse = ImVec2(p.x < 236.f ? 110.f : 236.f + (W - 236.f) * 0.5f, H * 0.5f);
            frame();
            ImGui::GetIO().AddMouseWheelEvent(0.f, p.y > H * 0.5f ? -3.f : 3.f);
            frame();
            frame();
        }
        return false;
    }

    /// clicks the widget with this id. If it isn't on screen the test records a failure that names it.
    bool click(const std::string& id, bool wait = true) {
        if (!has(id))
            frame();
        if (!has(id) || !reveal(id)) {
            missing.push_back(id);
            std::printf("  UI: no widget \"%s\" on %s\n", id.c_str(), PageKey(app->Current()));
            tt::failures()++;
            return false;
        }
        mouse = at(id);
        frame();
        frame();
        down = true;
        frame();
        down = false;
        frame();
        if (wait)
            settle();
        return true;
    }

    /// the point is clicked on if it is there; returns false (no failure) when it is not
    bool clickIf(const std::string& id) {
        if (!has(id))
            frame();
        if (!has(id))
            return false;
        return click(id);
    }

    void clickAt(ImVec2 p) {
        mouse = p;
        frame();
        frame();
        down = true;
        frame();
        down = false;
        frame();
        settle();
    }

    void type(const std::string& id, const std::string& text, bool replace = true) {
        if (!click(id, false))
            return;
        ImGuiIO& io = ImGui::GetIO();
        if (replace) {
            io.AddKeyEvent(ImGuiMod_Ctrl, true);
            io.AddKeyEvent(ImGuiKey_A, true);
            frame();
            io.AddKeyEvent(ImGuiKey_A, false);
            io.AddKeyEvent(ImGuiMod_Ctrl, false);
            frame();
        }
        // select-all + Delete = empty the field
        if (replace && text.empty()) {
            key(ImGuiKey_Delete);
            return;
        }
        io.AddInputCharactersUTF8(text.c_str());
        frame();
        frame();
    }

    void key(ImGuiKey k) {
        ImGuiIO& io = ImGui::GetIO();
        io.AddKeyEvent(k, true);
        frame();
        io.AddKeyEvent(k, false);
        frame();
    }

    /// press Enter in whatever input has focus
    void enter() {
        key(ImGuiKey_Enter);
        settle();
    }

    /// leaves any input (click on empty space)
    void blur() { clickAt(ImVec2(W - 4.f, H - 4.f)); }

    /// clicks the primary button of an open dialog ("OK" / "Save" / ...)
    void dialogOk() { click("dlg.ok"); }

    void dialogCancel() { click("dlg.cancel"); }

    bool dialogOpen() { return ui::DialogOpen(); }

    // The world behind the window

    // A moderation server (Ui u(false); u.modServer();)
    void modServer(bool premium = true) {
        seedModGuild(r.d);
        if (premium)
            r.call("app.activate", jobj({{"key", license::makeKey(orig::kSeed, 1, 0, 0, 7, 0)}}));
        r.cfg.secretSet("bot_token", r.d.botToken);
        r.call("app.connect");
        settle();
        r.c->engine().ensureGuild("1");
    }

    /// a bot that is really online, alice in the voice channel, and a folder with songs. After modServer().
    void band(fake::Voice& v) {
        app.reset();
        r.opt.engine.threads = true;
        r.opt.engine.gatewayRecvMs = 10;
        r.opt.engine.openAudio = [](const std::string&, std::string&) {
            return fake::tone(440, 214);
        };
        r.boot();
        app.reset(new App(*r.c));
        app->Init();
        r.d.voice = &v;
        r.call("app.connect");
        r.d.deliver("{\"op\":10,\"d\":{\"heartbeat_interval\":45000}}");
        r.call("start");
        r.d.deliver(jobj({{"op", 0},
                          {"t", "READY"},
                          {"s", 1},
                          {"d", jobj({{"session_id", "s"},
                                      {"resume_gateway_url", "wss://resume.test"},
                                      {"user", jobj({{"id", "900"}, {"username", "RestoreBot"}})},
                                      {"application", jobj({{"id", "111222333444555666"}})}})}})
                        .dump());
        for (int i = 0; i < 500 && r.c->engine().gatewayState() != "online"; i++)
            sleepMs(10);
        r.c->engine().ensureGuild("1");
        r.d.voiceState("21", "102");
        for (int i = 0; i < 500 && r.c->engine().cache.inVoice("1", "102").empty(); i++)
            sleepMs(10);
        makeDirs(r.td.file("Music"));
        for (const char* n :
             {"Autumn Walk", "Blue Hour", "City Lights", "Late Train", "Open Sky", "Paper Planes"})
            writeFile(pathJoin(r.td.file("Music"), std::string(n) + ".mp3"), "x");
        r.c->engine().music.setFolder(r.td.file("Music"));
        r.c->engine().music.addStation("Night Radio", "https://radio.test/night");
        settle();
    }

    /// somebody says something in the server: it lands in the fake's history and reaches the bot like a live
    /// message
    Json say(const std::string& uid, const std::string& text, const std::string& cid = "100",
             double ageSec = 0) {
        Json m;
        {
            std::lock_guard<std::recursive_mutex> l(r.d.mu);
            Json mem = r.d.guilds["1"].members[uid];
            static unsigned long long n = 0;
            unsigned long long ms = (unsigned long long)((nowSec() - ageSec) * 1000.0) - 1420070400000ULL;
            m = jobj({{"id", std::to_string((ms << 22) | (++n & 0x3FFFFF))},
                      {"guild_id", "1"},
                      {"channel_id", cid},
                      {"author", mem["user"]},
                      {"member",
                       jobj({{"roles", mem["roles"]}, {"joined_at", "2024-01-02T03:04:05.000000+00:00"}})},
                      {"content", text},
                      {"timestamp", isoUtc()},
                      {"mentions", Json::array()},
                      {"mention_roles", Json::array()},
                      {"attachments", Json::array()},
                      {"embeds", Json::array()}});
            r.d.messages[cid].push_back(m);
        }
        r.c->engine().dispatch("MESSAGE_CREATE", m);
        return m;
    }

    Json member(const std::string& uid) {
        std::lock_guard<std::recursive_mutex> l(r.d.mu);
        auto it = r.d.guilds["1"].members.find(uid);
        return it == r.d.guilds["1"].members.end() ? Json() : it->second;
    }

    bool banned(const std::string& uid) {
        std::lock_guard<std::recursive_mutex> l(r.d.mu);
        return r.d.guilds["1"].bans.count(uid) > 0;
    }

    size_t history(const std::string& cid) {
        std::lock_guard<std::recursive_mutex> l(r.d.mu);
        return r.d.messages[cid].size();
    }

    void connect() {
        r.cfg.secretSet("bot_token", r.d.botToken);
        click("nav.connect");
        settle();
        r.call("app.connect");
        settle();
    }

    int toasts() { return 0; }

    std::string logs() {
        std::string s;
        for (const auto& l : r.c->logLines(1000))
            s += l.text + "\n";
        return s;
    }
};

}  // namespace uirig
