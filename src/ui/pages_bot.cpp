// pages_bot.cpp - Bots, Profile, Presence, Modules, Customize
#include <algorithm>
#include <cmath>
#include "pagekit.h"
#include "pages.h"

namespace vg {
namespace {
using namespace pg;

// Bots
struct Bots : PageBase {
    Fetch list;
    long long rev = 0;

    void Show(App&) override { list.Reset(); }

    void Draw(App& a) override {
        ui::Title(
            "Bots",
            "Keep several bots in one place and switch between them with one click. Tokens are stored encrypted on this computer.");
        list.Ensure(a, "bots", Json::object(), std::to_string(rev) + "|" + a.St()["bot_name"].asStr());
        const std::vector<Json>& bots = list.data()["bots"].arr();
        if (ui::Btn("bots.add", "Add a bot", Icon::Plus))
            AddDialog(a);
        ui::Gap(14.f);
        if (bots.empty()) {
            ui::Callout("No bots saved yet. Add one with its token and it shows up here.", 0);
            ui::Gap(12.f);
        }
        float cw = std::floor((ui::Avail() - 16.f) / 2.f);
        for (size_t i = 0; i < bots.size(); i++) {
            const Json& b = bots[i];
            if (i % 2)
                ImGui::SameLine(0.f, 16.f);
            ui::ColumnBegin(cw);
            if (ui::CardBegin(("bots.card" + std::to_string(i)).c_str())) {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                ImVec2 p = ImGui::GetCursorScreenPos();
                Avatar(dl, ImVec2(p.x + 24.f, p.y + 26.f), 22.f,
                       b["active"].asBool() ? col::accent : col::accentDim,
                       Initial(b["name"].asStr()).c_str());
                Txt(dl, F.mid, ImVec2(p.x + 60.f, p.y + 6.f), Fade(col::text),
                    Fit(F.mid, b["name"].asStr(), cw - 200.f).c_str());
                Txt(dl, F.small, ImVec2(p.x + 60.f, p.y + 32.f), Fade(col::textMute),
                    ("Discord name: " +
                     (b["bot_user"].asStr().empty() ? std::string("?") : b["bot_user"].asStr()))
                        .c_str());
                if (b["active"].asBool()) {
                    ImVec2 ts = TextSz(F.small, "In use");
                    ImVec2 a1(p.x + ui::Avail() - ts.x - 22.f, p.y + 12.f), b1(p.x + ui::Avail(), p.y + 34.f);
                    dl->AddRectFilled(a1, b1, Fade(Mix(col::card, col::good, 0.2f)), 11.f);
                    TxtC(dl, F.small, a1, b1, Fade(col::good), "In use");
                }
                ImGui::Dummy(ImVec2(ui::Avail(), 54.f));
                ui::Note(b["last_used"].asStr().empty() ? "Not used yet"
                                                        : "Last used " + StampIso(b["last_used"].asStr()),
                         col::textMute);
                ui::Gap(8.f);
                std::string id = b["id"].asStr(), nm = b["name"].asStr();
                std::string k = "bots." + std::to_string(i);
                if (!b["active"].asBool()) {
                    if (ui::Btn((k + ".use").c_str(), "Use this bot", Icon::Bolt))
                        Use(a, id, nm);
                    ImGui::SameLine(0.f, 8.f);
                }
                if (ui::Btn((k + ".rename").c_str(), "Rename", Icon::List, BtnStyle::Ghost))
                    Rename(a, id, nm);
                ImGui::SameLine(0.f, 8.f);
                if (ui::Btn((k + ".remove").c_str(), "Remove", Icon::Close, BtnStyle::Ghost))
                    Remove(a, id, nm);
            }
            ui::CardEnd();
            ui::ColumnEnd();
            if (i % 2 == 1 || i + 1 == bots.size())
                ui::Gap(14.f);
        }
        ui::Callout(
            "Your bot's token is like its password. Vanguard never shows it again after you add it, and never sends it anywhere except Discord.",
            0);
    }

    void Use(App& a, const std::string& id, const std::string& nm) {
        App* ap = &a;
        ui::Confirm("Switch to \"" + nm + "\"?", "The current bot disconnects and this one connects instead.",
                    "Switch", false, [this, ap, id]() {
                        ap->Do("botUse", jobj({{"id", id}}), [this, ap](const Json&) {
                            rev++;
                            ap->RefreshGuilds();
                        });
                    });
    }

    void Remove(App& a, const std::string& id, const std::string& nm) {
        App* ap = &a;
        ui::Confirm(
            "Remove \"" + nm + "\"?",
            "Its token is forgotten here. The bot itself is not deleted from Discord.", "Remove", true,
            [this, ap, id]() { ap->Do("botRemove", jobj({{"id", id}}), [this](const Json&) { rev++; }); });
    }

    void Rename(App& a, const std::string& id, const std::string& nm) {
        auto name = std::make_shared<std::string>(nm);
        App* ap = &a;
        ui::Dialog d;
        d.title = "Rename";
        d.ok = "Save";
        d.body = [name]() {
            ui::Input("bots.rename", "Nickname", *name, "");
        };
        d.onOk = [this, ap, id, name]() {
            ap->Do("botRename", jobj({{"id", id}, {"name", *name}}), [this](const Json&) { rev++; });
            return true;
        };
        ui::OpenDialog(d);
    }

    void AddDialog(App& a) {
        struct S {
            std::string token, nick, err;
            bool busy = false;
        };

        auto st = std::make_shared<S>();
        App* ap = &a;
        ui::Dialog d;
        d.title = "Add a bot";
        d.ok = "Add it";
        d.width = 520.f;
        d.okText = [st]() {
            return std::string(st->busy ? "Checking..." : "Add it");
        };
        d.body = [st]() {
            ui::Note("Developer Portal > your app > Bot > Reset Token > Copy.", col::textDim);
            ui::Gap(8.f);
            ui::Input("bots.token", "Token", st->token, "Paste the bot token", 0.f, true);
            ui::Note("Checked with Discord first. It is stored encrypted.", col::textMute);
            ui::Gap(8.f);
            ui::Input("bots.nick", "Nickname (optional)", st->nick, "A nickname for yourself");
            if (!st->err.empty()) {
                ui::Gap(8.f);
                ui::Callout(st->err, 2);
            }
        };
        d.onOk = [this, st, ap]() {
            if (st->busy)
                return false;
            st->busy = true;
            st->err.clear();
            ap->C().async(
                "botAdd", jobj({{"token", st->token}, {"name", st->nick}}),
                [this, st](const Controller::Result& r) {
                    st->busy = false;
                    if (!r.ok) {
                        st->err = r.error.empty() ? "Something went wrong." : r.error;
                        return;
                    }
                    Toast(r.data["text"].asStr().empty() ? std::string("Added.") : r.data["text"].asStr(),
                          true);
                    rev++;
                    ui::CloseDialog();
                });
            return false;
        };
        ui::OpenDialog(d);
    }
};

// Profile
struct Profile : PageBase {
    Fetch prof;
    std::string name, about, avatarName, avatarData;
    bool loaded = false;

    void Show(App&) override {
        prof.Reset();
        loaded = false;
        avatarData.clear();
        avatarName.clear();
    }

    void Draw(App& a) override {
        ui::Title("Profile", "Change how your bot looks in Discord: its name, picture and \"About me\".");
        a.BotButton();
        ui::Gap(10.f);
        prof.Ensure(a, "profile", Json::object(),
                    std::to_string(a.St()["connected"].asBool()) + "|" + a.St()["bot_name"].asStr() + "|" +
                        std::to_string(rev));
        if (!prof.loaded() || !prof.error().empty()) {
            ui::Callout(prof.error().empty() ? "Loading..."
                                             : "Connect your bot first (Connect page) to edit its profile.",
                        0);
            if (!prof.loading() && ui::Btn("pf.connect", "Go to Connect", Icon::Arrow, BtnStyle::Ghost))
                a.GoTo(Page::Connect);
            return;
        }
        const Json& d = prof.data();
        if (!loaded) {
            name = d["name"].asStr();
            about = d["description"].asStr();
            loaded = true;
        }
        ui::Callout(
            "Signed in as " + d["name"].asStr() + " - in " + pg::Plural(d["guilds"].asInt(), "server") + ".",
            3);
        ui::Gap(14.f);
        std::vector<float> w = ui::Columns(2, 16.f);
        ui::ColumnBegin(w[0]);
        if (ui::CardBegin("pf.pic", "Picture", "PNG, JPG or GIF, under 8 MB. Discord shows it round.")) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 p = ImGui::GetCursorScreenPos();
            Avatar(dl, ImVec2(p.x + 46.f, p.y + 46.f), 42.f, col::accentDim, Initial(name).c_str());
            Txt(dl, F.body, ImVec2(p.x + 110.f, p.y + 22.f),
                Fade(avatarName.empty() ? col::textMute : col::good),
                avatarName.empty() ? "Keeping the current picture" : ("New picture: " + avatarName).c_str());
            ImGui::Dummy(ImVec2(ui::Avail(), 96.f));
            if (ui::Btn("pf.choose", "Choose a picture...", Icon::Plus))
                ChoosePicture(a);
            if (!avatarName.empty()) {
                ImGui::SameLine(0.f, 8.f);
                if (ui::Btn("pf.forget", "Forget my choice", Icon::Close, BtnStyle::Ghost)) {
                    avatarName.clear();
                    avatarData.clear();
                }
            }
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        if (ui::CardBegin("pf.details", "Details")) {
            ui::Input("pf.name", "Bot name", name, "", 0.f);
            ui::Note("Discord limits how often a name can change (twice an hour).", col::textMute);
            ui::Gap(8.f);
            ui::InputMulti("pf.about", "About me", about, 90.f);
            ui::Note("Shown on the bot's profile card.", col::textMute);
            ui::Gap(10.f);
            if (ui::Btn("pf.save", "Save changes", Icon::Check))
                Save(a, d);
        }
        ui::CardEnd();
        ui::ColumnEnd();
    }

    long long rev = 0;

    void ChoosePicture(App& a) {
        std::string p = a.PickFile("Choose a picture", "*.png;*.jpg;*.jpeg;*.gif");
        if (p.empty())
            return;
        std::string bin;
        if (!readFile(p, bin) || bin.empty()) {
            Toast("I couldn't read that file.", false);
            return;
        }
        if (bin.size() > 8u * 1024u * 1024u) {
            Toast("That picture is over 8 MB.", false);
            return;
        }
        std::string mime;
        if (bin.size() > 8 && (unsigned char)bin[0] == 0x89 && bin.compare(1, 3, "PNG") == 0)
            mime = "image/png";
        else if (bin.size() > 3 && (unsigned char)bin[0] == 0xFF && (unsigned char)bin[1] == 0xD8)
            mime = "image/jpeg";
        else if (bin.compare(0, 3, "GIF") == 0)
            mime = "image/gif";
        else {
            Toast("Pick a PNG, JPG or GIF picture.", false);
            return;
        }
        avatarData = "data:" + mime + ";base64," + base64Encode(bin);
        avatarName = baseName(p);
    }

    void Save(App& a, const Json& d) {
        Json p = Json::object();
        std::string n = trim(name);
        if (!n.empty() && n != d["name"].asStr())
            p["username"] = n;
        if (about != d["description"].asStr())
            p["description"] = about;
        if (!avatarData.empty())
            p["avatar"] = avatarData;
        if (p.size() == 0) {
            Toast("Nothing to change.", true);
            return;
        }
        a.Do("profileSet", p, [this](const Json&) {
            avatarData.clear();
            avatarName.clear();
            loaded = false;
            rev++;
            prof.b->key = "~";
        });
    }
};

// Presence
struct Presence : PageBase {
    Fetch st, rp, prev;
    Draft sd, rd;
    std::string loadedFor;
    Json problems = Json::array();
    Json state;
    long long rev = 0;

    void Show(App&) override {
        st.Reset();
        rp.Reset();
        prev.Reset();
        sd.Clear();
        rd.Clear();
    }

    static const Choices& Statuses() {
        static const Choices c = {
            {"online", "Online"}, {"idle", "Idle"}, {"dnd", "Do not disturb"}, {"invisible", "Invisible"}};
        return c;
    }

    static const Choices& Types() {
        static const Choices c = {{"none", "Nothing"},           {"playing", "Playing"},
                                  {"listening", "Listening to"}, {"watching", "Watching"},
                                  {"competing", "Competing in"}, {"streaming", "Streaming"},
                                  {"custom", "Custom text"}};
        return c;
    }

    static const Choices& RpTypes() {
        static const Choices c = {{"playing", "Playing"},
                                  {"listening", "Listening to"},
                                  {"watching", "Watching"},
                                  {"competing", "Competing in"}};
        return c;
    }

    void Draw(App& a) override {
        ui::Title(
            "Presence",
            "Two different things: the bot's own status in Discord's member list, and Rich Presence - the \"Playing...\" card on YOUR Discord profile.");
        a.BotButton();
        ui::Gap(10.f);
        st.Ensure(a, "botStatus", Json::object(), std::to_string(rev));
        rp.Ensure(a, "rich", Json::object(), std::to_string(rev));
        if (!st.Ready(std::to_string(rev)) || !rp.Ready(std::to_string(rev))) {
            ui::Text("Loading...", col::textMute);
            return;
        }
        if (!sd.loaded || loadedFor != std::to_string(rev)) {
            sd.Set(st.data()["cfg"]);
            rd.Set(rp.data()["cfg"]);
            problems = rp.data()["problems"];
            state = rp.data()["state"];
            loadedFor = std::to_string(rev);
        }
        std::vector<float> w = ui::Columns(2, 16.f);
        ui::ColumnBegin(w[0]);
        if (ui::CardBegin("pr.status", "Bot status",
                          "What people see next to your bot in the member list.")) {
            DPick(sd, "pr", "status", "Dot", Statuses(), 260.f);
            ui::Gap(8.f);
            DPick(sd, "pr", "type", "Doing", Types(), 260.f);
            ui::Gap(8.f);
            DText(sd, "pr", "text", "Text", "what the bot is doing");
            if (sd.S("type") == "streaming") {
                ui::Gap(8.f);
                DText(sd, "pr", "url", "Stream link", "https://twitch.tv/yourname");
                ui::Note("Only used for \"Streaming\".", col::textMute);
            }
            ui::Gap(10.f);
            if (ui::Btn("pr.apply", "Apply status", Icon::Check))
                a.Do("setBotStatus", sd.v);
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        std::string stt = state["status"].asStr();
        if (ui::CardBegin(
                "pr.rich", "Rich Presence",
                "Shows a card on your own Discord profile while Vanguard runs. It needs the Discord desktop app open on this computer.")) {
            ui::Tag(stt == "connected"    ? "Showing on your profile"
                    : stt == "waiting"    ? "Waiting for the Discord app"
                    : stt == "no_id"      ? "Needs an Application ID"
                    : stt == "bad_id"     ? "Application ID not accepted"
                    : stt == "connecting" ? "Connecting..."
                    : stt == "error"      ? "Problem"
                                          : "Off",
                    stt == "connected"                                            ? col::good
                    : (stt == "bad_id" || stt == "error")                         ? col::accent
                    : (stt == "waiting" || stt == "no_id" || stt == "connecting") ? col::warn
                                                                                  : col::textDim,
                    "pr.state");
            if (!state["detail"].asStr().empty())
                ui::Note(state["detail"].asStr(), col::textMute);
            ui::Gap(8.f);
            for (const Json& p : problems.arr()) {
                ui::Callout(p.asStr(), 1);
                ui::Gap(6.f);
            }
            DSwitch(rd, "pr", "enabled", "Show Rich Presence");
            ui::Gap(8.f);
            DText(rd, "pr", "client_id", "Application ID", "e.g. 1234567890123456789");
            ui::Note(
                "Developer Portal > your app > General Information > Application ID. (Any app works - its name appears on the card.)",
                col::textMute);
            ui::Gap(8.f);
            DPick(rd, "pr", "activity_type", "Type", RpTypes(), 260.f);
            ui::Gap(8.f);
            ui::Note("Cards", col::textDim);
            size_t nf = rd.v["frames"].size();
            for (size_t i = 0; i < nf; i++) {
                std::string base = "frames." + std::to_string(i);
                DText(rd, "pr", base + ".details", "Top line", "Top line");
                DText(rd, "pr", base + ".state", "Bottom line", "Bottom line");
                if (nf > 1 && ui::Btn(("pr.removeframe" + std::to_string(i)).c_str(), "Remove this card",
                                      Icon::Close, BtnStyle::Ghost)) {
                    rd.v["frames"].arrMut().erase(rd.v["frames"].arrMut().begin() + (long)i);
                    rd.sbuf.clear();
                    break;
                }
                ui::Gap(8.f);
            }
            if (nf < 6 && ui::Btn("pr.addframe", "Add a card", Icon::Plus, BtnStyle::Ghost))
                rd.v["frames"].push(jobj({{"details", "Vanguard {version}"}, {"state", ""}}));
            ui::Gap(8.f);
            DSwitch(rd, "pr", "rotate", "Rotate through the cards", "Changes card every few seconds.");
            DNum(rd, "pr", "interval", "Seconds per card", 15, 600, 120.f);
            ui::Gap(8.f);
            DText(rd, "pr", "large_image", "Big picture", "image name or https:// link");
            DText(rd, "pr", "large_text", "Big picture hover text");
            DText(rd, "pr", "small_image", "Small picture", "image name or https:// link");
            DText(rd, "pr", "small_text", "Small picture hover text");
            ui::Gap(8.f);
            ui::Note("Buttons (up to 2)", col::textDim);
            for (size_t i = 0; i < rd.v["buttons"].size() && i < 2; i++) {
                std::string base = "buttons." + std::to_string(i);
                DText(rd, "pr", base + ".label", "Button text", "Button text");
                DText(rd, "pr", base + ".url", "Button link", "https://...");
            }
            ui::Gap(8.f);
            DPick(rd, "pr", "timestamp", "Timer",
                  {{"bot", "Time the bot has been online"},
                   {"app", "Time Vanguard has been open"},
                   {"none", "No timer"}});
            ui::Gap(8.f);
            DSwitch(rd, "pr", "privacy", "Privacy mode",
                    "Hides the server name and member counts on the card.");
            ui::Gap(8.f);
            ui::Note("Start from a preset", col::textDim);
            int n = 0;
            for (const Json& p : rp.data()["presets"].arr()) {
                if (n++)
                    ImGui::SameLine(0.f, 8.f);
                if (ui::Btn(("pr.preset." + p.asStr()).c_str(), p.asStr().c_str(), Icon::None,
                            BtnStyle::Ghost))
                    Preset(a, p.asStr());
            }
            ui::Gap(8.f);
            std::string pk = std::to_string(std::hash<std::string>()(rd.v.dump()));
            prev.Ensure(a, "richPreview", jobj({{"cfg", rd.v}, {"frame", 0}}), pk);
            const Json& pl = prev.data()["payload"];
            if (prev.loaded()) {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                ImVec2 p = ImGui::GetCursorScreenPos();
                dl->AddRectFilled(p, ImVec2(p.x + ui::Avail(), p.y + 78.f), Fade(col::bg), 10.f);
                dl->AddRect(p, ImVec2(p.x + ui::Avail(), p.y + 78.f), Fade(col::border), 10.f, 0, 1.f);
                Txt(dl, F.small, ImVec2(p.x + 14.f, p.y + 10.f), Fade(col::textMute), "Preview");
                Txt(dl, F.body, ImVec2(p.x + 14.f, p.y + 28.f), Fade(col::text),
                    Fit(F.body, pl["details"].asStr(), ui::Avail() - 28.f).c_str());
                Txt(dl, F.small, ImVec2(p.x + 14.f, p.y + 52.f), Fade(col::textDim),
                    Fit(F.small, pl["state"].asStr(), ui::Avail() - 28.f).c_str());
                ImGui::Dummy(ImVec2(ui::Avail(), 84.f));
            }
            if (ui::Btn("pr.saverich", "Save Rich Presence", Icon::Check)) {
                rd.At("client_id") = trim(rd.S("client_id"));
                a.Do(
                    "setRich", jobj({{"cfg", rd.v}}),
                    [this](const Json& r) {
                        rd.Set(r["cfg"]);
                        problems = r["problems"];
                        state = r["state"];
                    },
                    "Saved.");
            }
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("pr.vars", "Variables you can use",
                          "Type these in the card text - they are filled in live. Click one to copy it.")) {
            int n = 0;
            float startX = ImGui::GetCursorScreenPos().x;
            for (const Json& v : rp.data()["variables"].arr()) {
                // the button's width (Btn without an icon)
                float bw = TextSz(F.body, v.at(0).asStr().c_str()).x + 44.f;
                if (n++ && ImGui::GetItemRectMax().x - startX + 6.f + bw <= ui::Avail())
                    ImGui::SameLine(0.f, 6.f);
                if (ui::Btn(("pr.var." + v.at(0).asStr()).c_str(), v.at(0).asStr().c_str(), Icon::None,
                            BtnStyle::Ghost)) {
                    ImGui::SetClipboardText(v.at(0).asStr().c_str());
                    Toast("Copied " + v.at(0).asStr(), true);
                }
            }
        }
        ui::CardEnd();
        ui::ColumnEnd();
    }

    void Preset(App& a, const std::string& name) {
        bool en = rd.B("enabled");
        std::string cid = rd.S("client_id");
        Query(a, "richPreset", jobj({{"name", name}}), [this, en, cid](const Json& c) {
            Json n = c;
            n["enabled"] = en;
            n["client_id"] = cid;
            rd.Set(n);
        });
    }
};

// Modules
struct ModulesPage : PageBase {
    Fetch mods;

    void Show(App&) override { mods.Reset(); }

    static bool Target(const std::string& id, Page& p) {
        static const std::pair<const char*, Page> m[] = {{"moderation", Page::Moderation},
                                                         {"modtools", Page::ModTools},
                                                         {"cases", Page::Cases},
                                                         {"antiraid", Page::AntiRaid},
                                                         {"automod", Page::AutoMod},
                                                         {"slash", Page::Slash},
                                                         {"modbuttons", Page::ModButtons},
                                                         {"database", Page::Database},
                                                         {"presence", Page::Presence},
                                                         {"eventlog", Page::EventLog},
                                                         {"antinuke", Page::AntiNuke},
                                                         {"tickets", Page::Tickets},
                                                         {"reports", Page::Reports},
                                                         {"suggestions", Page::Reports},
                                                         {"verify", Page::SelfRoles},
                                                         {"selfroles", Page::SelfRoles},
                                                         {"rolekeep", Page::SelfRoles},
                                                         {"autoreply", Page::Replies},
                                                         {"tags", Page::Replies},
                                                         {"schedule", Page::Schedule},
                                                         {"sticky", Page::Schedule},
                                                         {"autoclean", Page::Schedule},
                                                         {"names", Page::Names},
                                                         {"watch", Page::Names},
                                                         {"bulk", Page::Bulk},
                                                         {"insights", Page::Insights}};
        for (const auto& x : m)
            if (id == x.first) {
                p = x.second;
                return true;
            }
        return false;
    }

    static Icon IconOf(const std::string& id) {
        static const std::pair<const char*, Icon> m[] = {
            {"moderation", Icon::Shield},  {"modtools", Icon::Wrench},   {"cases", Icon::Folder},
            {"antiraid", Icon::Alert},     {"automod", Icon::Bolt},      {"slash", Icon::Chat},
            {"modbuttons", Icon::Buttons}, {"database", Icon::Database}, {"presence", Icon::Signal},
            {"eventlog", Icon::Activity},  {"antinuke", Icon::Shield},   {"tickets", Icon::Mail},
            {"reports", Icon::Alert},      {"suggestions", Icon::Chat},  {"verify", Icon::Check},
            {"selfroles", Icon::Users},    {"rolekeep", Icon::Restore},  {"autoreply", Icon::Chat},
            {"tags", Icon::Copy},          {"schedule", Icon::Clock},    {"sticky", Icon::Mail},
            {"autoclean", Icon::Close},    {"names", Icon::User},        {"watch", Icon::Search},
            {"bulk", Icon::Ban},           {"insights", Icon::Signal}};
        for (const auto& x : m)
            if (id == x.first)
                return x.second;
        return Icon::Modules;
    }

    void Draw(App& a) override {
        ui::Title("Modules",
                  "Everything Vanguard can do, and whether it is working right now. Click one to open it.");
        if (ui::CardBegin(
                "md.bot", "The bot",
                "Most modules only work while the bot is online. Closing the Vanguard window stops it."))
            a.BotButton(true);
        ui::CardEnd();
        ui::Gap(14.f);
        a.ServerBar("md", false);
        std::string gid = a.Gid();
        mods.Ensure(a, "modules", jobj({{"gid", gid}}),
                    gid + "|" + a.St()["engine"]["gateway"].asStr() + "|" +
                        std::to_string((long long)(ImGui::GetTime() / 5.0)));
        ui::Gap(14.f);
        const std::vector<Json>& list = mods.data()["list"].arr();
        float cw = std::floor((ui::Avail() - 32.f) / 3.f);
        for (size_t i = 0; i < list.size(); i++) {
            const Json& m = list[i];
            std::string id = m["id"].asStr();
            if (i % 3)
                ImGui::SameLine(0.f, 16.f);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 mn = ImGui::GetCursorScreenPos(), mx(mn.x + cw, mn.y + 132.f);
            Page target;
            bool go = Target(id, target);
            bool hov = false;
            ImGui::PushID(("md." + id).c_str());
            bool clicked = Hit("##mod", mn, mx, &hov);
            ImGuiID gid2 = ImGui::GetItemID();
            ImGui::PopID();
            DebugPoints()["md." + id] = ImVec2((mn.x + mx.x) * .5f, (mn.y + mx.y) * .5f);
            Card(dl, mn, mx, go ? Anim().Smooth(gid2, hov ? 1.f : 0.f, 14.f) : 0.f);
            dl->AddCircleFilled(ImVec2(mn.x + 38.f, mn.y + 38.f), 20.f,
                                Fade(Mix(col::card, col::accent, 0.2f)), 24);
            DrawIcon(dl, IconOf(id), ImVec2(mn.x + 38.f, mn.y + 38.f), 20.f, Fade(col::accentHi), 1.7f);
            bool music = id == "music", on = m["on"].asBool();
            std::string tag = music ? "Not available" : on ? "On" : "Off";
            ImU32 tc = music ? col::textMute : on ? col::good : col::textDim;
            ImVec2 ts = TextSz(F.small, tag.c_str());
            ImVec2 a1(mx.x - ts.x - 32.f, mn.y + 20.f), b1(mx.x - 14.f, mn.y + 42.f);
            dl->AddRectFilled(a1, b1, Fade(Mix(col::card, tc, 0.18f)), 11.f);
            TxtC(dl, F.small, a1, b1, Fade(tc), tag.c_str());
            Txt(dl, F.mid, ImVec2(mn.x + 18.f, mn.y + 68.f), Fade(col::text), m["name"].asStr().c_str());
            NoteSeen(m["note"].asStr());
            dl->AddText(F.small, F.small->FontSize, ImVec2(mn.x + 18.f, mn.y + 94.f), Fade(col::textMute),
                        Fit(F.small, m["note"].asStr(), cw - 36.f).c_str());
            if (i % 3 == 2)
                ImGui::Dummy(ImVec2(1.f, 6.f));
            if (clicked && go)
                a.GoTo(target);
        }
    }
};

// Customize
struct Customize : PageBase {
    void Draw(App& a) override {
        const Json& ui_ = a.St()["cfg"]["ui"];
        ui::Title("Customize", "Make Vanguard yours. Changes apply instantly and are remembered.");
        if (ui::CardBegin("cz.theme", "Colour theme", "Pick the accent colour for the whole panel.")) {
            int n = 0;
            const ThemeDef* ts = Themes(&n);
            float cw = 150.f, startX = ImGui::GetCursorScreenPos().x;
            for (int i = 0; i < n; i++) {
                if (i && ImGui::GetItemRectMax().x - startX + 10.f + cw <= ui::Avail())
                    ImGui::SameLine(0.f, 10.f);
                ImDrawList* dl = ImGui::GetWindowDrawList();
                ImVec2 mn = ImGui::GetCursorScreenPos(), mx(mn.x + cw, mn.y + 56.f);
                bool hov = false;
                std::string id = std::string("cz.theme.") + ts[i].key;
                ImGui::PushID(id.c_str());
                bool clicked = Hit("##th", mn, mx, &hov);
                ImGui::PopID();
                DebugPoints()[id] = ImVec2((mn.x + mx.x) * .5f, (mn.y + mx.y) * .5f);
                bool on = ui_["theme"].asStr() == ts[i].key;
                dl->AddRectFilled(mn, mx, Fade(hov ? col::cardHi : col::bg), 12.f);
                dl->AddRect(mn, mx, Fade(on ? ts[i].accent : col::border), 12.f, 0, on ? 2.f : 1.f);
                dl->AddCircleFilled(ImVec2(mn.x + 28.f, (mn.y + mx.y) * .5f), 13.f, Fade(ts[i].accent), 24);
                dl->AddCircleFilled(ImVec2(mn.x + 28.f, (mn.y + mx.y) * .5f), 6.f, Fade(ts[i].accentHi), 16);
                Txt(dl, F.body, ImVec2(mn.x + 52.f, (mn.y + mx.y) * .5f - F.body->FontSize * .5f),
                    Fade(col::text), ts[i].name);
                if (clicked && !on)
                    a.Do("app.setCfg", jobj({{"key", "ui.theme"}, {"value", ts[i].key}}));
            }
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("cz.feel", "Feel")) {
            CfgSwitch(a, "cz.motion", "Animations", "ui.motion", true,
                      "Fades and slides between pages. Turn off for a calmer, faster feel.");
            ui::Gap(12.f);
            if (ui::Btn("cz.reset", "Back to the default look", Icon::Restore, BtnStyle::Ghost)) {
                RunSeq(a,
                       {{"app.setCfg", jobj({{"key", "ui.theme"}, {"value", "crimson"}})},
                        {"app.setCfg", jobj({{"key", "ui.motion"}, {"value", true}})}},
                       []() { Toast("Back to the default look.", true); });
            }
        }
        ui::CardEnd();
    }
};

// namespace
}  // namespace

std::unique_ptr<PageBase> MakeBotPage(Page p) {
    switch (p) {
        case Page::Bots:
            return std::make_unique<Bots>();
        case Page::Profile:
            return std::make_unique<Profile>();
        case Page::Presence:
            return std::make_unique<Presence>();
        case Page::Modules:
            return std::make_unique<ModulesPage>();
        case Page::Customize:
            return std::make_unique<Customize>();
        default:
            return nullptr;
    }
}

// namespace vg
}  // namespace vg
