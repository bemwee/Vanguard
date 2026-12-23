// pages_app.cpp - Settings, License, News, Updates and the Owner panel
#include <algorithm>
#include <cmath>
#include <cstdio>
#include "../core/premium.h"
#include "pagekit.h"
#include "pages.h"

namespace vg {
namespace {
using namespace pg;

std::string SizeText(long long bytes) {
    char b[48];
    if (bytes >= 1024LL * 1024LL)
        std::snprintf(b, sizeof b, "%.1f MB", (double)bytes / (1024.0 * 1024.0));
    else
        std::snprintf(b, sizeof b, "%lld KB", std::max(1LL, bytes / 1024LL));
    return b;
}

void CopyText(const std::string& s, const char* what) {
    ImGui::SetClipboardText(s.c_str());
    Toast(std::string(what) + " copied.", true);
}

// Settings
struct Opt {
    const char* key;
    const char* title;
    const char* hint;
    bool def;
};

const Opt kOpts[] = {
    {"copy_roles", "Copy roles", "Create missing roles in the new server and give members their old ones.",
     true},
    {"copy_nicknames", "Copy nicknames", "Keep each member's old server nickname.", true},
    {"skip_bots", "Skip bots", "Bots can't be pulled across - they are left out.", true},
    {"only_verified", "Only verified members", "Only members who pressed Authorize can be added.", true},
    {"auto_snapshot", "Save a copy automatically",
     "Saves the old server every time it is read, so you can still restore if it's lost.", true},
    {"confirm_before_run", "Ask before running", "Show an \"are you sure?\" box before copying or pulling.",
     true},
    {"dry_run", "Dry run", "Show what would happen but change nothing. Great for a first try.", false},
};

struct Settings : PageBase {
    double delay = 1.1, delayAt = 0;
    bool dirty = false;

    void Show(App&) override { dirty = false; }

    void Draw(App& a) override {
        ui::Title("Settings", "Everything saves the moment you change it.");
        const Json& cfg = a.St()["cfg"];
        std::vector<float> w = ui::Columns(2, 16.f);
        ui::ColumnBegin(w[0]);
        if (ui::CardBegin("set.restore", "Restore options",
                          "How copying a server and pulling members behave.")) {
            for (const Opt& o : kOpts) {
                CfgSwitch(a, (std::string("set.opt.") + o.key).c_str(), o.title,
                          std::string("options.") + o.key, o.def, o.hint);
                ui::Gap(8.f);
            }
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin(
                "set.speed", "Speed",
                "Pause between members. Slower is safer - Discord limits how fast bots can add people.")) {
            double cur = CfgAt(cfg, "options.delay_seconds").asNum();
            if (cur <= 0)
                cur = 1.1;
            if (!dirty)
                delay = cur;
            static const double kSpeeds[4] = {0.5, 1.1, 2.0, 4.0};
            int idx = -1;
            for (int i = 0; i < 4; i++)
                if (std::fabs(cur - kSpeeds[i]) < 0.05)
                    idx = i;
            if (ui::Seg("set.speed", idx, {"Fast", "Normal", "Careful", "Very careful"}) && idx >= 0 &&
                idx < 4) {
                dirty = false;
                delay = kSpeeds[idx];
                a.Do("app.setCfg", jobj({{"key", "options.delay_seconds"}, {"value", kSpeeds[idx]}}));
            }
            ui::Gap(10.f);
            if (ui::Num("set.delay", "Or type your own (seconds, 0.3 to 30)", delay, 0.3, 30.0, 140.f)) {
                dirty = true;
                delayAt = ImGui::GetTime();
            }
            if (dirty && ImGui::GetTime() - delayAt > 0.8) {
                dirty = false;
                delay = std::max(0.3, std::min(30.0, delay));
                a.Do("app.setCfg", jobj({{"key", "options.delay_seconds"}, {"value", delay}}));
            }
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        if (ui::CardBegin("set.updates", "Updates")) {
            CfgSwitch(a, "set.opt.check_updates", "Look for new versions automatically",
                      "options.check_updates", true,
                      "Vanguard asks GitHub every few hours. Nothing is installed until you say so.");
            ui::Gap(10.f);
            if (ui::Btn("set.goupdates", "Open Updates", Icon::Download, BtnStyle::Ghost))
                a.GoTo(Page::Updates);
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("set.window", "Window")) {
            CfgSwitch(a, "set.fullscreen", "Fullscreen", "window.fullscreen", false,
                      "Also toggled with F11.");
            ui::Gap(8.f);
            CfgSwitch(a, "set.opt.hide_private", "Hide private things while I stream", "options.hide_private",
                      false, "License keys, the machine ID and folder names are not shown.");
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("set.data", "Your data", "Settings, saved copies, logins and reports live here:")) {
            ui::Mono(a.C().home());
            ui::Gap(10.f);
            if (ui::Btn("set.openfolder", "Open folder", Icon::Folder, BtnStyle::Ghost))
                a.Do("app.openPath", jobj({{"path", a.C().home()}}));
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("set.reset", "Reset settings", Icon::Restore, BtnStyle::Ghost)) {
                App* ap = &a;
                ui::Confirm(
                    "Reset settings?",
                    "Options go back to their defaults. Your token, servers, saved copies and keys are kept.",
                    "Reset", true,
                    [ap]() { ap->Do("app.resetSettings", Json::object(), nullptr, "Settings reset."); });
            }
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("set.about", "About")) {
            ui::Text("Vanguard v" + a.St()["version"].asStr() +
                         "  -  a Windows program written in C++. It runs on this computer only.",
                     col::textDim);
            ui::Gap(8.f);
            if (ui::Btn("set.privacy", "Privacy policy", Icon::Arrow, BtnStyle::Ghost))
                a.Do("app.openUrl",
                     jobj({{"url", "https://github.com/bemwee/Vanguard/blob/main/PRIVACY.md"}}));
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("set.terms", "Terms of use", Icon::Arrow, BtnStyle::Ghost))
                a.Do("app.openUrl", jobj({{"url", "https://github.com/bemwee/Vanguard/blob/main/TERMS.md"}}));
            ui::Gap(12.f);
            ui::Note("This computer's ID (needed if you ever contact the Vanguard team):", col::textMute);
            ui::Mono(a.St()["machine_id"].asStr(), col::text);
            ui::Gap(8.f);
            if (ui::Btn("set.copymachine", "Copy ID", Icon::Copy, BtnStyle::Ghost))
                CopyText(a.St()["machine_id"].asStr(), "ID");
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("set.quit", "Quit Vanguard", Icon::Close, BtnStyle::Ghost)) {
                App* ap = &a;
                ui::Confirm("Quit Vanguard?", "This stops the bot, the verify page and any running task.",
                            "Quit", true, [ap]() { ap->RequestQuit(); });
            }
        }
        ui::CardEnd();
        ui::ColumnEnd();
    }
};

// License
struct License : PageBase {
    std::string key;

    void Show(App&) override { key.clear(); }

    void Draw(App& a) override {
        const Json& L = a.St()["license"];
        bool active = L["active"].asBool();
        ui::Title("License", "Your plan and your key. Keys come from the Vanguard team.");
        if (ui::CardBegin("lic.plan", "Your plan")) {
            ui::Tag(L["badge"].asStr().empty() ? std::string("FREE") : L["badge"].asStr(),
                    active ? col::good : col::textDim, "lic.badge");
            ui::Gap(8.f);
            if (active) {
                ui::Text(L["title"].asStr().empty() ? L["tier"].asStr() : L["title"].asStr(), col::text,
                         F.mid);
                ui::Gap(4.f);
                ui::Note(L["lifetime"].asBool() ? std::string("Lifetime - it never runs out.")
                                                : ("Time left: " + L["left"].asStr()),
                         col::textDim);
                if (L["key_id"].isNumber())
                    ui::Note("Key number: " + std::to_string(L["key_id"].asInt()), col::textMute);
            } else {
                ui::Text("Free plan", col::text, F.mid);
                ui::Gap(4.f);
                ui::Note(
                    "Moderation, Auto Moderation, Anti-Raid, tickets, restore, music, Streamer Mode and more are free. A key adds what is listed below.",
                    col::textDim);
            }
            if (!L["error"].asStr().empty()) {
                ui::Gap(10.f);
                ui::Callout(L["error"].asStr(), 1);
            }
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("lic.activate", active ? "Use a different key" : "Activate a key",
                          "Paste it exactly as you got it. It starts with VNGD-.")) {
            bool go = ui::Input("lic.key", "Key", key, "VNGD-XXXXXX-XXXXXX-...", 0.f, ui::Hidden(), true);
            ui::Gap(8.f);
            if (ui::Btn("lic.activate", "Activate", Icon::Key) || (go && !trim(key).empty())) {
                std::string k = key;
                a.Do(
                    "app.activate", jobj({{"key", k}}), [this](const Json&) { key.clear(); },
                    "Key accepted.");
            }
            if (active) {
                ImGui::SameLine(0.f, 8.f);
                if (ui::Btn("lic.remove", "Remove my key", Icon::Close, BtnStyle::Ghost)) {
                    App* ap = &a;
                    ui::Confirm(
                        "Remove your key?",
                        "You go back to the free plan. You can paste the key again any time.", "Remove", true,
                        [ap]() { ap->Do("app.deactivate", Json::object(), nullptr, "Key removed."); });
                }
            }
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("lic.what", "What Premium adds")) {
            for (const premium::Feature& f : premium::features()) {
                ui::Text(f.name, col::text);
                ui::Nudge(-6.f);
                ui::Note(f.about, col::textDim);
                ui::Gap(4.f);
            }
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin(
                "lic.machine", "This computer",
                "Keys are checked on this computer, no account needed. If the team asks for your ID, send this:")) {
            ui::Mono(a.St()["machine_id"].asStr(), col::text);
            ui::Gap(8.f);
            if (ui::Btn("lic.copymachine", "Copy ID", Icon::Copy, BtnStyle::Ghost))
                CopyText(a.St()["machine_id"].asStr(), "ID");
        }
        ui::CardEnd();
    }
};

// News
ImU32 KindColour(const std::string& k) {
    if (k == "alert")
        return col::accentHi;
    if (k == "warn")
        return col::warn;
    if (k == "update")
        return col::good;
    return col::textDim;
}

std::string KindName(const std::string& k) {
    return k == "alert" ? "Important" : k == "warn" ? "Heads up" : k == "update" ? "Update" : "News";
}

struct News : PageBase {
    Fetch items;
    long long rev = 0;
    std::string selId;

    void Show(App&) override {
        items.Reset();
        selId.clear();
    }

    void Draw(App& a) override {
        ui::Title("News", "Messages from the Vanguard team.");
        const Json& nw = a.St()["news"];
        items.Ensure(a, "app.news", Json::object(),
                     std::to_string(rev) + "|" + std::to_string(nw["count"].asInt()) + "|" +
                         std::to_string(nw["unread"].asInt()));
        const std::vector<Json>& rows = items.data()["items"].arr();
        int unread = (int)items.data()["unread"].asInt();
        App* ap = &a;
        if (ui::Btn("news.refresh", "Check for news", Icon::Restore, BtnStyle::Ghost)) {
            Query(a, "app.news", jobj({{"refresh", true}}), [this](const Json&) { rev++; });
        }
        ImGui::SameLine(0.f, 8.f);
        if (ui::Btn("news.readall", "Mark all as read", Icon::Check, BtnStyle::Ghost, unread > 0))
            ap->Do("app.newsRead", jobj({{"all", true}}), [this](const Json&) { rev++; });
        ui::Gap(12.f);
        if (!items.loaded()) {
            ui::Text("Loading...", col::textMute);
            return;
        }
        if (rows.empty()) {
            ui::Callout(items.data()["reachable"].asBool()
                            ? "No messages yet. When the team posts something it shows up here."
                            : "I couldn't reach GitHub just now. Press \"Check for news\" to try again.",
                        items.data()["reachable"].asBool() ? 0 : 1);
            return;
        }
        int sel = -1;
        for (size_t i = 0; i < rows.size(); i++)
            if (rows[i]["id"].text() == selId)
                sel = (int)i;
        if (sel < 0) {
            sel = 0;
            selId = rows[0]["id"].text();
        }
        float lw = std::max(300.f, std::min(380.f, ui::Avail() * 0.4f)), rw = ui::Avail() - lw - 16.f;
        float h = ui::FillHeight(30.f, 260.f);
        ui::ColumnBegin(lw);
        ui::ListResult lr = ui::List(
            "news.list", (int)rows.size(), 72.f, h,
            [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                const Json& n = rows[(size_t)i];
                bool read = n["read"].asBool();
                float cx = mn.x + 22.f;
                if (!read)
                    dl->AddCircleFilled(ImVec2(cx, mn.y + 22.f), 5.f, Fade(col::accent), 12);
                Txt(dl, F.body, ImVec2(mn.x + 40.f, mn.y + 10.f), Fade(read ? col::textDim : col::text),
                    Fit(F.body, n["title"].asStr(), mx.x - mn.x - 56.f).c_str());
                Txt(dl, F.small, ImVec2(mn.x + 40.f, mn.y + 36.f), Fade(KindColour(n["kind"].asStr())),
                    KindName(n["kind"].asStr()).c_str());
                if (n["time"].asInt() > 0)
                    Txt(dl, F.small,
                        ImVec2(mn.x + 40.f + TextSz(F.small, KindName(n["kind"].asStr()).c_str()).x + 12.f,
                               mn.y + 36.f),
                        Fade(col::textMute), ui::Ago((double)n["time"].asInt()).c_str());
            },
            sel);
        ui::ColumnEnd();
        if (lr.clicked >= 0 && (size_t)lr.clicked < rows.size()) {
            const Json& n = rows[(size_t)lr.clicked];
            selId = n["id"].text();
            sel = lr.clicked;
            if (!n["read"].asBool())
                ap->Do("app.newsRead", jobj({{"id", n["id"].text()}}), [this](const Json&) { rev++; });
        }
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(rw);
        const Json& n = rows[(size_t)sel];
        if (ui::CardBegin("news.detail")) {
            ui::Tag(KindName(n["kind"].asStr()), KindColour(n["kind"].asStr()), "news.kind");
            if (n["time"].asInt() > 0) {
                ImGui::SameLine(0.f, 10.f);
                ui::Note(ui::When((double)n["time"].asInt()), col::textMute);
            }
            ui::Gap(8.f);
            ui::Text(n["title"].asStr(), col::text, F.mid);
            ui::Gap(8.f);
            ui::Text(n["body"].asStr(), col::textDim);
        }
        ui::CardEnd();
        ui::ColumnEnd();
    }
};

// Updates
struct Updates : PageBase {
    void Draw(App& a) override {
        const Json& u = a.St()["update"];
        bool avail = u["available"].asBool(), installing = u["installing"].asBool(),
             checking = u["checking"].asBool();
        std::string installed = u["installed"].asStr(), ver = u["version"].asStr();
        ui::Title(
            "Updates",
            "Vanguard checks GitHub for new versions. Each one is checked against the team's signature before it is installed.");
        if (ui::CardBegin("up.main", ("You have Vanguard v" + u["current"].asStr()).c_str())) {
            std::string status = !installed.empty() ? "Restart to finish"
                                 : installing       ? "Installing..."
                                 : checking         ? "Checking..."
                                 : avail            ? ("Version " + ver + " is available")
                                                    : "Up to date";
            ImU32 sc = !installed.empty() ? col::good : avail ? col::accentHi : col::good;
            if (installing || checking)
                sc = col::warn;
            ui::Tag(status, sc, "up.status");
            if (u["last_check"].asNum() > 0) {
                ImGui::SameLine(0.f, 10.f);
                ui::Note("Last checked " + ui::Ago(u["last_check"].asNum()), col::textMute);
            }
            ui::Gap(10.f);
            if (!u["error"].asStr().empty()) {
                ui::Callout(u["error"].asStr(), 2);
                ui::Gap(10.f);
            }
            if (!installed.empty()) {
                ui::Callout("Version " + installed + " is installed. Restart Vanguard to start using it.", 3);
                ui::Gap(10.f);
            } else if (!avail && !u["reason"].asStr().empty()) {
                ui::Note(u["reason"].asStr(), col::textMute);
                ui::Gap(8.f);
            }
            if (installing) {
                ui::Progress(-1.f);
                ui::Note(u["progress"].asStr().empty() ? std::string("Working...") : u["progress"].asStr(),
                         col::textDim);
                ui::Gap(10.f);
            }
            App* ap = &a;
            if (ui::Btn("up.check", "Check for updates", Icon::Restore, BtnStyle::Ghost,
                        !checking && !installing)) {
                a.Do("app.updateCheck", Json::object(), [](const Json& r) {
                    Toast(r["available"].asBool() ? "Version " + r["version"].asStr() + " is available."
                                                  : std::string("You have the newest version."),
                          true);
                });
            }
            if (avail && installed.empty()) {
                ImGui::SameLine(0.f, 8.f);
                if (ui::Btn("up.install", ("Install v" + ver).c_str(), Icon::Download, BtnStyle::Primary,
                            !installing && !checking))
                    a.Do("app.updateInstall", Json::object(), nullptr, "Installed. Restart to use it.");
            }
            if (!installed.empty()) {
                ImGui::SameLine(0.f, 8.f);
                if (ui::Btn("up.restart", "Restart now", Icon::Restore))
                    a.Do("app.restart", Json::object(), [ap](const Json&) { ap->RequestQuit(); });
            }
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("up.page", "Releases page", Icon::Arrow, BtnStyle::Ghost, !u["page"].asStr().empty()))
                a.Do("app.openUrl", jobj({{"url", u["page"].asStr()}}));
        }
        ui::CardEnd();
        if (avail && !u["notes"].asStr().empty()) {
            ui::Gap(14.f);
            if (ui::CardBegin("up.notes", ("What's new in v" + ver).c_str(),
                              u["size"].asInt() > 0
                                  ? ("Download size: " + SizeText(u["size"].asInt())).c_str()
                                  : nullptr))
                ui::Text(u["notes"].asStr(), col::textDim);
            ui::CardEnd();
        }
        ui::Gap(14.f);
        if (ui::CardBegin("up.auto", "Automatic checks")) {
            CfgSwitch(a, "up.autocheck", "Look for new versions automatically", "options.check_updates", true,
                      "Every few hours while Vanguard is open. It only looks - it never installs by itself.");
        }
        ui::CardEnd();
    }
};

// Owner
const char* const kKindKeys[4] = {"info", "update", "warn", "alert"};
const double kDays[6] = {1, 7, 30, 90, 365, 0};

struct Owner : PageBase {
    // set-up form
    std::string keyPath, token, repo;
    Json found;
    bool searched = false, repoInit = false;
    // tabs
    int tab = 0;
    // keys
    int role = 0, dur = 1;
    std::string machine;
    double count = 1;
    std::vector<std::string> made;
    Fetch issued;
    // announce
    std::string title, body;
    int kind = 0;
    // bans
    Fetch bans;
    std::string bMachine, bKey, bReason;
    int bSel = -1;
    // publish
    std::string exe, notes;
    Json dry;
    std::string relUrl, relTag;
    long long rev = 0;

    void Show(App&) override {
        token.clear();
        keyPath.clear();
        issued.Reset();
        bans.Reset();
        dry = Json();
        relUrl.clear();
        relTag.clear();
        searched = false;
        repoInit = false;
        bSel = -1;
    }

    void Draw(App& a) override {
        const Json& o = a.St()["owner"];
        ui::Title("Owner",
                  "License keys, announcements, bans and publishing updates. Only the owners see this page.");
        if (!o["visible"].asBool()) {
            ui::Callout("This page is only for the Vanguard owners.", 1);
            return;
        }
        if (!o["problem"].asStr().empty()) {
            ui::Callout(o["problem"].asStr(), 2);
            ui::Gap(12.f);
        }
        if (!o["loaded"].asBool()) {
            SetupCard(a, o, false);
            return;
        }
        Panel(a, o);
    }

    // Set-up
    void SetupCard(App& a, const Json& o, bool again) {
        if (!repoInit) {
            repo = o["repo"].asStr().empty() ? o["default_repo"].asStr() : o["repo"].asStr();
            repoInit = true;
        }
        if (ui::CardBegin(again ? "ow.setup2" : "ow.setup",
                          again ? "Change the owner settings" : "Set up the owner tools",
                          again ? "Leave a box empty to keep what is saved."
                                : "Three quick steps. You only do this once on each computer.")) {
            ui::H2("1.  Your signing key");
            ui::Note(
                "It is the file vanguard_private_key.txt from the owner_tools folder. It stays on this computer - Vanguard never shows it or sends it anywhere.",
                col::textDim);
            ui::Gap(6.f);
            if (ui::Btn("ow.find", "Search my computer", Icon::Search, BtnStyle::Ghost)) {
                Query(a, "owner.find", Json::object(), [this](const Json& r) {
                    found = r;
                    searched = true;
                });
            }
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("ow.browse", "Browse...", Icon::Folder, BtnStyle::Ghost)) {
                std::string p = a.PickFile("Pick vanguard_private_key.txt", "*.txt");
                if (!p.empty())
                    keyPath = p;
            }
            if (searched) {
                ui::Gap(8.f);
                const std::vector<Json>& keys = found["keys"].arr();
                const std::vector<Json>& zips = found["zips"].arr();
                for (size_t i = 0; i < keys.size(); i++) {
                    ui::Mono(keys[i].asStr(), col::textDim);
                    if (ui::Btn(("ow.usekey#" + std::to_string(i)).c_str(), "Use this one", Icon::Check,
                                BtnStyle::Ghost))
                        keyPath = keys[i].asStr();
                    ui::Gap(4.f);
                }
                if (keys.empty() && !zips.empty()) {
                    ui::Callout(
                        "I found the owner zip but it isn't unpacked yet. Open its folder, right-click the zip, choose \"Extract All\", then press Search again.",
                        1);
                    for (size_t i = 0; i < zips.size(); i++) {
                        ui::Mono(zips[i].asStr(), col::textDim);
                        if (ui::Btn(("ow.zip#" + std::to_string(i)).c_str(), "Show me the zip", Icon::Folder,
                                    BtnStyle::Ghost)) {
                            std::string z = zips[i].asStr();
                            a.Do("owner.openFolder", jobj({{"path", z}}));
                        }
                        ui::Gap(4.f);
                    }
                }
                if (keys.empty() && zips.empty())
                    ui::Callout(
                        "I didn't find it. Look for the owner_tools folder that came with Vanguard, or press Browse and pick the file yourself.",
                        1);
            }
            ui::Gap(6.f);
            if (!keyPath.empty()) {
                ui::Note("Chosen:", col::textMute);
                ui::Mono(keyPath, col::good);
            } else
                ui::Note(again ? "Keeping the saved key." : "No file chosen yet.", col::textMute);
            ui::Gap(14.f);
            ui::H2("2.  GitHub token (to publish, announce and ban)");
            ui::Note(
                "On GitHub: Settings > Developer settings > Fine-grained tokens > Generate. Pick only the Vanguard repository and give it \"Contents: Read and write\". It is stored on this computer only.",
                col::textDim);
            ui::Gap(6.f);
            if (ui::Btn("ow.opentokens", "Open GitHub's token page", Icon::Arrow, BtnStyle::Ghost))
                a.Do("app.openUrl",
                     jobj({{"url", "https://github.com/settings/personal-access-tokens/new"}}));
            ui::Gap(8.f);
            ui::Input("ow.token", "Token", token,
                      o["has_github"].asBool() ? "(saved - paste a new one to replace it)" : "github_pat_...",
                      0.f, true);
            ui::Gap(14.f);
            ui::H2("3.  Repository");
            ui::Input("ow.repo", "Where updates are published", repo, "owner/name");
            ui::Gap(12.f);
            bool can = !keyPath.empty() || again;
            if (ui::Btn("ow.save", again ? "Save changes" : "Save and check", Icon::Check, BtnStyle::Primary,
                        can))
                Save(a);
            if (!can) {
                ImGui::SameLine(0.f, 10.f);
                ui::Note("Choose the key file first.", col::textMute);
            }
        }
        ui::CardEnd();
    }

    void Save(App& a) {
        Json p = Json::object();
        p["keyPath"] = keyPath;
        p["token"] = token;
        p["repo"] = trim(repo);
        bool hasTok = !trim(token).empty();
        std::vector<std::pair<std::string, Json>> steps;
        steps.push_back(std::make_pair(std::string("owner.save"), p));
        if (hasTok)
            steps.push_back(std::make_pair(std::string("owner.checkGithub"), Json::object()));
        RunSeq(a, steps, [this]() {
            token.clear();
            keyPath.clear();
            rev++;
            Toast("Owner tools are ready.", true);
        });
    }

    // The panel
    void Panel(App& a, const Json& o) {
        if (ui::CardBegin("ow.head")) {
            ui::Tag(o["key_ok"].asBool() ? "Signing key matches" : "Key problem",
                    o["key_ok"].asBool() ? col::good : col::accentHi, "ow.keyok");
            ImGui::SameLine(0.f, 8.f);
            ui::Tag(o["has_github"].asBool() ? "GitHub token saved" : "No GitHub token",
                    o["has_github"].asBool() ? col::good : col::warn, "ow.ghtag");
            ImGui::SameLine(0.f, 8.f);
            ui::Tag(o["repo"].asStr(), col::textDim, "ow.repotag");
            if (o["busy"].asBool()) {
                ImGui::SameLine(0.f, 8.f);
                ui::Tag("Working...", col::warn, "ow.busytag");
            }
        }
        ui::CardEnd();
        ui::Gap(12.f);
        ui::Seg("ow.tab", tab, {"Keys", "Announce", "Bans", "Publish", "Setup"});
        ui::Gap(12.f);
        bool busy = o["busy"].asBool();
        if (tab == 0)
            Keys(a);
        else if (tab == 1)
            Announce(a, o);
        else if (tab == 2)
            BanTab(a, o);
        else if (tab == 3)
            Publish(a, o, busy);
        else
            Setup(a, o);
        ui::Gap(14.f);
        if (ui::CardBegin("ow.logcard", "What just happened")) {
            const std::vector<Json>& lines = o["log"].arr();
            if (lines.empty())
                ui::Note("Nothing yet.", col::textMute);
            ui::List(
                "ow.log", (int)lines.size(), 22.f, 140.f,
                [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                    Txt(dl, F.small, ImVec2(mn.x + 8.f, mn.y + 3.f), Fade(col::textDim),
                        Fit(F.small, ui::Private(lines[(size_t)i].asStr()), mx.x - mn.x - 16.f).c_str());
                },
                -1, true);
        }
        ui::CardEnd();
    }

    void Keys(App& a) {
        if (ui::CardBegin(
                "ow.keys", "Make license keys",
                "Each key is signed with your private key. They are also written to issued_keys.txt in Vanguard's data folder.")) {
            ui::Select("ow.role", "Who is it for", role, {"Member (premium)", "Co-founder", "Founder"},
                       280.f);
            ui::Gap(8.f);
            ui::Select("ow.days", "How long it lasts", dur,
                       {"1 day", "7 days", "30 days", "90 days", "1 year", "Lifetime"}, 280.f);
            ui::Gap(8.f);
            ui::Num("ow.count", "How many (1 to 100)", count, 1, 100, 110.f);
            ui::Gap(8.f);
            ui::Input("ow.machine", "Only for this computer (their ID)", machine, "VM-... or empty for any",
                      280.f);
            ui::Note(
                "Safest: such a key works on that PC only, so sharing it is useless. Its time starts now. Needs Vanguard 12.2.3.",
                col::textDim);
            ui::Gap(10.f);
            if (ui::Btn("ow.makekeys", "Make the keys", Icon::Key)) {
                long long n = std::max(1LL, std::min(100LL, (long long)std::llround(count)));
                Query(a, "owner.keys",
                      jobj({{"role", role},
                            {"days", kDays[std::max(0, std::min(5, dur))]},
                            {"count", n},
                            {"machine", trim(machine)}}),
                      [this](const Json& r) {
                          made.clear();
                          for (const Json& k : r["keys"].arr())
                              made.push_back(k.asStr());
                          rev++;
                          Toast("Made " + std::to_string(made.size()) + " key" +
                                    (made.size() == 1 ? "" : "s") + ".",
                                true);
                      });
            }
        }
        ui::CardEnd();
        if (!made.empty()) {
            ui::Gap(14.f);
            if (ui::CardBegin("ow.made", "New keys", "Click a key to copy it.")) {
                ui::ListResult lr = ui::List(
                    "ow.madelist", (int)made.size(), 36.f, std::min(240.f, (float)made.size() * 36.f + 4.f),
                    [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                        Txt(dl, F.body, ImVec2(mn.x + 12.f, mn.y + 8.f), Fade(col::text),
                            Fit(F.body, ui::Private(made[(size_t)i]), mx.x - mn.x - 24.f).c_str());
                    });
                if (lr.clicked >= 0 && (size_t)lr.clicked < made.size())
                    CopyText(made[(size_t)lr.clicked], "Key");
                ui::Gap(8.f);
                if (ui::Btn("ow.copyall", "Copy all", Icon::Copy, BtnStyle::Ghost)) {
                    std::string all;
                    for (const std::string& k : made)
                        all += k + "\n";
                    CopyText(all, "Keys");
                }
            }
            ui::CardEnd();
        }
        ui::Gap(14.f);
        issued.Ensure(a, "owner.issued", jobj({{"max", 30}}), std::to_string(rev));
        if (ui::CardBegin("ow.issued", "Recently made", "From issued_keys.txt (newest at the bottom).")) {
            const std::vector<Json>& lines = issued.data()["lines"].arr();
            if (lines.empty())
                ui::Note("No keys made on this computer yet.", col::textMute);
            ui::List(
                "ow.issuedlist", (int)lines.size(), 24.f, 170.f,
                [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                    Txt(dl, F.small, ImVec2(mn.x + 8.f, mn.y + 4.f), Fade(col::textDim),
                        Fit(F.small, ui::Private(lines[(size_t)i].asStr()), mx.x - mn.x - 16.f).c_str());
                },
                -1, true);
        }
        ui::CardEnd();
    }

    void Announce(App& a, const Json& o) {
        if (ui::CardBegin("ow.announce", "Send an announcement",
                          "It appears in every user's News page within a few minutes.")) {
            ui::Seg("ow.kind", kind, {"Info", "Update", "Heads up", "Important"});
            ui::Gap(8.f);
            ui::Input("ow.btitle", "Title", title, "A short headline");
            ui::Gap(8.f);
            ui::InputMulti("ow.bbody", "Message", body, 140.f);
            ui::Gap(10.f);
            bool can = !trim(title).empty() && !trim(body).empty() && o["has_github"].asBool();
            if (ui::Btn("ow.send", "Send to everyone", Icon::Mail, BtnStyle::Primary, can)) {
                App* ap = &a;
                std::string t = title, b = body, k = kKindKeys[std::max(0, std::min(3, kind))];
                ui::Confirm("Send this to every Vanguard user?",
                            "\"" + t + "\"  -  it can't be unsent, but you can send a correction.", "Send",
                            false, [this, ap, t, b, k]() {
                                ap->Do(
                                    "owner.broadcast", jobj({{"title", t}, {"body", b}, {"kind", k}}),
                                    [this](const Json&) {
                                        title.clear();
                                        body.clear();
                                        rev++;
                                    },
                                    "Sent.");
                            });
            }
            if (!can) {
                ImGui::SameLine(0.f, 10.f);
                ui::Note(o["has_github"].asBool() ? "Write a title and a message first."
                                                  : "Add your GitHub token on the Setup tab first.",
                         col::textMute);
            }
        }
        ui::CardEnd();
    }

    void BanTab(App& a, const Json& o) {
        bans.Ensure(a, "owner.banlist", Json::object(), std::to_string(rev));
        if (ui::CardBegin(
                "ow.bans", "Banned computers and keys",
                "A banned computer or key can no longer use Vanguard. People see the message below.")) {
            const Json& d = bans.data();
            // (kind, value)
            std::vector<std::pair<std::string, std::string>> rows;
            for (const Json& m : d["machines"].arr())
                rows.push_back(std::make_pair(std::string("Computer"), m.asStr()));
            for (const Json& k : d["keys"].arr())
                rows.push_back(std::make_pair(std::string("Key number"), k.text()));
            if (!bans.loaded())
                ui::Note(bans.error().empty() ? "Loading..." : bans.error(), col::textMute);
            else {
                if (!d["message"].asStr().empty())
                    ui::Note("Message shown to them: " + d["message"].asStr(), col::textDim);
                ui::Gap(6.f);
                if (rows.empty())
                    ui::Note("Nobody is banned.", col::textMute);
                if (bSel >= (int)rows.size())
                    bSel = -1;
                ui::ListResult lr = ui::List(
                    "ow.banlist", (int)rows.size(), 40.f, std::min(220.f, (float)rows.size() * 40.f + 4.f),
                    [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                        Txt(dl, F.small, ImVec2(mn.x + 12.f, mn.y + 12.f), Fade(col::textMute),
                            rows[(size_t)i].first.c_str());
                        Txt(dl, F.body, ImVec2(mn.x + 130.f, mn.y + 10.f), Fade(col::text),
                            Fit(F.body, rows[(size_t)i].second, mx.x - mn.x - 150.f).c_str());
                    },
                    bSel);
                if (lr.clicked >= 0)
                    bSel = lr.clicked;
                ui::Gap(8.f);
                if (ui::Btn("ow.unban", "Un-ban the selected one", Icon::Check, BtnStyle::Ghost,
                            bSel >= 0 && (size_t)bSel < rows.size() && o["has_github"].asBool())) {
                    std::pair<std::string, std::string> r = rows[(size_t)bSel];
                    App* ap = &a;
                    Json p = Json::object();
                    if (r.first == "Computer")
                        p["machine"] = r.second;
                    else
                        p["key_id"] = (long long)std::stoll(r.second);
                    ui::Confirm("Un-ban " + r.second + "?",
                                "They can use Vanguard again as soon as their copy checks the list.",
                                "Un-ban", false, [this, ap, p]() {
                                    ap->Do(
                                        "owner.unban", p,
                                        [this](const Json&) {
                                            bSel = -1;
                                            rev++;
                                        },
                                        "Un-banned.");
                                });
                }
            }
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("ow.addban", "Ban someone",
                          "Fill in the computer ID or the key number (or both).")) {
            ui::Input("ow.bmachine", "Computer ID", bMachine, "VM-3F9A2C71B0D4");
            ui::Gap(8.f);
            ui::Input("ow.bkey", "Key number", bKey, "e.g. 1234567");
            ui::Gap(8.f);
            ui::Input("ow.breason", "Message they will see (optional)", bReason,
                      "Your access to Vanguard has been revoked.");
            ui::Gap(10.f);
            if (ui::Btn("ow.ban", "Ban", Icon::Ban, BtnStyle::Primary, o["has_github"].asBool())) {
                std::string k = trim(bKey);
                if (!k.empty() && (!allDigits(k) || k.size() > 10)) {
                    Toast("A key number is just digits, like 1234567.", false);
                } else {
                    Json p = Json::object();
                    p["machine"] = trim(bMachine);
                    p["reason"] = bReason;
                    if (!k.empty())
                        p["key_id"] = (long long)std::stoll(k);
                    std::string what = !trim(bMachine).empty() ? trim(bMachine) : ("key " + k);
                    App* ap = &a;
                    ui::Confirm("Ban " + what + "?",
                                "They are locked out of Vanguard the next time their copy checks the list.",
                                "Ban", true, [this, ap, p]() {
                                    ap->Do(
                                        "owner.ban", p,
                                        [this](const Json&) {
                                            bMachine.clear();
                                            bKey.clear();
                                            bReason.clear();
                                            rev++;
                                        },
                                        "Banned.");
                                });
                }
            }
            if (!o["has_github"].asBool()) {
                ImGui::SameLine(0.f, 10.f);
                ui::Note("Add your GitHub token on the Setup tab first.", col::textMute);
            }
        }
        ui::CardEnd();
    }

    void Publish(App& a, const Json& o, bool busy) {
        if (ui::CardBegin(
                "ow.publish", "Publish an update",
                "Pick the new Vanguard.exe. Vanguard signs it and uploads it to GitHub; everyone is offered the update.")) {
            ui::Input("ow.exe", "The program to publish", exe, "Leave empty to publish this copy");
            ui::Gap(4.f);
            ui::Note("This copy: " + (o["exe_path"].asStr().empty() ? std::string("(unknown)")
                                                                    : ui::Private(o["exe_path"].asStr())),
                     col::textMute);
            ui::Gap(6.f);
            if (ui::Btn("ow.exebrowse", "Browse...", Icon::Folder, BtnStyle::Ghost)) {
                std::string p = a.PickFile("Pick the Vanguard.exe to publish", "*.exe");
                if (!p.empty()) {
                    exe = p;
                    dry = Json();
                }
            }
            ui::Gap(10.f);
            ui::InputMulti("ow.notes", "What's new (shown to users)", notes, 110.f);
            ui::Gap(10.f);
            bool can = !busy && o["has_github"].asBool();
            if (ui::Btn("ow.dry", "Check it first", Icon::Search, BtnStyle::Ghost, !busy)) {
                Query(a, "owner.dryRun", jobj({{"path", trim(exe)}}), [this](const Json& r) { dry = r; });
            }
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("ow.publishgo", "Publish update", Icon::Download, BtnStyle::Primary, can)) {
                App* ap = &a;
                std::string path = trim(exe), nt = notes;
                std::string v = dry.isObj() ? dry["tag"].asStr() : std::string("this version");
                ui::Confirm(
                    "Publish " + v + "?",
                    "Everyone running Vanguard will be offered this update. Upload can take a minute.",
                    "Publish", false, [this, ap, path, nt]() {
                        ap->Do(
                            "owner.publish", jobj({{"path", path}, {"notes", nt}}),
                            [this](const Json& r) {
                                relUrl = r["url"].asStr();
                                relTag = r["tag"].asStr();
                                dry = Json();
                                rev++;
                            },
                            "Published.");
                    });
            }
            if (!o["has_github"].asBool()) {
                ImGui::SameLine(0.f, 10.f);
                ui::Note("Add your GitHub token on the Setup tab first.", col::textMute);
            }
            if (busy) {
                ui::Gap(10.f);
                ui::Progress(-1.f);
                ui::Note("Uploading - keep Vanguard open.", col::textDim);
            }
            if (dry.isObj()) {
                ui::Gap(10.f);
                ui::Callout(std::string("This is Vanguard v") + dry["version"].asStr() + " (" +
                                SizeText(dry["size"].asInt()) + "). It would be published as " +
                                dry["tag"].asStr() + ".",
                            dry["ok"].asBool() ? 3 : 1);
            }
            if (!relUrl.empty()) {
                ui::Gap(10.f);
                ui::Callout(
                    "Published " + relTag + ". People get the update the next time their copy checks.", 3);
                ui::Gap(6.f);
                if (ui::Btn("ow.openrel", "Open the release", Icon::Arrow, BtnStyle::Ghost))
                    a.Do("app.openUrl", jobj({{"url", relUrl}}));
                ImGui::SameLine(0.f, 8.f);
                if (ui::Btn("ow.copyrel", "Copy link", Icon::Copy, BtnStyle::Ghost))
                    CopyText(relUrl, "Link");
            }
        }
        ui::CardEnd();
    }

    void Setup(App& a, const Json& o) {
        if (ui::CardBegin("ow.info", "This computer's owner set-up")) {
            ui::Note("Saved in:", col::textMute);
            ui::Mono(o["config_path"].asStr(), col::text);
            ui::Gap(6.f);
            ui::Note("Public key (the one built into the app):", col::textMute);
            ui::Mono(o["public_key"].asStr(), col::textDim);
            ui::Gap(10.f);
            if (ui::Btn("ow.copypub", "Copy public key", Icon::Copy, BtnStyle::Ghost))
                CopyText(o["public_key"].asStr(), "Public key");
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("ow.checkgh", "Test GitHub token", Icon::Check, BtnStyle::Ghost,
                        o["has_github"].asBool()))
                a.Do("owner.checkGithub", Json::object(), nullptr, "GitHub accepted the token.");
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("ow.remove", "Remove from this computer", Icon::Close, BtnStyle::Ghost)) {
                App* ap = &a;
                ui::Confirm(
                    "Remove the owner tools from this computer?",
                    "The saved key and GitHub token are deleted from here. Your owner_tools folder is not touched.",
                    "Remove", true, [this, ap]() {
                        ap->Do(
                            "owner.remove", Json::object(),
                            [this](const Json&) {
                                repoInit = false;
                                rev++;
                            },
                            "Removed.");
                    });
            }
        }
        ui::CardEnd();
        ui::Gap(14.f);
        SetupCard(a, o, true);
    }
};

}  // namespace

std::unique_ptr<PageBase> MakeAppPage(Page p) {
    switch (p) {
        case Page::Settings:
            return std::make_unique<Settings>();
        case Page::License:
            return std::make_unique<License>();
        case Page::News:
            return std::make_unique<News>();
        case Page::Updates:
            return std::make_unique<Updates>();
        case Page::Owner:
            return std::make_unique<Owner>();
        default:
            return nullptr;
    }
}

}  // namespace vg
