#include "app.h"
#include <algorithm>
#include <cmath>
#include "account.h"
#include "logo.h"
#include "pages.h"
#include "whatsnew.h"

namespace vg {

const char* PageKey(Page p) {
    static const char* const k[] = {
        "dashboard",  "connect",  "channels",  "members", "verify",     "backups",  "activity", "moderation",
        "modtools",   "cases",    "antiraid",  "automod", "modbuttons", "slash",    "eventlog", "antinuke",
        "tickets",    "reports",  "selfroles", "replies", "schedule",   "names",    "streamer", "staff",
        "bulk",       "insights", "music",     "levels",  "giveaways",  "rooms",    "chat",     "srvchannels",
        "srvmembers", "logs",     "database",  "bots",    "profile",    "presence", "modules",  "customize",
        "info",       "settings", "license",   "news",    "updates",    "owner"};
    return (int)p >= 0 && (int)p < (int)Page::Count ? k[(int)p] : "";
}

namespace {
struct NavItem {
    Page p;
    const char* label;
    Icon ic;
};

struct NavGroup {
    const char* name;
    std::vector<NavItem> items;
};

const std::vector<NavGroup>& Nav() {
    static const std::vector<NavGroup> n = {
        {"OVERVIEW",
         {{Page::Dashboard, "Dashboard", Icon::Dashboard}, {Page::Connect, "Connect", Icon::Bolt}}},
        {"MUSIC & FUN",
         {{Page::Music, "Music", Icon::Note},
          {Page::Levels, "Levels", Icon::Crown},
          {Page::Giveaways, "Giveaways", Icon::Bolt},
          {Page::Rooms, "Voice Rooms", Icon::Users}}},
        {"RESTORE",
         {{Page::Channels, "Channels", Icon::Hash},
          {Page::Members, "Members", Icon::Users},
          {Page::Verify, "Verify", Icon::Shield},
          {Page::Backups, "Saved copies", Icon::Folder},
          {Page::Activity, "Activity", Icon::Activity}}},
        {"MODERATION",
         {{Page::Moderation, "Moderation", Icon::Shield},
          {Page::ModTools, "Mod Tools", Icon::Wrench},
          {Page::Cases, "Cases", Icon::Folder},
          {Page::AntiRaid, "Anti-Raid & Setup", Icon::Alert},
          {Page::AutoMod, "Auto Moderation", Icon::Bolt},
          {Page::ModButtons, "Mod Buttons", Icon::Buttons},
          {Page::Slash, "Slash Commands", Icon::List}}},
        {"PROTECT & HELP",
         {{Page::AntiNuke, "Anti-Nuke", Icon::Shield},
          {Page::EventLog, "Event Log", Icon::Activity},
          {Page::Staff, "Staff Levels", Icon::Users},
          {Page::Bulk, "Bulk Actions", Icon::Ban},
          {Page::Tickets, "Tickets", Icon::Mail},
          {Page::Reports, "Reports & Ideas", Icon::Alert},
          {Page::SelfRoles, "Verify & Roles", Icon::Check},
          {Page::Replies, "Auto Replies & Tags", Icon::Chat},
          {Page::Schedule, "Channel Helpers", Icon::Clock},
          {Page::Names, "Names & Watchlist", Icon::Search},
          {Page::Streamer, "Streamer Mode", Icon::Play},
          {Page::Insights, "Insights", Icon::Signal}}},
        {"SERVER",
         {{Page::Chat, "Chat", Icon::Chat},
          {Page::SrvChannels, "Server Channels", Icon::Hash},
          {Page::SrvMembers, "Server Members", Icon::Users},
          {Page::Logs, "Logs", Icon::List},
          {Page::Database, "Database", Icon::Database}}},
        {"BOT",
         {{Page::Bots, "Bots", Icon::Bots},
          {Page::Profile, "Profile", Icon::User},
          {Page::Presence, "Presence", Icon::Signal},
          {Page::Modules, "Modules", Icon::Modules},
          {Page::Customize, "Customize", Icon::Brush}}},
        {"APP",
         {{Page::Info, "Info", Icon::Info},
          {Page::Settings, "Settings", Icon::Gear},
          {Page::License, "License", Icon::Key},
          {Page::News, "News", Icon::Mail},
          {Page::Updates, "Updates", Icon::Download},
          {Page::Owner, "Owner", Icon::Crown}}},
    };
    return n;
}

constexpr float kSide = 236.f;
}  // namespace

// Fetch
void Fetch::Load(App& a, const std::string& action, const Json& params, const std::string& key) {
    std::shared_ptr<Box> box = b;
    if (box->loading)
        return;
    box->loading = true;
    box->key = key;
    box->error.clear();
    box->at = ImGui::GetTime();
    a.C().async(action, params, [box, key](const Controller::Result& r) {
        box->loading = false;
        if (r.ok) {
            box->data = r.data;
            box->loaded = true;
            box->error.clear();
            box->doneKey = key;
        } else
            box->error = r.error;
    });
}

bool Fetch::Ensure(App& a, const std::string& action, const Json& params, const std::string& key) {
    bool fresh = b->key.empty() && !b->loaded && b->error.empty();
    if (!b->loading && (fresh || (b->key != key && ImGui::GetTime() - b->at > 0.25)))
        Load(a, action, params, key);
    return b->loaded;
}

// App
App::App(Controller& c) : c_(c) {}

App::~App() {}

void App::Init() {
    pages_.clear();
    for (int i = 0; i < (int)Page::Count; i++)
        pages_.push_back(MakePage((Page)i));
    gid_ = c_.config().str("ui.guild");
    st_ = c_.state();
    for (const std::string& k : split(st_["cfg"]["ui"]["folded"].asStr(), ','))
        if (!k.empty())
            folded_.insert(k);
    // open where the person left off
    std::string last = st_["cfg"]["ui"]["last_tab"].asStr();
    for (int i = 0; i < (int)Page::Count; i++)
        if (last == PageKey((Page)i) && (Page)i != Page::Owner)
            page_ = (Page)i;
    pages_[(size_t)page_]->Show(*this);
}

void App::GoTo(Page p) {
    if (p == Page::Count)
        return;
    navFollow_ = page_ != p;
    page_ = p;
    pageT_ = motion_ ? 0.f : 1.f;
    if ((size_t)p < pages_.size())
        pages_[(size_t)p]->Show(*this);
    if (p != Page::Owner && st_["cfg"]["ui"]["last_tab"].asStr() != PageKey(p))
        c_.async("app.setCfg", jobj({{"key", "ui.last_tab"}, {"value", PageKey(p)}}), nullptr);
}

void App::Do(const std::string& action, const Json& params, std::function<void(const Json&)> ok,
             const std::string& toast) {
    c_.async(action, params, [ok, toast](const Controller::Result& r) {
        if (!r.ok) {
            Toast(r.error.empty() ? std::string("Something went wrong.") : r.error, false);
            return;
        }
        if (!toast.empty())
            Toast(toast, true);
        else if (r.data.isObj() && r.data["text"].isStr() && !r.data["text"].asStr().empty())
            Toast(r.data["text"].asStr(), true);
        if (ok)
            ok(r.data);
    });
}

std::string App::PickFolder(const char* title) {
    if (c_.platform().pickFolder)
        return c_.platform().pickFolder(title);
    Toast("This computer can't open a folder chooser here.", false);
    return "";
}

std::string App::PickFile(const char* title, const char* filter, bool save, const char* suggested) {
    const Platform& pf = c_.platform();
    std::string r;
    try {
        if (save) {
            if (pf.saveFile)
                r = pf.saveFile(title, suggested ? suggested : "");
            else {
                Toast("This computer can't open a file chooser here.", false);
            }
        } else {
            if (pf.pickFile)
                r = pf.pickFile(title, filter ? filter : "");
            else {
                Toast("This computer can't open a file chooser here.", false);
            }
        }
    } catch (const std::exception& e) {
        Toast(std::string("The file chooser failed: ") + e.what(), false);
    }
    return r;
}

void App::SetGid(const std::string& g) {
    if (g == gid_)
        return;
    gid_ = g;
    Do("app.setCfg", jobj({{"key", "ui.guild"}, {"value", g}}));
}

void App::RefreshGuilds() {
    guildFetch_.Reset();
    botGuilds_.clear();
}

// The pieces pages share
void App::BotButton(bool big) {
    const Json& e = st_["engine"];
    bool running = e["running"].asBool();
    std::string gw = e["gateway"].asStr();
    ImU32 tone = gw == "online"                             ? col::good
                 : (gw == "connecting" || gw == "resuming") ? col::warn
                                                            : col::textMute;
    std::string label = gw == "online"       ? "Bot online"
                        : gw == "connecting" ? "Connecting..."
                        : gw == "resuming"   ? "Reconnecting..."
                                             : "Bot offline";
    if (gw == "online" && e["ping"].asInt() > 0)
        label += " - " + std::to_string(e["ping"].asInt()) + " ms";
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float th = TextSz(F.body, label.c_str()).y;
    StatusDot(dl, ImVec2(p.x + 8.f, p.y + 20.f), 4.5f, tone);
    Txt(dl, F.body, ImVec2(p.x + 24.f, p.y + 20.f - th * .5f), Fade(col::text), label.c_str());
    ImGui::Dummy(ImVec2(TextSz(F.body, label.c_str()).x + 30.f, 40.f));
    ImGui::SameLine(0.f, 12.f);
    if (ui::Btn(big ? "bot.toggle" : "bot.toggle", running ? "Stop bot" : "Start bot",
                running ? Icon::Square : Icon::Bolt, running ? BtnStyle::Ghost : BtnStyle::Primary, true)) {
        Do(running ? "stop" : "start", Json::object(), nullptr, running ? "Bot stopped." : "");
    }
    if (!e["error"].asStr().empty() && !running)
        ui::Note(e["error"].asStr(), col::warn);
    else if (e["reduced"].asBool() && running)
        ui::Note("Running with reduced features - turn on the privileged intents in the Developer Portal.",
                 col::warn);
}

bool App::ServerBar(const char* idPrefix, bool withBot) {
    // keep the bot's server list current
    std::string key = std::to_string(st_["connected"].asBool()) + "|" + st_["engine"]["gateway"].asStr() +
                      "|" + std::to_string(st_["guilds"].size());
    if (guildFetch_.Ensure(*this, "guilds", Json::object(), key) && guildFetch_.data().isArr()) {
        botGuilds_.clear();
        for (const Json& g : guildFetch_.data().arr())
            botGuilds_.push_back({g["id"].text(), g["name"].asStr()});
        if (std::none_of(botGuilds_.begin(), botGuilds_.end(),
                         [&](const auto& g) { return g.first == gid_; }))
            gid_ = botGuilds_.empty() ? std::string() : botGuilds_[0].first;
    }
    std::string pre = idPrefix;
    if (ui::CardBegin((pre + ".serverbar").c_str())) {
        std::vector<std::string> names;
        int idx = -1;
        for (size_t i = 0; i < botGuilds_.size(); i++) {
            names.push_back(botGuilds_[i].second.empty() ? botGuilds_[i].first : botGuilds_[i].second);
            if (botGuilds_[i].first == gid_)
                idx = (int)i;
        }
        if (botGuilds_.empty()) {
            ui::Text(guildFetch_.loading() ? "Looking for your servers..."
                                           : "The bot isn't in any server yet, or it isn't connected.",
                     col::textDim);
            if (ui::Btn((pre + ".goconnect").c_str(), "Go to Connect", Icon::Bolt))
                GoTo(Page::Connect);
        } else {
            std::vector<float> w = ui::Columns(2, 20.f);
            if (ui::Select((pre + ".server").c_str(), "Server", idx, names, std::min(w[0], 380.f)))
                SetGid(botGuilds_[(size_t)idx].first);
            ImGui::SameLine(0.f, 14.f);
            ui::Wrap(128.f);
            ImGui::BeginGroup();
            ui::Nudge(18.f);
            if (ui::Btn((pre + ".refresh").c_str(), "Refresh", Icon::Restore, BtnStyle::Ghost)) {
                RefreshGuilds();
                Do("app.refreshGuilds");
            }
            ImGui::EndGroup();
            if (withBot) {
                ImGui::SameLine(0.f, 24.f);
                ui::Wrap(270.f);
                ImGui::BeginGroup();
                ui::Nudge(18.f);
                BotButton();
                ImGui::EndGroup();
            }
        }
    }
    ui::CardEnd();
    return botGuilds_.empty() || gid_.empty();
}

void App::RestoreBar() {
    const Json& cfg = st_["cfg"];
    std::string key = std::to_string(st_["guilds"].size()) + "|" + std::to_string(st_["connected"].asBool()) +
                      "|" + cfg["source"].asStr() + "|" + st_["snap"]["id"].asStr() + "|" +
                      std::to_string((long long)st_["snap"]["taken_at"].asNum()) + "|" +
                      std::to_string(srcRev_);
    if (srcOptions_.Ensure(*this, "app.sourceOptions", Json::object(), key)) {
        srcIds_.clear();
        srcLabels_.clear();
        for (const Json& o : srcOptions_.data().arr()) {
            srcIds_.push_back(o["key"].asStr());
            srcLabels_.push_back(o["label"].asStr());
        }
    }
    tgtIds_.clear();
    tgtLabels_.clear();
    for (const Json& g : st_["guilds"].arr()) {
        tgtIds_.push_back(g["id"].asStr());
        tgtLabels_.push_back(g["name"].asStr());
    }
    int si = -1, ti = -1;
    for (size_t i = 0; i < srcIds_.size(); i++)
        if (srcIds_[i] == cfg["source"].asStr())
            si = (int)i;
    for (size_t i = 0; i < tgtIds_.size(); i++)
        if (tgtIds_[i] == cfg["target_guild"].asStr())
            ti = (int)i;
    if (ui::CardBegin("restorebar")) {
        std::vector<float> w = ui::Columns(2, 20.f);
        if (ui::Select("bar.source", "Source - the old (inactive) server", si, srcLabels_, w[0]))
            Do("app.setSource", jobj({{"key", srcIds_[(size_t)si]}}));
        ImGui::SameLine(0.f, 20.f);
        if (ui::Select("bar.target", "Target - the new (active) server", ti, tgtLabels_, w[1]))
            Do("app.setTarget", jobj({{"gid", tgtIds_[(size_t)ti]}}));
        if (!st_["connected"].asBool() && srcIds_.empty())
            ui::Note("Connect your bot first (Connect page) so I can list your servers.", col::warn);
        else if (st_["busy"].asStr() != "")
            ui::Note(st_["busy"].asStr() + "...  " + st_["progress"]["text"].asStr(), col::textDim);
    }
    ui::CardEnd();
}

// Drawing the window
void App::Frame(ImVec2 display) {
    ClearSeen();
    c_.pump();
    st_ = c_.state();
    const Json& ui_ = st_["cfg"]["ui"];
    if (ui_["theme"].isStr() && ui_["theme"].asStr() != appliedTheme_) {
        ApplyTheme(ui_["theme"].asStr().c_str());
        appliedTheme_ = ui_["theme"].asStr();
    }
    if (ui_["shape"].isStr() && ui_["shape"].asStr() != appliedShape_) {
        ApplyShape(ui_["shape"].asStr().c_str());
        appliedShape_ = ui_["shape"].asStr();
    }
    if (!asked_ && st_["banned"].asStr().empty()) {
        asked_ = true;
        if (st_["account"]["ask"].asBool())
            OpenAccount(*this, true);
    }
    ui::SetHidden(st_["cfg"]["options"]["hide_private"].asBool());
    motion_ = !ui_["motion"].isBool() || ui_["motion"].asBool();
    pageT_ = motion_ ? std::min(1.f, pageT_ + ImGui::GetIO().DeltaTime / 0.28f) : 1.f;
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(display);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##root", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar |
                     ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(0, 0), display, col::bg);
    if (!st_["banned"].asStr().empty())
        DrawBanned(display);
    else {
        DrawSidebar(display);
        DrawContent(display);
    }
    ui::DrawDialog(display);
    ImGui::End();
    ImGui::PopStyleVar();
    DrawToasts(display);
}

void App::DrawSidebar(ImVec2 display) {
    ImGui::SetCursorPos(ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 4.f);
    ImGui::BeginChild("##side", ImVec2(kSide, display.y), false, ImGuiWindowFlags_NoBackground);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetWindowPos();
    dl->AddRectFilled(o, ImVec2(o.x + kSide, o.y + display.y), col::sidebar);
    dl->AddLine(ImVec2(o.x + kSide - 1.f, o.y), ImVec2(o.x + kSide - 1.f, o.y + display.y), col::border);
    ImGui::SetCursorPos(ImVec2(0, 0));
    // brand
    ImVec2 bp = ImGui::GetCursorScreenPos();
    DrawLogo(dl, ImVec2(bp.x + 35.f, bp.y + 39.f), 28.f);
    Txt(dl, F.mid, ImVec2(bp.x + 58.f, bp.y + 22.f), col::text, "Vanguard");
    Txt(dl, F.small, ImVec2(bp.x + 58.f, bp.y + 44.f), col::textMute, ("v" + st_["version"].asStr()).c_str());
    ImGui::Dummy(ImVec2(kSide, 74.f));
    bool ownerOn = st_["owner"]["visible"].asBool();
    int unread = (int)st_["news"]["unread"].asInt();
    for (const NavGroup& g : Nav()) {
        std::vector<const NavItem*> items;
        for (const NavItem& it : g.items) {
            if (it.p == Page::Owner && !ownerOn)
                continue;
            items.push_back(&it);
        }
        if (items.empty())
            continue;
        ImVec2 gp = ImGui::GetCursorScreenPos();
        std::string gkey = lower(g.name);
        bool fold = folded_.count(gkey) > 0;
        // the group's name is a button: press it to fold the group away (or open it again)
        {
            ImVec2 gmn(gp.x + 10.f, gp.y), gmx(gp.x + kSide - 10.f, gp.y + 28.f);
            bool ghov = false;
            std::string gid = "navgrp." + gkey;
            ImGui::PushID(gid.c_str());
            bool gclick = Hit("##grp", gmn, gmx, &ghov);
            ImGui::PopID();
            DebugPoints()[gid] = ImVec2((gmn.x + gmx.x) * .5f, (gmn.y + gmx.y) * .5f);
            ImU32 gc = ghov ? col::textDim : col::textMute;
            Txt(dl, F.small, ImVec2(gp.x + 22.f, gp.y + 8.f), gc, g.name);
            DrawIcon(dl, fold ? Icon::Arrow : Icon::Chevron, ImVec2(gmx.x - 16.f, gp.y + 14.f), 10.f, gc,
                     1.4f);
            ImGui::SetCursorScreenPos(ImVec2(gp.x, gp.y + 28.f));
            ImGui::Dummy(ImVec2(kSide, 0.f));
            if (gclick) {
                if (fold)
                    folded_.erase(gkey);
                else
                    folded_.insert(gkey);
                std::string joined;
                for (const std::string& k : folded_)
                    joined += (joined.empty() ? "" : ",") + k;
                c_.async("app.setCfg", jobj({{"key", "ui.folded"}, {"value", joined}}), nullptr);
                fold = !fold;
            }
        }
        for (const NavItem* it : items) {
            if (fold && it->p != page_)
                continue;
            ImVec2 mn = ImGui::GetCursorScreenPos(), mx(mn.x + kSide - 20.f, mn.y + 34.f);
            mn.x += 10.f;
            std::string id = std::string("nav.") + PageKey(it->p);
            bool hov = false;
            ImGui::PushID(id.c_str());
            bool clicked = Hit("##nav", mn, mx, &hov);
            ImGuiID gid = ImGui::GetItemID();
            ImGui::PopID();
            DebugPoints()[id] = ImVec2((mn.x + mx.x) * .5f, (mn.y + mx.y) * .5f);
            bool sel = it->p == page_;
            // opened from somewhere else: bring its entry into view
            if (sel && navFollow_) {
                float top = ImGui::GetWindowPos().y;
                navFollow_ = false;
                if (mn.y < top || mx.y > top + ImGui::GetWindowHeight())
                    ImGui::SetScrollFromPosY(mn.y - top, .5f);
            }
            float h = Anim().Smooth(gid, hov ? 1.f : 0.f, 14.f),
                  s = Anim().Smooth(gid + 7, sel ? 1.f : 0.f, 14.f, sel ? 1.f : 0.f);
            if (s > 0.01f) {
                dl->AddRectFilled(mn, mx, Fade(Mix(col::sidebar, col::accentDim, 0.55f), s), Corner(9.f));
                dl->AddRectFilled(ImVec2(mn.x, mn.y + 8.f), ImVec2(mn.x + 3.f, mx.y - 8.f),
                                  Fade(col::accent, s), 2.f);
            } else if (h > 0.01f)
                dl->AddRectFilled(mn, mx, Fade(col::card, h), Corner(9.f));
            ImU32 tc = Mix(Mix(col::textDim, col::text, h), col::text, s);
            DrawIcon(dl, it->ic, ImVec2(mn.x + 26.f, (mn.y + mx.y) * .5f), 18.f, Mix(tc, col::accentHi, s),
                     1.6f);
            Txt(dl, F.body, ImVec2(mn.x + 48.f, (mn.y + mx.y) * .5f - F.body->FontSize * .5f), tc, it->label);
            if (IsNew(it->p)) {
                ImVec2 ts = TextSz(F.small, "NEW");
                ImVec2 a(mx.x - ts.x - 20.f, (mn.y + mx.y) * .5f - 9.f),
                    b(mx.x - 8.f, (mn.y + mx.y) * .5f + 9.f);
                dl->AddRectFilled(a, b, Fade(col::accent), Corner(9.f));
                TxtC(dl, F.small, a, b, TextOn(col::accent), "NEW");
            }
            if (it->p == Page::News && unread > 0) {
                std::string n = std::to_string(unread);
                ImVec2 ts = TextSz(F.small, n.c_str());
                ImVec2 a(mx.x - ts.x - 22.f, (mn.y + mx.y) * .5f - 9.f),
                    b(mx.x - 8.f, (mn.y + mx.y) * .5f + 9.f);
                dl->AddRectFilled(a, b, Fade(col::accent), Corner(9.f));
                TxtC(dl, F.small, a, b, TextOn(col::accent), n.c_str());
            }
            if (it->p == Page::Updates && st_["update"]["available"].asBool())
                dl->AddCircleFilled(ImVec2(mx.x - 16.f, (mn.y + mx.y) * .5f), 4.f, Fade(col::warn), 12);
            ImGui::SetCursorScreenPos(ImVec2(mn.x - 10.f, mx.y + 2.f));
            ImGui::Dummy(ImVec2(kSide, 0.f));
            if (clicked && !sel)
                GoTo(it->p);
        }
        ImGui::Dummy(ImVec2(1.f, 4.f));
    }
    ImGui::Dummy(ImVec2(1.f, 14.f));
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void App::DrawUpdateBanner() {
    const Json& u = st_["update"];
    if (page_ == Page::Updates)
        return;
    // starts below the account at the top right
    if (!u["installed"].asStr().empty() || u["available"].asBool())
        ui::Nudge(50.f);
    if (!u["installed"].asStr().empty()) {
        ui::Callout("Version " + u["installed"].asStr() + " is installed. Restart Vanguard to use it.", 3);
        if (ui::Btn("banner.restart", "Restart now", Icon::Restore))
            Do("app.restart", Json::object(), [this](const Json&) { RequestQuit(); });
        ImGui::SameLine(0.f, 10.f);
        if (ui::Btn("banner.later", "Later", Icon::None, BtnStyle::Ghost)) {
        }
        ui::Gap(14.f);
    } else if (u["available"].asBool()) {
        ui::Callout("Vanguard " + u["version"].asStr() + " is ready (you have " + u["current"].asStr() + ").",
                    0);
        if (ui::Btn("banner.update", "See what's new", Icon::Download))
            GoTo(Page::Updates);
        ui::Gap(14.f);
    }
}

void App::DrawContent(ImVec2 display) {
    ImGui::SetCursorPos(ImVec2(kSide, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 10.f);
    ImGui::BeginChild("##content", ImVec2(display.x - kSide, display.y), false,
                      ImGuiWindowFlags_NoBackground);
    float w = display.x - kSide - 64.f;
    contentW_ = w;
    float a = EaseOutCubic(pageT_);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::max(0.02f, a));
    ImGui::SetCursorPos(ImVec2(32.f, 28.f + (1.f - a) * 14.f));
    ImGui::BeginGroup();
    ui::BeginFrame(w);
    DrawAccount(*this, w);
    DrawUpdateBanner();
    if ((size_t)page_ < pages_.size())
        pages_[(size_t)page_]->Draw(*this);
    ImGui::Dummy(ImVec2(w, 36.f));
    ImGui::EndGroup();
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void App::DrawBanned(ImVec2 display) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float w = std::min(560.f, display.x - 60.f);
    ImVec2 mn((display.x - w) * .5f, display.y * .5f - 190.f), mx(mn.x + w, display.y * .5f + 190.f);
    GlowRect(dl, mn, mx, 16.f, col::accent, 30.f, 0.3f);
    dl->AddRectFilled(mn, mx, col::card, Corner(16.f));
    dl->AddRect(mn, mx, col::borderHi, Corner(16.f), 0, 1.f);
    DrawIcon(dl, Icon::Ban, ImVec2((mn.x + mx.x) * .5f, mn.y + 56.f), 44.f, col::accent, 2.4f);
    TxtC(dl, F.title, ImVec2(mn.x, mn.y + 90.f), ImVec2(mx.x, mn.y + 134.f), col::text, "Access revoked");
    std::string msg = st_["banned"].asStr();
    NoteSeen(msg);
    ImVec2 ms = F.body->CalcTextSizeA(F.body->FontSize, 100000.f, w - 80.f, msg.c_str());
    dl->AddText(F.body, F.body->FontSize, ImVec2(mn.x + 40.f, mn.y + 150.f), col::textDim, msg.c_str(),
                nullptr, w - 80.f);
    std::string mid = "Machine ID:  " + ui::Private(st_["machine_id"].asStr());
    float y = mn.y + 150.f + ms.y + 22.f;
    TxtC(dl, F.body, ImVec2(mn.x, y), ImVec2(mx.x, y + 22.f), col::textMute, mid.c_str());
    ImGui::SetCursorScreenPos(ImVec2((mn.x + mx.x) * .5f - 90.f, y + 40.f));
    if (ui::Btn("banned.copy", "Copy machine ID", Icon::Copy, BtnStyle::Ghost, true, 180.f)) {
        ImGui::SetClipboardText(st_["machine_id"].asStr().c_str());
        Toast("Copied.", true);
    }
}

}  // namespace vg
