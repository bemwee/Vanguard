// pages_restore.cpp - Dashboard, Connect, Channels, Members, Verify, Saved copies, Activity
#include <algorithm>
#include <cmath>
#include <cstring>
#include "pagekit.h"
#include "pages.h"

namespace vg {
namespace {

using namespace pg;

// Shared: the Copy / Pull action bar
struct BarResult {
    bool go = false, cancel = false;
};

BarResult ActionBar(App& a, const char* id, const std::string& info, bool working, const std::string& goLabel,
                    Icon goIcon, bool goEnabled) {
    BarResult r;
    const Json& st = a.St();
    bool busy = !st["busy"].asStr().empty();
    bool loader = IsLoader(st["busy"].asStr());
    if (ui::CardBegin(id)) {
        float rightW = 520.f;
        float leftW = std::max(120.f, ui::Avail() - rightW - 20.f);
        ui::ColumnBegin(leftW);
        ui::Text(info, col::text);
        if (working) {
            long long tot = st["progress"]["total"].asInt(), done = st["progress"]["done"].asInt();
            ui::Progress(tot > 0 ? (float)done / (float)tot : -1.f);
            if (!st["progress"]["text"].asStr().empty())
                ui::Note(st["progress"]["text"].asStr());
        }
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 20.f);
        ui::ColumnBegin(rightW);
        bool dry = st["cfg"]["options"]["dry_run"].asBool();
        if (ui::Switch((std::string(id) + ".dry").c_str(), "Dry run (just show what would happen)", &dry))
            a.Do("app.setCfg", jobj({{"key", "options.dry_run"}, {"value", dry}}));
        if (busy && !loader) {
            if (ui::Btn((std::string(id) + ".cancel").c_str(), "Cancel", Icon::Square, BtnStyle::Ghost))
                r.cancel = true;
            ImGui::SameLine(0.f, 10.f);
        }
        if (ui::Btn((std::string(id) + ".go").c_str(), goLabel.c_str(), goIcon, BtnStyle::Primary,
                    goEnabled && !busy))
            r.go = true;
        ui::ColumnEnd();
    }
    ui::CardEnd();
    return r;
}

void BusyNotice(App& a, bool mine) {
    const std::string b = a.St()["busy"].asStr();
    if (!b.empty() && !mine && !IsLoader(b)) {
        ui::Callout("'" + b + "' is running - this page unlocks when it finishes.", 0);
        ui::Gap(12.f);
    }
}

// Dashboard
struct Dashboard : PageBase {
    Fetch feed;

    void Show(App&) override { feed.Reset(); }

    static bool StatCard(const char* id, float w, const char* label, long long value,
                         const std::string& small, const std::string& note, float frac, ImU32 tone, Icon ic) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 mn = ImGui::GetCursorScreenPos(), mx(mn.x + w, mn.y + 132.f);
        bool hov = false;
        ImGui::PushID(id);
        bool clicked = Hit("##stat", mn, mx, &hov);
        ImGuiID gid = ImGui::GetItemID();
        ImGui::PopID();
        DebugPoints()[id] = ImVec2((mn.x + mx.x) * .5f, (mn.y + mx.y) * .5f);
        float h = Anim().Smooth(gid, hov ? 1.f : 0.f, 14.f);
        float shown = Anim().Smooth(gid + 11, (float)value, 7.f, 0.f);
        float bar = Anim().Smooth(gid + 12, Clamp01(frac), 5.f, 0.f);
        Card(dl, mn, mx, h);
        Txt(dl, F.small, ImVec2(mn.x + 20.f, mn.y + 18.f), Fade(col::textDim), label);
        std::string v = Commas((long long)std::llround(shown));
        Txt(dl, F.big, ImVec2(mn.x + 20.f, mn.y + 38.f), Fade(col::text), v.c_str());
        if (!small.empty())
            Txt(dl, F.body, ImVec2(mn.x + 24.f + TextSz(F.big, v.c_str()).x, mn.y + 62.f),
                Fade(col::textMute), small.c_str());
        dl->AddCircleFilled(ImVec2(mx.x - 36.f, mn.y + 38.f), 20.f, Fade(Mix(col::card, tone, 0.2f)), 24);
        DrawIcon(dl, ic, ImVec2(mx.x - 36.f, mn.y + 38.f), 20.f, Fade(tone), 1.7f);
        Txt(dl, F.small, ImVec2(mn.x + 20.f, mn.y + 96.f), Fade(col::textDim),
            Fit(F.small, note, w - 40.f).c_str());
        dl->AddRectFilled(ImVec2(mn.x + 20.f, mx.y - 14.f), ImVec2(mx.x - 20.f, mx.y - 10.f),
                          Fade(col::border), 2.f);
        if (bar > 0.002f)
            dl->AddRectFilled(ImVec2(mn.x + 20.f, mx.y - 14.f),
                              ImVec2(mn.x + 20.f + (w - 40.f) * bar, mx.y - 10.f), Fade(tone), 2.f);
        ImGui::SetCursorScreenPos(mn);
        ImGui::Dummy(ImVec2(w, 132.f));
        return clicked;
    }

    void Draw(App& a) override {
        const Json& s = a.St();
        bool connected = s["connected"].asBool();
        ui::Title("Dashboard", "Your restore at a glance - the numbers below are live from your bot.");
        ui::Tag(connected ? "Online - " + s["bot_name"].asStr() : "Not connected",
                connected ? col::good : col::warn, "dash.status");
        ui::Gap(16.f);

        // Six stat cards
        const Json& snap = s["snap"];
        long long ct = Cnt(s["channel_counts"], 0), ctt = Cnt(s["channel_counts"], 1);
        long long mReady = Cnt(s["member_counts"], 0), mVer = Cnt(s["member_counts"], 1),
                  mTot = Cnt(s["member_counts"], 2);
        long long guilds = (long long)s["guilds"].size();
        std::string gl;
        for (size_t i = 0; i < s["guilds"].size() && i < 3; i++)
            gl += (i ? ", " : "") + s["guilds"].at(i)["name"].asStr();
        if (guilds > 3)
            gl += "...";
        std::string tname = "Pick a target at the top";
        for (const Json& g : s["guilds"].arr())
            if (g["id"].asStr() == s["cfg"]["target_guild"].asStr())
                tname = g["name"].asStr();
        float cw = std::floor((ui::Avail() - 32.f) / 3.f);

        struct Spec {
            const char* id;
            const char* label;
            long long v;
            std::string small, note;
            float frac;
            ImU32 tone;
            Icon ic;
            Page go;
        };

        std::vector<Spec> specs = {
            {"dash.stat.servers", "Servers the bot is in", guilds, "", connected ? gl : "Connect to see them",
             connected ? 1.f : 0.f, col::accent, Icon::Server, Page::Connect},
            {"dash.stat.members", "Members in the old server", snap.isObj() ? snap["members"].asInt() : 0, "",
             snap.isObj() ? (snap["members_error"].asStr().empty()
                                 ? snap["name"].asStr() + " - " +
                                       (snap["label"].asStr() == "live" ? "read live" : "saved copy")
                                 : "Turn on 'Server Members Intent' in the Developer Portal")
                          : "Pick a source at the top",
             snap.isObj() ? 1.f : 0.f, IM_COL32(94, 162, 255, 255), Icon::Users, Page::Members},
            {"dash.stat.verified", "Verified members", mVer, mTot ? "/ " + Commas(mTot) : "",
             mTot ? std::to_string((int)std::lround(100.0 * (double)mVer / (double)mTot)) +
                        "% of the old server"
                  : "Nobody yet",
             mTot ? (float)mVer / (float)mTot : 0.f, col::good, Icon::Check, Page::Verify},
            {"dash.stat.channels", "Channels ticked", ct, ctt ? "/ " + Commas(ctt) : "",
             ctt ? "Ready to copy" : "No source yet", ctt ? (float)ct / (float)ctt : 0.f,
             IM_COL32(176, 124, 255, 255), Icon::Hash, Page::Channels},
            {"dash.stat.logins", "Saved logins", s["verify"]["logins"].asInt(), "",
             "Members who pressed Authorize", s["verify"]["logins"].asInt() > 0 ? 1.f : 0.f, col::warn,
             Icon::Key, Page::Verify},
            {"dash.stat.target", "Channels in the new server", s["target_channels"].asInt(), "", tname,
             s["target_channels"].asInt() > 0 ? 1.f : 0.f, col::accent, Icon::Folder, Page::Channels},
        };
        (void)mReady;
        for (size_t i = 0; i < specs.size(); i++) {
            const Spec& sp = specs[i];
            if (i % 3)
                ImGui::SameLine(0.f, 16.f);
            if (StatCard(sp.id, cw, sp.label, sp.v, sp.small, sp.note, sp.frac, sp.tone, sp.ic))
                a.GoTo(sp.go);
            if (i % 3 == 2 && i + 1 < specs.size())
                ImGui::Dummy(ImVec2(1.f, 6.f));
        }
        ui::Gap(16.f);

        // The moderation bot
        if (ui::CardBegin(
                "dash.bot", "Moderation bot",
                "Turn the bot on to use Moderation, Auto Mod, Anti-Raid, slash commands and the buttons. It stays on while this window is open.")) {
            a.BotButton(true);
            if (const Json& off = s["engine"]["unguarded"]; off.size()) {
                std::string where = off.at(0).asStr();
                if (off.size() > 1)
                    where += " and " + std::to_string(off.size() - 1) + " more";
                ui::Gap(8.f);
                ui::Callout("Anti-Nuke is not protecting " + where + ". It needs a Premium key now.", 1);
                if (ui::Btn("dash.key", "Enter a key", Icon::Key))
                    a.GoTo(Page::License);
                ui::Gap(8.f);
            }

            struct Q {
                const char* id;
                const char* label;
                Icon ic;
                Page p;
            };

            const Q qs[] = {{"dash.go.moderation", "Moderation", Icon::Shield, Page::Moderation},
                            {"dash.go.modtools", "Mod Tools", Icon::Wrench, Page::ModTools},
                            {"dash.go.cases", "Cases", Icon::Folder, Page::Cases},
                            {"dash.go.automod", "Auto Moderation", Icon::Bolt, Page::AutoMod},
                            {"dash.go.antiraid", "Anti-Raid", Icon::Alert, Page::AntiRaid},
                            {"dash.go.modules", "All modules", Icon::Modules, Page::Modules}};
            for (size_t i = 0; i < 6; i++) {
                if (i && ImGui::GetCursorScreenPos().x + 160.f <
                             ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - 80.f)
                    ImGui::SameLine(0.f, 8.f);
                if (ui::Btn(qs[i].id, qs[i].label, qs[i].ic, BtnStyle::Ghost))
                    a.GoTo(qs[i].p);
            }
        }
        ui::CardEnd();
        ui::Gap(16.f);

        // Checklist + recent activity
        struct Step {
            const char* t;
            const char* d;
            bool done;
            Page go;
        };

        const Json& rep = s["report"];
        bool chDone = rep["kind"].asStr() == "channels"
                          ? (!rep["dry"].asBool() && rep["failed"].size() == 0)
                          : (rep["kind"].asStr() == "members" && !rep["dry"].asBool());
        std::vector<Step> steps = {
            {"Connect your bot", "Paste the bot token so Vanguard can see your servers.", connected,
             Page::Connect},
            {"Pick the old (inactive) server",
             "Use the Source box at the top - a live server or a saved copy.", snap.isObj(), Page::Channels},
            {"Pick the new (active) server", "Use the Target box at the top.",
             !s["cfg"]["target_guild"].asStr().empty() && s["target_loaded"].asBool(), Page::Channels},
            {"Copy the channels", "Tick the ones you want and press Copy.", chDone, Page::Channels},
            {"Let your members verify", "Start the verify page and send them the link.",
             s["verify"]["logins"].asInt() > 0, Page::Verify},
            {"Pull the members across", "Everyone who verified is added to the new server.",
             rep["kind"].asStr() == "members" && !rep["dry"].asBool() && rep["counts"]["added"].asInt() > 0,
             Page::Members},
        };
        int next = -1;
        for (size_t i = 0; i < steps.size(); i++)
            if (!steps[i].done) {
                next = (int)i;
                break;
            }
        std::vector<float> w = ui::Columns(2, 16.f);
        w[0] = std::floor(ui::Avail() * 0.58f);
        w[1] = ui::Avail() - w[0] - 16.f;
        ui::ColumnBegin(w[0]);
        if (ui::CardBegin("dash.steps", "Restore checklist",
                          "Follow these in order - the highlighted one is next.")) {
            if (next >= 0) {
                if (ui::Btn("dash.next", ("Next: " + std::string(steps[(size_t)next].t)).c_str(),
                            Icon::Arrow))
                    a.GoTo(steps[(size_t)next].go);
                ui::Gap(12.f);
            } else {
                ui::Callout("Everything on the list is done.", 3);
                ui::Gap(12.f);
            }
            ImDrawList* dl = ImGui::GetWindowDrawList();
            for (size_t i = 0; i < steps.size(); i++) {
                ImVec2 mn = ImGui::GetCursorScreenPos(), mx(mn.x + ui::Avail(), mn.y + 62.f);
                bool hov = false;
                std::string id = "dash.step." + std::to_string(i);
                ImGui::PushID(id.c_str());
                bool clicked = Hit("##step", mn, mx, &hov);
                ImGui::PopID();
                DebugPoints()[id] = ImVec2((mn.x + mx.x) * .5f, (mn.y + mx.y) * .5f);
                bool isNext = (int)i == next;
                if (isNext) {
                    dl->AddRectFilled(mn, mx, Fade(Mix(col::card, col::accentDim, 0.4f)), Corner(10.f));
                    dl->AddRect(mn, mx, Fade(col::borderHi), Corner(10.f), 0, 1.f);
                } else if (hov)
                    dl->AddRectFilled(mn, mx, Fade(col::cardHi), Corner(10.f));
                ImVec2 c(mn.x + 30.f, (mn.y + mx.y) * .5f);
                if (steps[i].done) {
                    dl->AddCircleFilled(c, 14.f, Fade(col::good), 20);
                    DrawIcon(dl, Icon::Check, c, 16.f, Fade(IM_COL32(10, 20, 14, 255)), 2.2f);
                } else {
                    dl->AddCircle(c, 14.f, Fade(isNext ? col::accent : col::borderHi), 20, 1.6f);
                    TxtC(dl, F.small, ImVec2(c.x - 14.f, c.y - 14.f), ImVec2(c.x + 14.f, c.y + 14.f),
                         Fade(isNext ? col::accentHi : col::textDim), std::to_string(i + 1).c_str());
                }
                Txt(dl, F.body, ImVec2(mn.x + 58.f, mn.y + 11.f),
                    Fade(steps[i].done ? col::textDim : col::text), steps[i].t);
                Txt(dl, F.small, ImVec2(mn.x + 58.f, mn.y + 34.f), Fade(col::textMute),
                    Fit(F.small, steps[i].d, mx.x - mn.x - 100.f).c_str());
                DrawIcon(dl, Icon::Arrow, ImVec2(mx.x - 22.f, c.y), 14.f,
                         Fade(hov ? col::accentHi : col::textMute), 1.6f);
                ImGui::SetCursorScreenPos(ImVec2(mn.x, mx.y + 4.f));
                ImGui::Dummy(ImVec2(ui::Avail(), 0.f));
                if (clicked)
                    a.GoTo(steps[i].go);
            }
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        if (ui::CardBegin("dash.feed", "Recent activity")) {
            feed.Ensure(a, "app.logs", jobj({{"max", 80}}), std::to_string(s["rev"].asInt()));
            std::vector<const Json*> lines;
            const std::vector<Json>& all = feed.data().arr();
            for (size_t i = all.size(); i-- > 0 && lines.size() < 7;)
                if (all[i]["level"].asStr() != "debug")
                    lines.push_back(&all[i]);
            if (lines.empty())
                ui::Note("Nothing yet - actions you take will show up here.", col::textMute);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            for (const Json* l : lines) {
                ImVec2 p = ImGui::GetCursorScreenPos();
                ImU32 c = ui::LevelColour((*l)["level"].asStr());
                dl->AddCircleFilled(ImVec2(p.x + 6.f, p.y + 10.f), 4.f, Fade(c), 12);
                float tw = ui::Avail() - 22.f;
                std::string t = (*l)["text"].asStr();
                NoteSeen(t);
                ImVec2 sz = F.small->CalcTextSizeA(F.small->FontSize, 100000.f, tw, t.c_str());
                dl->AddText(F.small, F.small->FontSize, ImVec2(p.x + 20.f, p.y + 2.f), Fade(col::text),
                            t.c_str(), nullptr, tw);
                Txt(dl, F.small, ImVec2(p.x + 20.f, p.y + 4.f + sz.y), Fade(col::textMute),
                    Clock((*l)["ts"].asNum()).c_str());
                ImGui::Dummy(ImVec2(ui::Avail(), sz.y + F.small->FontSize + 14.f));
            }
        }
        ui::CardEnd();
        ui::ColumnEnd();
    }
};

// Connect
struct Connect : PageBase {
    std::string token, cid, csec, redir;
    double port = 8765;
    bool loaded = false;

    void Show(App&) override {
        loaded = false;
        token.clear();
        csec.clear();
    }

    void Draw(App& a) override {
        const Json& s = a.St();
        const Json& c = s["cfg"];
        if (!loaded) {
            cid = c["client_id"].asStr();
            redir = c["redirect_uri"].asStr();
            port = c["callback_port"].asNum(8765);
            loaded = true;
        }
        // filled in by the bot after connecting
        else if (cid.empty() && !c["client_id"].asStr().empty())
            cid = c["client_id"].asStr();
        ui::Title("Connect",
                  "Link your Discord bot. You only do this once - it reconnects by itself next time.");
        if (!s["verify"]["problem"].asStr().empty()) {
            ui::Callout(s["verify"]["problem"].asStr(), 1);
            ui::Gap(10.f);
        }
        if (!c["last_error"].asStr().empty()) {
            ui::Callout("Vanguard couldn't save your settings: " + c["last_error"].asStr(), 2);
            ui::Gap(10.f);
        }
        bool connecting = s["busy"].asStr() == "Connect";
        std::vector<float> w = ui::Columns(2, 20.f);
        ui::ColumnBegin(w[0]);
        if (ui::CardBegin("con.token", "Bot token", "Lets Vanguard read your servers and create channels.")) {
            ui::Input("con.token.in", "Token", token,
                      c["has_bot_token"].asBool() ? "A token is saved - paste a new one to replace it"
                                                  : "Paste the bot token here",
                      0.f, true, true);
            ui::Gap(8.f);
            if (ui::Btn("con.connect", "Save & connect", Icon::Bolt, BtnStyle::Primary, !connecting))
                SaveAndConnect(a);
            ImGui::SameLine(0.f, 14.f);
            ImGui::BeginGroup();
            ImGui::Dummy(ImVec2(1.f, 10.f));
            ui::Note(s["connected"].asBool() ? "Connected as " + s["bot_name"].asStr() + " - " +
                                                   pg::Plural((long long)s["guilds"].size(), "server")
                     : connecting            ? "Connecting..."
                                             : "");
            ImGui::EndGroup();
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("con.oauth", "Member logins (OAuth2)",
                          "Needed to bring members back - they approve it once on the verify page.")) {
            ui::Input("con.cid", "Client ID", cid, "Filled in automatically after you connect");
            ui::Gap(8.f);
            ui::Input("con.csec", "Client Secret", csec,
                      c["has_client_secret"].asBool() ? "A secret is saved - paste a new one to replace it"
                                                      : "Paste the Client Secret",
                      0.f, true);
            ui::Note("Saved securely. Leave blank to keep the one you already saved.", col::textMute);
            ui::Gap(8.f);
            ui::Input("con.redir", "Redirect address", redir, "http://localhost:8765/callback");
            ui::Note("Must be added in the Developer Portal under OAuth2 > Redirects, and end in /callback.",
                     col::textMute);
            ui::Gap(8.f);
            ui::Num("con.port", "Port", port, 1024, 65535, 140.f);
            ui::Note("The verify page listens here on your computer.", col::textMute);
            ui::Gap(10.f);
            if (ui::Btn("con.save", "Save these settings", Icon::Check, BtnStyle::Ghost))
                SaveSettings(a);
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 20.f);
        ui::ColumnBegin(w[1]);
        if (ui::CardBegin("con.how", "Where do I find these?")) {
            const char* steps[] = {
                "Go to discord.com/developers/applications and open your application.",
                "Left menu: Bot > Reset Token > copy it. Also switch on 'Server Members Intent' there.",
                "Left menu: OAuth2 > copy the Client ID and Client Secret (Reset Secret if you need a new one).",
                "Still in OAuth2, under Redirects, add the Redirect address shown here exactly as written.",
                "Invite the bot to both servers with the Create Invite, Manage Channels and Manage Roles permissions."};
            for (int i = 0; i < 5; i++) {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                ImVec2 p = ImGui::GetCursorScreenPos();
                dl->AddCircleFilled(ImVec2(p.x + 12.f, p.y + 12.f), 11.f, Fade(col::accentDim), 18);
                TxtC(dl, F.small, ImVec2(p.x + 1.f, p.y + 1.f), ImVec2(p.x + 23.f, p.y + 23.f),
                     Fade(col::accentHi), std::to_string(i + 1).c_str());
                float tw = ui::Avail() - 36.f;
                NoteSeen(steps[i]);
                ImVec2 sz = F.body->CalcTextSizeA(F.body->FontSize, 100000.f, tw, steps[i]);
                dl->AddText(F.body, F.body->FontSize, ImVec2(p.x + 34.f, p.y + 3.f), Fade(col::text),
                            steps[i], nullptr, tw);
                ImGui::Dummy(ImVec2(ui::Avail(), std::max(26.f, sz.y + 10.f)));
            }
            ui::Gap(6.f);
            ui::Note(
                "Your token never leaves this computer. It is kept in your Vanguard folder (on Windows it is encrypted for your account) and is never shown again after you save it.");
        }
        ui::CardEnd();
        ui::ColumnEnd();
    }

    void SaveAndConnect(App& a) {
        std::string v = token;
        auto connect = [&a]() {
            a.Do("app.connect");
        };
        if (!v.empty()) {
            token.clear();
            RunSeq(a, {{"app.setSecret", jobj({{"name", "bot_token"}, {"value", v}})}},
                   [&a]() { a.Do("app.connect"); });
        } else if (!a.St()["cfg"]["has_bot_token"].asBool())
            Toast("Paste your bot token first.", false);
        else
            connect();
    }

    /// http://localhost:8765/callback + 9000 -> http://localhost:9000/callback (only for addresses that point
    /// at this computer)
    static std::string FollowPort(const std::string& uri, long long port) {
        static const char* const heads[] = {"http://localhost", "http://127.0.0.1"};
        for (const char* h : heads) {
            size_t n = std::strlen(h);
            if (uri.compare(0, n, h) != 0)
                continue;
            // skip ":port"
            size_t at = n;
            while (at < uri.size() && uri[at] != '/')
                at++;
            return std::string(h) + ":" + std::to_string(port) + uri.substr(at);
        }
        return uri;
    }

    void SaveSettings(App& a) {
        if (port < 1024 || port > 65535 || port != std::floor(port)) {
            Toast("The port must be a whole number between 1024 and 65535.", false);
            return;
        }
        std::string redirOut = trim(redir);
        const Json& saved = a.St()["cfg"];
        // changed only the port: keep the address in step with it
        if (redirOut == saved["redirect_uri"].asStr())
            redirOut = FollowPort(redirOut, (long long)port);
        std::vector<std::pair<std::string, Json>> steps = {
            {"app.setCfg", jobj({{"key", "client_id"}, {"value", trim(cid)}})},
            {"app.setCfg", jobj({{"key", "redirect_uri"}, {"value", redirOut}})},
            {"app.setCfg", jobj({{"key", "callback_port"}, {"value", (long long)port}})}};
        if (!trim(csec).empty()) {
            steps.push_back({"app.setSecret", jobj({{"name", "client_secret"}, {"value", trim(csec)}})});
            csec.clear();
        }
        RunSeq(a, steps, []() { Toast("Saved.", true); });
    }
};

// Channels
struct Channels : PageBase {
    Fetch view;
    std::string filter;
    bool inited = false;

    void Show(App&) override {
        view.Reset();
        inited = false;
    }

    static Icon TypeIcon(int t) {
        return t == 4                 ? Icon::Folder
               : t == 2               ? Icon::Signal
               : t == 5               ? Icon::Chat
               : (t == 15 || t == 16) ? Icon::List
                                      : Icon::Hash;
    }

    void SetOne(App& a, int idx, bool on) {
        Json& rows = view.mut();
        if (idx < 0 || idx >= (int)rows.size())
            return;
        std::string id = rows.arr()[(size_t)idx]["id"].asStr();
        bool cat = rows.arr()[(size_t)idx]["is_cat"].asBool();
        for (Json& r : rows.arrMut())
            if (r["id"].asStr() == id || (cat && r["parent_id"].asStr() == id))
                r["included"] = on;
        a.Do("app.setChannel", jobj({{"id", id}, {"on", on}}));
    }

    void SetAll(App& a, bool on) {
        Json ids = Json::array();
        bool filtered = !trim(filter).empty();
        for (Json& r : view.mut().arrMut()) {
            r["included"] = on;
            if (filtered)
                ids.push(r["id"].asStr());
        }
        Json p = jobj({{"on", on}});
        if (filtered)
            p["ids"] = ids;
        a.Do("app.setChannels", p);
    }

    void Draw(App& a) override {
        const Json& s = a.St();
        if (!inited) {
            filter = s["cfg"]["ui"]["channel_filter"].asStr();
            inited = true;
        }
        long long ticked = Cnt(s["channel_counts"], 0), total = Cnt(s["channel_counts"], 1);
        bool copying = s["busy"].asStr() == "Copy channels";
        ui::Title(
            "Channels",
            "Tick the channels you want in the new server. Categories keep their channels, and anything already there is skipped.");
        ui::Tag(std::to_string(ticked) + " of " + std::to_string(total) + " ticked", col::accentHi,
                "ch.count");
        ui::Gap(14.f);
        a.RestoreBar();
        ui::Gap(14.f);
        BusyNotice(a, copying);
        const Json& snap = s["snap"];
        std::string key = std::to_string(s["rev"].asInt()) + "|" + filter;
        view.Ensure(a, "app.channels", jobj({{"filter", filter}}), key);
        const std::vector<Json>& rows = view.data().arr();
        if (ui::CardBegin("ch.card")) {
            std::vector<float> w = ui::Columns(1);
            if (ui::Input("ch.search", nullptr, filter, "Search channels...", 300.f)) {
                Query(a, "app.setCfg", jobj({{"key", "ui.channel_filter"}, {"value", filter}}), nullptr);
                view.b->key = "~";
                view.b->at = -10;
            }
            ImGui::SameLine(0.f, 12.f);
            ImGui::BeginGroup();
            bool sh = !trim(filter).empty();
            if (ui::Btn("ch.tick", sh ? "Tick shown" : "Tick all", Icon::Check, BtnStyle::Ghost))
                SetAll(a, true);
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("ch.untick", sh ? "Untick shown" : "Untick all", Icon::Close, BtnStyle::Ghost))
                SetAll(a, false);
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("ch.reload", "Reload", Icon::Restore, BtnStyle::Ghost,
                        snap.isObj() && s["busy"].asStr().empty()))
                a.Do("app.reloadSource");
            ImGui::EndGroup();
            ui::Gap(10.f);
            if (!snap.isObj() || rows.empty()) {
                ui::Text(snap.isObj() ? (sh ? "No channels match that." : "This server has no channels.")
                                      : "Pick the old server (Source) at the top to see its channels.",
                         col::textMute);
            }
            ui::ListResult lr = ui::List(
                "ch.list", (int)rows.size(), 40.f,
                std::min(420.f, std::max(120.f, (float)rows.size() * 40.f)),
                [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                    const Json& r = rows[(size_t)i];
                    bool inc = r["included"].asBool(), cat = r["is_cat"].asBool();
                    float ind = r["depth"].asInt() > 0 ? 30.f : 0.f;
                    DrawTick(dl, ImVec2(mn.x + 24.f + ind, (mn.y + mx.y) * .5f), inc);
                    DrawIcon(dl, TypeIcon((int)r["type"].asInt()),
                             ImVec2(mn.x + 58.f + ind, (mn.y + mx.y) * .5f), 16.f,
                             Fade(inc ? col::accentHi : col::textMute), 1.6f);
                    ui::Cell(dl, mn, 78.f + ind, mx.x - mn.x - 330.f - ind, r["name"].asStr(),
                             inc ? (cat ? col::text : col::textDim) : col::textMute, cat ? F.mid : F.body);
                    if (!cat) {
                        std::string tn = r["type_name"].asStr();
                        TxtR(dl, F.small, ImVec2(mx.x - 150.f, mn.y + 20.f - F.small->FontSize * .5f),
                             Fade(col::textMute), tn.c_str());
                    }
                    if (r["in_target"].isBool() && r["in_target"].asBool())
                        TxtR(dl, F.small, ImVec2(mx.x - 18.f, mn.y + 20.f - F.small->FontSize * .5f),
                             Fade(col::good), "Already there");
                });
            if (lr.clicked >= 0)
                SetOne(a, lr.clicked, !rows[(size_t)lr.clicked]["included"].asBool());
            if (snap.isObj())
                ui::Note(pg::Plural(snap["channels"].asInt(), "channel") + " in " + snap["name"].asStr() +
                             (sh ? " - " + std::to_string(rows.size()) + " shown" : ""),
                         col::textMute);
        }
        ui::CardEnd();
        ui::Gap(14.f);
        bool dry = s["cfg"]["options"]["dry_run"].asBool();
        std::string tn = "the active server";
        for (const Json& g : s["guilds"].arr())
            if (g["id"].asStr() == s["cfg"]["target_guild"].asStr())
                tn = g["name"].asStr();
        std::string info = snap.isObj() ? (s["cfg"]["target_guild"].asStr().empty()
                                               ? "Now pick the active server (Target) at the top"
                                               : pg::Plural(ticked, "channel") + " -> " + tn)
                                        : "Pick the old server (Source) at the top";
        BarResult br = ActionBar(a, "ch.bar", info, copying,
                                 dry ? "Dry run" : "Copy " + pg::Plural(ticked, "channel"), Icon::Copy, true);
        if (br.cancel)
            a.Do("app.cancel");
        if (br.go)
            Go(a, dry);
    }

    void Go(App& a, bool dry) {
        bool confirm = a.St()["cfg"]["options"]["confirm_before_run"].asBool();
        App* ap = &a;
        Query(a, "app.preflight", jobj({{"what", "channels"}}), [ap, confirm, dry](const Json& r) {
            if (!r["why"].asStr().empty()) {
                Toast(r["why"].asStr(), false);
                return;
            }
            if (confirm && !dry) {
                Query(*ap, "app.describe", jobj({{"what", "channels"}}), [ap](const Json& d) {
                    ui::Confirm("Copy these channels?", d["text"].asStr(),
                                "Copy " + pg::Plural(d["count"].asInt(), "channel"), false,
                                [ap]() { StartJob(*ap, "app.copyChannels"); });
                });
            } else
                StartJob(*ap, "app.copyChannels");
        });
    }
};

// Members
struct Members : PageBase {
    Fetch view;
    std::string text;
    int status = 0;
    bool inited = false;

    void Show(App&) override {
        view.Reset();
        inited = false;
    }

    static const char* StatusKey(int i) {
        static const char* k[] = {"all", "verified", "not_verified", "expired", "bot"};
        return k[i];
    }

    static ImU32 Tone(const std::string& st) {
        return st == "verified"     ? col::good
               : st == "expired"    ? col::warn
               : st == "bot"        ? IM_COL32(176, 124, 255, 255)
               : st == "login_only" ? IM_COL32(94, 162, 255, 255)
                                    : col::textDim;
    }

    void Draw(App& a) override {
        const Json& s = a.St();
        if (!inited) {
            text = s["cfg"]["ui"]["member_filter"].asStr();
            inited = true;
        }
        long long ready = Cnt(s["member_counts"], 0), ver = Cnt(s["member_counts"], 1),
                  tot = Cnt(s["member_counts"], 2);
        bool pulling = s["busy"].asStr() == "Pull members";
        ui::Title(
            "Members",
            "Only members who verified can be brought back - Discord requires their permission. Tick who you want.");
        ui::Tag(
            std::to_string(ready) + " ready - " + std::to_string(ver) + " verified of " + std::to_string(tot),
            col::accentHi, "mem.count");
        ui::Gap(14.f);
        a.RestoreBar();
        ui::Gap(14.f);
        BusyNotice(a, pulling);
        const Json& snap = s["snap"];
        if (snap.isObj() && !snap["members_error"].asStr().empty()) {
            ui::Callout(
                "Discord did not give Vanguard the member list. Switch on 'Server Members Intent' for your bot in the Developer Portal (Bot page), then press Reload on the Channels page.",
                1);
            ui::Gap(10.f);
        }
        if (ver == 0 && tot > 0) {
            ui::Callout(
                "Nobody has verified yet. Start the Verify page and send members the link - they show up here as soon as they press Authorize.",
                0);
            ui::Gap(10.f);
        }
        std::string key = std::to_string(s["rev"].asInt()) + "|" + text + "|" + StatusKey(status);
        view.Ensure(a, "app.members", jobj({{"text", text}, {"status", StatusKey(status)}, {"limit", 500}}),
                    key);
        const std::vector<Json>& rows = view.data()["rows"].arr();
        if (ui::CardBegin("mem.card")) {
            if (ui::Input("mem.search", nullptr, text, "Search name or ID...", 300.f)) {
                Query(a, "app.setCfg", jobj({{"key", "ui.member_filter"}, {"value", text}}), nullptr);
                view.b->at = -10;
            }
            ImGui::SameLine(0.f, 12.f);
            if (ui::Seg("mem.filter", status,
                        {"Everyone", "Verified", "Not verified", "Must re-verify", "Bots"}))
                view.b->at = -10;
            ui::Gap(10.f);
            if (ui::Btn("mem.tick", "Tick shown", Icon::Check, BtnStyle::Ghost))
                Tick(a, true);
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("mem.untick", "Untick shown", Icon::Close, BtnStyle::Ghost))
                Tick(a, false);
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("mem.export", "Export not-verified", Icon::Download, BtnStyle::Ghost, snap.isObj()))
                a.Do("app.exportUnverified", Json::object(), nullptr,
                     "Saved the list - find it in your Vanguard folder.");
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("mem.import", "Import logins", Icon::Plus, BtnStyle::Ghost))
                ImportLogins(a);
            ui::Gap(10.f);
            if (rows.empty())
                ui::Text(view.data()["total"].asInt()
                             ? "Nobody matches that."
                             : "No members yet - pick a source at the top, or let people verify.",
                         col::textMute);
            ui::ListResult lr = ui::List(
                "mem.list", (int)rows.size(), 52.f,
                std::min(440.f, std::max(120.f, (float)rows.size() * 52.f)),
                [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                    const Json& r = rows[(size_t)i];
                    bool inc = r["included"].asBool();
                    float cy = (mn.y + mx.y) * .5f;
                    DrawTick(dl, ImVec2(mn.x + 24.f, cy), inc);
                    std::string nm = r["name"].asStr();
                    Avatar(dl, ImVec2(mn.x + 62.f, cy), 15.f, inc ? col::accentDim : col::border,
                           nm.empty() ? "?" : nm.substr(0, 1).c_str());
                    Txt(dl, F.body, ImVec2(mn.x + 90.f, mn.y + 9.f), Fade(inc ? col::text : col::textMute),
                        Fit(F.body, nm, mx.x - mn.x - 330.f).c_str());
                    Txt(dl, F.small, ImVec2(mn.x + 90.f, mn.y + 30.f), Fade(col::textMute),
                        Fit(F.small,
                            "@" + (r["username"].asStr().empty() ? r["id"].asStr() : r["username"].asStr()) +
                                " - " + r["id"].asStr() +
                                (r["extra"].asBool() ? " - not in the saved list" : ""),
                            mx.x - mn.x - 330.f)
                            .c_str());
                    std::string st = r["status_text"].asStr();
                    ImU32 tc = Tone(r["status"].asStr());
                    ImVec2 ts = TextSz(F.small, st.c_str());
                    ImVec2 a2(mx.x - ts.x - 36.f, cy - 11.f), b2(mx.x - 14.f, cy + 11.f);
                    dl->AddRectFilled(a2, b2, Fade(Mix(col::card, tc, 0.18f)), Corner(11.f));
                    TxtC(dl, F.small, a2, b2, Fade(tc), st.c_str());
                });
            if (lr.clicked >= 0) {
                Json& rr = view.mut()["rows"];
                Json& row = rr.arrMut()[(size_t)lr.clicked];
                bool on = !row["included"].asBool();
                row["included"] = on;
                a.Do("app.setMember", jobj({{"id", row["id"].asStr()}, {"on", on}}));
            }
            ui::Note(Commas(view.data()["matching"].asInt()) + " match - " +
                         Commas(view.data()["total"].asInt()) + " total" +
                         (view.data()["matching"].asInt() > (long long)rows.size()
                              ? " - showing the first " + std::to_string(rows.size()) +
                                    ", use search to narrow down"
                              : ""),
                     col::textMute);
        }
        ui::CardEnd();
        ui::Gap(14.f);
        bool dry = s["cfg"]["options"]["dry_run"].asBool();
        std::string tn = "the active server";
        for (const Json& g : s["guilds"].arr())
            if (g["id"].asStr() == s["cfg"]["target_guild"].asStr())
                tn = g["name"].asStr();
        std::string info = pulling && s["progress"]["total"].asInt() > 0
                               ? std::to_string(s["progress"]["done"].asInt()) + " of " +
                                     std::to_string(s["progress"]["total"].asInt())
                           : s["cfg"]["target_guild"].asStr().empty()
                               ? "Pick the active server (Target) at the top"
                               : pg::Plural(ready, "verified member") + " ready -> " + tn;
        BarResult br = ActionBar(a, "mem.bar", info, pulling,
                                 dry ? "Dry run" : "Pull " + pg::Plural(ready, "member"), Icon::Users, true);
        if (br.cancel)
            a.Do("app.cancel");
        if (br.go)
            Go(a, dry);
    }

    void Tick(App& a, bool on) {
        for (Json& r : view.mut()["rows"].arrMut())
            r["included"] = on;
        a.Do("app.setMembers", jobj({{"on", on}, {"text", text}, {"status", StatusKey(status)}}));
    }

    static void ImportLogins(App& a) {
        std::string p = a.PickFile("Pick a logins file", "*.json;*.csv;*.txt");
        if (!p.empty())
            a.Do("app.importLogins", jobj({{"path", p}}), nullptr, "");
    }

    void Go(App& a, bool dry) {
        bool confirm = a.St()["cfg"]["options"]["confirm_before_run"].asBool();
        App* ap = &a;
        Query(a, "app.preflight", jobj({{"what", "members"}}), [ap, confirm, dry](const Json& r) {
            if (!r["why"].asStr().empty()) {
                Toast(r["why"].asStr(), false);
                return;
            }
            if (confirm && !dry) {
                Query(*ap, "app.describe", jobj({{"what", "members"}}), [ap](const Json& d) {
                    ui::Confirm("Pull these members?", d["text"].asStr(),
                                "Add " + pg::Plural(d["count"].asInt(), "member"), false,
                                [ap]() { StartJob(*ap, "app.pullMembers"); });
                });
            } else
                StartJob(*ap, "app.pullMembers");
        });
    }
    friend struct Verify;
};

// Verify
struct Verify : PageBase {
    Fetch link;

    void Show(App&) override { link.Reset(); }

    void Draw(App& a) override {
        const Json& s = a.St();
        const Json& v = s["verify"];
        const Json& c = s["cfg"];
        ui::Title(
            "Verify page",
            "Discord only lets a bot add someone to a server if that person approved it once. Members do that with a link.");
        ui::Tag(v["running"].asBool() ? "Listening" : "Stopped",
                v["running"].asBool() ? col::good : col::textDim, "ver.state");
        ui::Gap(14.f);
        if (!v["problem"].asStr().empty()) {
            ui::Callout(v["problem"].asStr(), 1);
            if (ui::Btn("ver.fix", "Fix it on the Connect page", Icon::Arrow, BtnStyle::Ghost))
                a.GoTo(Page::Connect);
            ui::Gap(12.f);
        }
        if (v["running"].asBool() && !v["public"].asBool()) {
            ui::Callout(
                "Right now only people on this computer can verify (the address says localhost). That is fine for testing yourself - see 'Working from home?' for everyone else.",
                0);
            ui::Gap(12.f);
        }
        if (!c["has_client_secret"].asBool()) {
            ui::Callout("Save your Client Secret on the Connect page - the verify page needs it.", 1);
            if (ui::Btn("ver.open", "Open Connect", Icon::Arrow, BtnStyle::Ghost))
                a.GoTo(Page::Connect);
            ui::Gap(12.f);
        }
        link.Ensure(a, "app.verifyLink", Json::object(),
                    c["client_id"].asStr() + "|" + c["redirect_uri"].asStr() + "|" +
                        std::to_string((long long)c["callback_port"].asNum()) + "|" +
                        std::to_string(v["running"].asBool()));
        std::string lk = link.data()["link"].asStr();
        std::vector<float> w = ui::Columns(2, 16.f);
        w[0] = std::floor(ui::Avail() * 0.58f);
        w[1] = ui::Avail() - w[0] - 16.f;
        ui::ColumnBegin(w[0]);
        if (ui::CardBegin(
                "ver.link", "Link for your members",
                "Post this link in your announcements. When someone presses Authorize they appear as Verified.")) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 mn = ImGui::GetCursorScreenPos(), mx(mn.x + ui::Avail(), mn.y + 40.f);
            dl->AddRectFilled(mn, mx, Fade(col::bg), Corner(8.f));
            dl->AddRect(mn, mx, Fade(col::border), Corner(8.f), 0, 1.f);
            std::string shown = lk.empty() ? "Fill in the Client ID on the Connect page first" : lk;
            Txt(dl, F.small, ImVec2(mn.x + 12.f, mn.y + 20.f - F.small->FontSize * .5f),
                Fade(lk.empty() ? col::textMute : col::text),
                Fit(F.small, shown, mx.x - mn.x - 24.f).c_str());
            ImGui::Dummy(ImVec2(ui::Avail(), 46.f));
            if (ui::Btn("ver.copy", "Copy link", Icon::Copy, BtnStyle::Ghost)) {
                if (lk.empty())
                    Toast("Fill in the Client ID on the Connect page first.", false);
                else {
                    ImGui::SetClipboardText(lk.c_str());
                    Toast("Link copied - send it to your members.", true);
                }
            }
            ImGui::SameLine(0.f, 10.f);
            bool running = v["running"].asBool();
            if (ui::Btn("ver.start", running ? "Stop verify page" : "Start verify page",
                        running ? Icon::Square : Icon::Bolt, running ? BtnStyle::Ghost : BtnStyle::Primary))
                a.Do(running ? "app.stopVerify" : "app.startVerify", Json::object(), [&a](const Json& r) {
                    a.RefreshSources();
                    (void)r;
                });
            ui::Gap(8.f);
            ui::Note("Keep Vanguard open while people verify.", col::textMute);
            ui::Gap(8.f);
            const char* steps[] = {"Press Start verify page.", "Copy the link and send it to your members.",
                                   "They log in to Discord and press Authorize - you see the count go up.",
                                   "When enough have verified, go to Members and press Pull."};
            for (int i = 0; i < 4; i++) {
                ui::Text(std::to_string(i + 1) + ".  " + steps[i], col::textDim);
            }
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        if (ui::CardBegin("ver.logins", "Saved logins")) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 p = ImGui::GetCursorScreenPos();
            Txt(dl, F.big, p, Fade(col::text), Commas(v["logins"].asInt()).c_str());
            DebugPoints()["ver.loginsCount"] = ImVec2(p.x + 20.f, p.y + 20.f);
            ImGui::Dummy(ImVec2(ui::Avail(), F.big->FontSize + 4.f));
            ui::Note("People who have already pressed Authorize. Vanguard keeps them fresh automatically.");
            ui::Gap(10.f);
            if (ui::Btn("ver.import", "Import logins file", Icon::Plus, BtnStyle::Ghost))
                Members::ImportLogins(a);
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("ver.home", "Working from home?")) {
            ui::Note(
                "The link points at your own computer (localhost), so only people on this PC can use it. To let the world verify, use a free tunnel such as Cloudflare Tunnel or ngrok, add its https address + /callback as the Redirect on the Connect page and in the Developer Portal.");
        }
        ui::CardEnd();
        ui::ColumnEnd();
    }
};

// Saved copies
struct Backups : PageBase {
    Fetch list;

    void Show(App&) override { list.Reset(); }

    void Draw(App& a) override {
        const Json& s = a.St();
        ui::Title(
            "Saved copies",
            "Vanguard saves a copy of your old server every time it reads it. If that server is ever lost, you can still restore from the copy.");
        ui::Callout(
            "A copy holds the channels, roles and member list - not messages. Use one as your Source (top left on the restore pages) once the original server is gone.",
            0);
        ui::Gap(12.f);
        bool idle = s["busy"].asStr().empty();
        if (ui::Btn("bak.save", "Save a copy now", Icon::Download, BtnStyle::Primary,
                    s["snap"].isObj() && idle))
            a.Do(
                "app.saveSnapshot", Json::object(),
                [this, &a](const Json&) {
                    list.Reset();
                    a.RefreshSources();
                },
                "Saved a copy.");
        ImGui::SameLine(0.f, 10.f);
        if (ui::Btn("bak.open", "Open Vanguard folder", Icon::Folder, BtnStyle::Ghost))
            a.Do("app.openPath");
        ui::Gap(14.f);
        list.Ensure(a, "app.snapshots", Json::object(),
                    std::to_string(s["snap"]["taken_at"].asNum()) + "|" + s["cfg"]["source"].asStr() + "|" +
                        std::to_string(rev_));
        const std::vector<Json>& rows = list.data().arr();
        if (rows.empty())
            ui::Text(
                "No saved copies yet. Pick a Source server at the top of Channels and one is saved automatically.",
                col::textMute);
        ui::ListResult lr = ui::List(
            "bak.list", (int)rows.size(), 58.f, std::min(420.f, std::max(80.f, (float)rows.size() * 58.f)),
            [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                const Json& r = rows[(size_t)i];
                float cy = (mn.y + mx.y) * .5f;
                DrawIcon(dl, Icon::Download, ImVec2(mn.x + 28.f, cy), 18.f, Fade(col::accentHi), 1.6f);
                Txt(dl, F.body, ImVec2(mn.x + 54.f, mn.y + 10.f), Fade(col::text),
                    Fit(F.body, r["name"].asStr(), mx.x - mn.x - 320.f).c_str());
                Txt(dl, F.small, ImVec2(mn.x + 54.f, mn.y + 33.f), Fade(col::textMute),
                    (r["when_text"].asStr() + " - " + pg::Plural(r["members"].asInt(), "member") + " - " +
                     pg::Plural(r["channels"].asInt(), "channel"))
                        .c_str());
                if (s["cfg"]["source"].asStr() == "snap:" + r["file"].asStr())
                    TxtR(dl, F.small, ImVec2(mx.x - 24.f, cy - 7.f), Fade(col::good), "In use");
            });
        if (lr.clicked >= 0)
            selected = lr.clicked;
        if (selected >= 0 && selected < (int)rows.size()) {
            const Json& r = rows[(size_t)selected];
            ui::Gap(10.f);
            bool inUse = s["cfg"]["source"].asStr() == "snap:" + r["file"].asStr();
            if (ui::Btn("bak.use", inUse ? "Already the source" : "Use as source", Icon::Check,
                        BtnStyle::Primary, !inUse))
                a.Do("app.setSource", jobj({{"key", "snap:" + r["file"].asStr()}}), [](const Json& o) {
                    if (!o["ok"].asBool())
                        Toast("Wait for the current job to finish first.", false);
                });
            ImGui::SameLine(0.f, 10.f);
            std::string file = r["file"].asStr();
            if (ui::Btn("bak.delete", "Delete this copy", Icon::Ban, BtnStyle::Ghost)) {
                App* ap = &a;
                Fetch* lp = &list;
                ui::Confirm("Delete this saved copy?",
                            "'" + r["name"].asStr() + "' from " + r["when_text"].asStr() +
                                " will be removed from this computer. This can't be undone.",
                            "Delete", true, [ap, lp, file, this]() {
                                ap->Do(
                                    "app.snapshotDelete", jobj({{"file", file}}),
                                    [ap, lp, this](const Json&) {
                                        lp->Reset();
                                        selected = -1;
                                        ap->RefreshSources();
                                        rev_++;
                                    },
                                    "Deleted.");
                            });
            }
        }
    }

    int selected = -1;
    long long rev_ = 0;
};

// Activity
struct Activity : PageBase {
    Fetch logs;
    int level = 0;

    void Show(App&) override { logs.Reset(); }

    void Draw(App& a) override {
        const Json& s = a.St();
        ui::Title("Activity & log",
                  "What the last run did, and a running log of everything Vanguard has done.");
        const Json& r = s["report"];
        if (ui::CardBegin("act.report", r.isObj()
                                            ? (r["kind"].asStr() == "channels" ? "Last run: copy channels"
                                                                               : "Last run: pull members")
                                            : "Last run")) {
            if (!r.isObj())
                ui::Text(
                    "Nothing has been run yet. Copy channels or pull members and the result shows up here.",
                    col::textMute);
            else
                DrawReport(a, r);
        }
        ui::CardEnd();
        ui::Gap(14.f);
        logs.Ensure(a, "app.logs", jobj({{"max", 500}}), std::to_string(s["rev"].asInt()));
        std::vector<const Json*> lines;
        for (const Json& l : logs.data().arr()) {
            const std::string lv = l["level"].asStr();
            if (level == 0 || (level == 1 && (lv == "warn" || lv == "error")) ||
                (level == 2 && lv == "error"))
                lines.push_back(&l);
        }
        if (ui::CardBegin("act.log", "Log")) {
            ui::Seg("act.level", level, {"All", "Warnings", "Errors"});
            ImGui::SameLine(0.f, 14.f);
            ImGui::BeginGroup();
            if (ui::Btn("act.copy", "Copy log", Icon::Copy, BtnStyle::Ghost)) {
                std::string all;
                for (const Json& l : logs.data().arr())
                    all +=
                        Clock(l["ts"].asNum()) + " [" + l["level"].asStr() + "] " + l["text"].asStr() + "\n";
                ImGui::SetClipboardText(all.c_str());
                Toast("Log copied.", true);
            }
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("act.folder", "Open folder", Icon::Folder, BtnStyle::Ghost))
                a.Do("app.openPath");
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("act.clear", "Clear", Icon::Close, BtnStyle::Ghost))
                a.Do("app.clearLogs", Json::object(), [this](const Json&) { logs.Reset(); }, "Log cleared.");
            ImGui::EndGroup();
            ui::Gap(10.f);
            ui::List(
                "act.lines", (int)lines.size(), 26.f, ui::FillHeight(80.f, 220.f),
                [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                    const Json& l = *lines[(size_t)i];
                    Txt(dl, F.small, ImVec2(mn.x + 14.f, mn.y + 13.f - F.small->FontSize * .5f),
                        Fade(col::textMute), Clock(l["ts"].asNum()).c_str());
                    std::string t = Fit(F.small, l["text"].asStr(), mx.x - mn.x - 110.f);
                    Txt(dl, F.small, ImVec2(mn.x + 92.f, mn.y + 13.f - F.small->FontSize * .5f),
                        Fade(ui::LevelColour(l["level"].asStr())), t.c_str());
                },
                -1, true);
        }
        ui::CardEnd();
    }

    static const char* ResultText(const std::string& k) {
        static const std::pair<const char*, const char*> t[] = {{"added", "Added"},
                                                                {"already", "Already in"},
                                                                {"would_add", "Would add"},
                                                                {"no_login", "Not verified"},
                                                                {"login_expired", "Must re-verify"},
                                                                {"bot", "Bot (skipped)"},
                                                                {"banned", "Banned there"},
                                                                {"blocked", "Blocked"},
                                                                {"full", "In too many servers"},
                                                                {"failed", "Failed"},
                                                                {"created", "Created"},
                                                                {"existing", "Already there"}};
        for (const auto& p : t)
            if (k == p.first)
                return p.second;
        return "";
    }

    static ImU32 Tone(const std::string& k) {
        return (k == "added" || k == "created")                           ? col::good
               : (k == "failed" || k == "banned" || k == "blocked")       ? col::accent
               : (k == "no_login" || k == "login_expired" || k == "full") ? col::warn
               : (k == "bot")                                             ? IM_COL32(176, 124, 255, 255)
                                                                          : IM_COL32(94, 162, 255, 255);
    }

    void DrawReport(App& a, const Json& r) {
        bool chan = r["kind"].asStr() == "channels";
        if (r["dry"].asBool()) {
            ui::Tag("Dry run", col::warn, "act.dry");
            ImGui::SameLine(0.f, 8.f);
        }
        if (r["cancelled"].asBool())
            ui::Tag("Stopped early", col::warn, "act.stopped");
        if (!r["aborted"].asStr().empty())
            ui::Callout(r["aborted"].asStr(), 2);
        ui::Gap(6.f);

        struct Row {
            std::string name, res, detail;
        };

        std::vector<Row> rows;
        if (chan) {
            ui::Tag(
                std::to_string(r["created"].size()) + (r["dry"].asBool() ? " would be created" : " created"),
                col::good, "act.created");
            ImGui::SameLine(0.f, 8.f);
            ui::Tag(std::to_string(r["existing"].size()) + " already there", IM_COL32(94, 162, 255, 255),
                    "act.existing");
            ImGui::SameLine(0.f, 8.f);
            ui::Tag(std::to_string(r["failed"].size()) + " failed",
                    r["failed"].size() ? col::accent : col::textDim, "act.failed");
            for (const Json& n : r["created"].arr())
                rows.push_back({n.asStr(), "created", ""});
            for (const Json& n : r["existing"].arr())
                rows.push_back({n.asStr(), "existing", ""});
            for (const Json& f : r["failed"].arr())
                rows.push_back({f.at(0).asStr(), "failed", f.at(1).asStr()});
        } else {
            int n = 0;
            for (size_t i = 0; i < r["counts"].size(); i++) {
                long long c = r["counts"].values()[i].asInt();
                if (!c)
                    continue;
                const std::string k = r["counts"].keys()[i];
                if (n++)
                    ImGui::SameLine(0.f, 8.f);
                ui::Tag(Commas(c) + " " + (*ResultText(k.c_str()) ? ResultText(k.c_str()) : k.c_str()),
                        Tone(k), ("act.count." + k).c_str());
            }
            for (const Json& x : r["results"].arr())
                rows.push_back({x["name"].asStr().empty() ? x["id"].asStr() : x["name"].asStr(),
                                x["result"].asStr(), x["detail"].asStr()});
        }
        ui::Gap(10.f);
        if (!rows.empty()) {
            ui::List("act.rows", (int)rows.size(), 34.f, std::min(300.f, (float)rows.size() * 34.f + 4.f),
                     [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                         const Row& rw = rows[(size_t)i];
                         float cy = (mn.y + mx.y) * .5f, w = mx.x - mn.x;
                         ui::Cell(dl, mn, 14.f, w * 0.34f, rw.name, col::text);
                         ImU32 tc = Tone(rw.res);
                         std::string tt = *ResultText(rw.res.c_str()) ? ResultText(rw.res.c_str()) : rw.res;
                         ImVec2 ts = TextSz(F.small, tt.c_str());
                         ImVec2 a2(mn.x + w * 0.38f, cy - 11.f), b2(a2.x + ts.x + 20.f, cy + 11.f);
                         dl->AddRectFilled(a2, b2, Fade(Mix(col::card, tc, 0.18f)), Corner(11.f));
                         TxtC(dl, F.small, a2, b2, Fade(tc), tt.c_str());
                         ui::Cell(dl, mn, w * 0.38f + ts.x + 36.f, w * 0.6f - ts.x - 40.f, rw.detail,
                                  col::textMute, F.small);
                     });
            if (rows.size() >= 1000 && !chan)
                ui::Note("Only the first 1,000 are shown here.", col::textMute);
        }
        if (!r["csv"].asStr().empty()) {
            ui::Gap(8.f);
            if (ui::Btn("act.csv", "Open the CSV report", Icon::Download, BtnStyle::Ghost))
                a.Do("app.openPath", jobj({{"path", r["csv"].asStr()}}));
        }
    }
};

}  // namespace

std::unique_ptr<PageBase> MakeRestorePage(Page p) {
    switch (p) {
        case Page::Dashboard:
            return std::make_unique<Dashboard>();
        case Page::Connect:
            return std::make_unique<Connect>();
        case Page::Channels:
            return std::make_unique<Channels>();
        case Page::Members:
            return std::make_unique<Members>();
        case Page::Verify:
            return std::make_unique<Verify>();
        case Page::Backups:
            return std::make_unique<Backups>();
        case Page::Activity:
            return std::make_unique<Activity>();
        default:
            return nullptr;
    }
}

}  // namespace vg
