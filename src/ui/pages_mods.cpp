// pages_mods.cpp - the pages of the optional modules (Event Log, Anti-Nuke, Tickets, ...), Bulk Actions and
// Insights. A module's settings card is drawn from its description in src/core/moddefs.cpp: there is no page
// code per setting.
#include <algorithm>
#include <cmath>
#include "../core/modules.h"
#include "pagekit.h"
#include "pages.h"

namespace vg {
namespace {
using namespace pg;

Choices OptionChoices(const std::string& type) {
    Choices c;
    for (const auto& o : split(type.substr(5), '|')) {
        std::string l = o;
        l[0] = (char)std::toupper((unsigned char)l[0]);
        c.push_back({o, l});
    }
    return c;
}

bool HasPanel(const std::string& id) {
    return id == "tickets" || id == "verify" || id == "selfroles";
}

// One or more modules on a page
struct ModulePage : PageBase {
    const char* title;
    const char* sub;
    std::vector<std::string> ids;
    Fetch cfg, info;
    std::map<std::string, Draft> d;
    std::map<std::string, int> panel;
    std::string owner;

    ModulePage(const char* t, const char* s, std::vector<std::string> i)
        : title(t), sub(s), ids(std::move(i)) {}

    void Show(App&) override {
        cfg.Reset();
        info.Reset();
        d.clear();
        owner.clear();
        panel.clear();
    }

    void DrawField(Draft& dr, const std::string& id, const std::string& path, const ModField& f) {
        const char* label = f.label.c_str();
        const char* hint = f.hint.empty() ? nullptr : f.hint.c_str();
        const Json& in = info.data();
        if (f.type == "switch") {
            DSwitch(dr, id, path, label, hint);
            return;
        }
        if (f.type == "num")
            DNum(dr, id, path, label, (double)f.lo, (double)f.hi, 130.f);
        else if (f.type == "area")
            DArea(dr, id, path, label, 62.f);
        else if (f.type == "channel")
            DPick(dr, id, path, label, ChannelChoices(in, "Pick a channel..."));
        else if (f.type == "category") {
            Choices c{{"", "No category"}};
            for (const Json& x : in["categories"].arr())
                c.push_back({x["id"].asStr(), x["name"].asStr()});
            DPick(dr, id, path, label, c);
        } else if (f.type == "role") {
            Choices c{{"", "Pick a role..."}};
            for (const Json& x : in["roles"].arr())
                if (!x["managed"].asBool())
                    c.push_back({x["id"].asStr(), x["name"].asStr()});
            DPick(dr, id, path, label, c);
            // by id: a renamed role keeps working
        } else if (startsWith(f.type, "pick:"))
            DPick(dr, id, path, label, OptionChoices(f.type));
        else {
            DText(dr, id, path, label, hint ? hint : "");
            return;
        }
        if (hint)
            Help(hint);
    }

    void DrawModule(App& a, const std::string& gid, const ModDef& m) {
        Draft& dr = d[m.id];
        std::string id = "mo." + m.id;
        if (ui::CardBegin(id.c_str(), m.name.c_str(), m.about.c_str())) {
            bool first = true;
            // short number boxes sit side by side
            float used = 0.f;
            for (const ModField& f : m.fields) {
                bool small = f.type == "num" && f.hint.empty();
                const float cell = 200.f;
                if (small && used > 0.f && used + cell <= ui::Avail())
                    ImGui::SameLine(used, 0.f);
                else {
                    if (!first)
                        ui::Gap(6.f);
                    used = 0.f;
                }
                first = false;
                if (small) {
                    ImGui::BeginGroup();
                    DrawField(dr, id, f.key, f);
                    ImGui::EndGroup();
                    used += cell;
                } else {
                    DrawField(dr, id, f.key, f);
                    used = 0.f;
                }
            }
            if (!m.item.empty()) {
                ui::Gap(8.f);
                size_t n = dr.v["items"].size();
                for (size_t i = 0; i < n; i++) {
                    std::string at = "items." + std::to_string(i);
                    ui::Rule();
                    ui::Gap(4.f);
                    for (const ModField& f : m.item) {
                        DrawField(dr, id, at + "." + f.key, f);
                        ui::Gap(4.f);
                    }
                    if (ui::Btn((id + ".del" + std::to_string(i)).c_str(), "Remove", Icon::Close,
                                BtnStyle::Ghost)) {
                        std::vector<Json>& v = dr.At("items").arrMut();
                        v.erase(v.begin() + (long)i);
                        dr.sbuf.clear();
                        dr.nbuf.clear();
                        // the text boxes are filled again from what is left
                        break;
                    }
                    ui::Gap(4.f);
                }
                if (n < m.maxItems && ui::Btn((id + ".add").c_str(), ("Add a " + m.itemName).c_str(),
                                              Icon::Plus, BtnStyle::Ghost)) {
                    Json it = Json::object();
                    for (const ModField& f : m.item)
                        it[f.key] = f.def;
                    dr.At("items").push(it);
                    dr.sbuf.clear();
                    dr.nbuf.clear();
                }
            }
            ui::Gap(8.f);
            if (ui::Btn((id + ".save").c_str(), "Save", Icon::Check)) {
                std::string mid = m.id;
                a.Do(
                    "moduleSet", jobj({{"gid", gid}, {"id", mid}, {"cfg", dr.v}}),
                    [this, mid, gid](const Json& r) {
                        if (owner == gid)
                            d[mid].Set(r, gid);
                    },
                    m.name + " saved.");
            }
            if (HasPanel(m.id)) {
                ui::Gap(8.f);
                ui::Rule();
                ui::Gap(4.f);
                Choices cc = ChannelChoices(info.data(), "Pick a channel...");
                std::vector<std::string> names;
                for (const auto& c : cc)
                    names.push_back(c.second);
                int& ch = panel[m.id];
                if (ch >= (int)cc.size())
                    ch = 0;
                ui::Select((id + ".where").c_str(), "Post the button in", ch, names,
                           std::max(160.f, ui::Avail() - 150.f));
                ImGui::SameLine(0.f, 10.f);
                ImGui::BeginGroup();
                ui::Nudge(18.f);
                if (ui::Btn((id + ".post").c_str(), "Post", Icon::Arrow, BtnStyle::Ghost)) {
                    if (ch <= 0)
                        Toast("Pick a channel first.", false);
                    else
                        a.Do("modulePost",
                             jobj({{"gid", gid}, {"id", m.id}, {"channelId", cc[(size_t)ch].first}}));
                }
                ImGui::EndGroup();
                Help("Save first, then post it.");
            }
        }
        ui::CardEnd();
    }

    /// something beside the settings card (true = it was drawn)
    virtual bool HasExtra() const { return false; }

    virtual void Extra(App&, const std::string&) {}

    void Draw(App& a) override {
        ui::Title(title, sub);
        if (NoServer(a))
            return;
        std::string gid = a.Gid();
        Json want = Json::array();
        for (const auto& i : ids)
            want.push(i);
        cfg.Ensure(a, "moduleGet", jobj({{"gid", gid}, {"ids", want}}), gid);
        info.Ensure(a, "guildInfo", jobj({{"gid", gid}}), gid);
        if (!cfg.Ready(gid) || !info.Ready(gid)) {
            ui::Gap(10.f);
            std::string e = cfg.error().empty() ? info.error() : cfg.error();
            ui::Text(e.empty() ? "Loading..." : e, col::textMute);
            return;
        }
        if (owner != gid) {
            d.clear();
            panel.clear();
            owner = gid;
            for (const auto& i : ids)
                d[i].Set(cfg.data()["settings"][i], gid);
        }
        ui::Gap(14.f);
        if (HasExtra()) {
            std::vector<float> w = ui::Columns(2, 16.f);
            ui::ColumnBegin(w[0]);
            DrawModule(a, gid, *modules::find(ids[0]));
            ui::ColumnEnd();
            ImGui::SameLine(0.f, 16.f);
            ui::ColumnBegin(w[1]);
            Extra(a, gid);
            ui::ColumnEnd();
        } else if (ids.size() == 1)
            DrawModule(a, gid, *modules::find(ids[0]));
        else {
            std::vector<float> w = ui::Columns(2, 16.f);
            for (size_t c = 0; c < 2; c++) {
                if (c)
                    ImGui::SameLine(0.f, 16.f);
                ui::ColumnBegin(w[c]);
                for (size_t i = c; i < ids.size(); i += 2) {
                    DrawModule(a, gid, *modules::find(ids[i]));
                    ui::Gap(14.f);
                }
                ui::ColumnEnd();
            }
        }
    }

    bool NoServer(App& a) {
        ui::Gap(12.f);
        return a.ServerBar("mo", true);
    }
};

// Tickets: the settings + the list
struct TicketsPage : ModulePage {
    Fetch list;
    int rev = 0;

    TicketsPage()
        : ModulePage(
              "Tickets",
              "Private help channels: a member presses a button, your staff gets a channel with them. Closing one saves the conversation.",
              {"tickets"}) {}

    void Show(App& a) override {
        ModulePage::Show(a);
        list.Reset();
    }

    bool HasExtra() const override { return true; }

    void Extra(App& a, const std::string& gid) override {
        list.Ensure(
            a, "tickets", jobj({{"gid", gid}}),
            gid + "|" + std::to_string(rev) + "|" + std::to_string((long long)(ImGui::GetTime() / 5.0)));
        const std::vector<Json>& rows = list.data()["rows"].arr();
        if (ui::CardBegin("tk.list", "All tickets",
                          "Click an open one to close it, or a closed one to read it.")) {
            if (rows.empty())
                ui::Note("No tickets yet.", col::textMute);
            else {
                ui::ListResult r =
                    ui::List("tk.rows", (int)rows.size(), 46.f, 420.f,
                             [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                                 const Json& t = rows[(size_t)i];
                                 bool open = t["open"].asBool();
                                 float w = mx.x - mn.x;
                                 ui::Cell(dl, mn, 14.f, w * .1f, "#" + t["no"].text(), col::accentHi);
                                 ui::Cell(dl, mn, w * .15f, w * .24f, t["name"].asStr());
                                 ui::Cell(dl, mn, w * .4f, w * .24f, StampIso(t["ts"].asStr()), col::textDim);
                                 ui::Cell(dl, mn, w * .66f, w * .32f,
                                          open ? "Open" : "Closed by " + t["closed_by"].asStr(),
                                          open ? col::good : col::textMute);
                             });
                if (r.clicked >= 0 && r.clicked < (int)rows.size()) {
                    const Json t = rows[(size_t)r.clicked];
                    App* ap = &a;
                    if (t["open"].asBool())
                        ui::Confirm("Close ticket #" + t["no"].text() + "?",
                                    "The conversation is saved, then the channel is deleted.", "Close it",
                                    true, [this, ap, gid, t]() {
                                        ap->Do("ticketClose",
                                               jobj({{"gid", gid}, {"channelId", t["channel"].asStr()}}),
                                               [this](const Json&) { rev++; });
                                    });
                    else
                        Query(a, "ticketText", jobj({{"gid", gid}, {"no", t["no"]}}), [t](const Json& x) {
                            auto text = std::make_shared<std::string>(x["body"].asStr());
                            ui::Dialog dg;
                            dg.title = "Ticket #" + t["no"].text();
                            dg.width = 720.f;
                            dg.ok = "Copy";
                            dg.cancel = "Close";
                            dg.body = [text]() {
                                std::string shown = *text;
                                ui::InputMulti("tk.text", nullptr, shown, 360.f);
                            };
                            dg.onOk = [text]() {
                                ImGui::SetClipboardText(text->c_str());
                                Toast("Copied.", true);
                                return true;
                            };
                            ui::OpenDialog(dg);
                        });
                }
            }
        }
        ui::CardEnd();
    }
};

// Bulk Actions
struct BulkPage : PageBase {
    Fetch info;
    std::string ids, reason, cleanReason, who;
    double delDays = 0, minutes = 10, maxAge = 0;
    int voiceWhat = 0, voiceCh = 0;
    Json joins, last;
    bool looked = false;

    void Show(App&) override {
        info.Reset();
        looked = false;
        joins = Json();
        last = Json();
    }

    void Clean(App& a, const std::string& gid, const std::string& action) {
        long long m = joins["minutes"].asInt(), age = joins["maxAge"].asInt();
        App* ap = &a;
        std::string why = cleanReason;
        size_t n = joins["rows"].size();
        ui::Confirm(
            (action == "ban" ? "Ban " : "Kick ") + Plural((long long)n, "person", "people") + "?",
            "Everyone in the list below" +
                std::string(action == "ban" ? " is banned and their messages of the last day are deleted."
                                            : " is removed. They can join again."),
            action == "ban" ? "Ban them" : "Kick them", true, [this, ap, gid, m, age, action, why]() {
                ap->Do(
                    "cleanJoins",
                    jobj(
                        {{"gid", gid}, {"minutes", m}, {"maxAge", age}, {"action", action}, {"reason", why}}),
                    [this](const Json&) { looked = false; });
            });
    }

    void Draw(App& a) override {
        ui::Title("Bulk Actions",
                  "For the bad days: deal with a whole raid at once instead of one person at a time.");
        ui::Gap(12.f);
        if (a.ServerBar("bk", false))
            return;
        std::string gid = a.Gid();
        App* ap = &a;
        info.Ensure(a, "guildInfo", jobj({{"gid", gid}}), gid);
        ui::Gap(14.f);
        std::vector<float> w = ui::Columns(2, 16.f);
        ui::ColumnBegin(w[0]);
        if (ui::CardBegin(
                "bk.ban", "Ban a list of people",
                "Paste their user IDs - up to 200. They don't have to be in the server. Staff and people above the bot are skipped.")) {
            ui::InputMulti("bk.ids", "User IDs (spaces, commas or new lines)", ids, 110.f);
            ui::Gap(6.f);
            ui::Input("bk.reason", "Reason", reason, "e.g. raid");
            ui::Gap(6.f);
            ui::Num("bk.days", "Delete their messages of the last (days)", delDays, 0, 7, 120.f);
            ui::Gap(8.f);
            if (ui::Btn("bk.bango", "Ban them all", Icon::Ban, BtnStyle::Primary)) {
                if (trim(ids).empty())
                    Toast("Paste the user IDs first.", false);
                else {
                    Json p = jobj(
                        {{"gid", gid}, {"ids", ids}, {"reason", reason}, {"deleteDays", (long long)delDays}});
                    ui::Confirm("Ban everyone on this list?", "This bans every ID you pasted.",
                                "Ban them all", true, [this, ap, p]() {
                                    ap->Do("massBan", p, [this](const Json& r) {
                                        last = r;
                                        ids.clear();
                                    });
                                });
                }
            }
            if (last.isObj()) {
                ui::Gap(6.f);
                ui::Note(last["text"].asStr());
                for (size_t i = 0; i < last["skipped"].size() && i < 6; i++)
                    ui::Note(
                        last["skipped"].at(i)["id"].asStr() + ": " + last["skipped"].at(i)["why"].asStr(),
                        col::warn);
            }
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("bk.voice", "Voice control",
                          "Mute, deafen, move or disconnect someone in a voice channel.")) {
            static const char* const keys[] = {"mute", "unmute", "deafen", "undeafen", "disconnect", "move"};
            ui::Input("bk.who", "Who", who, "ID, @mention or name");
            ui::Gap(6.f);
            ui::Select("bk.what", "What", voiceWhat,
                       {"Mute", "Unmute", "Deafen", "Undeafen", "Disconnect", "Move to a channel"});
            ui::Gap(6.f);
            std::vector<std::string> names{"Pick a voice channel..."}, chans{""};
            for (const Json& c : info.data()["voice"].arr()) {
                names.push_back(c["name"].asStr());
                chans.push_back(c["id"].asStr());
            }
            if (voiceCh >= (int)names.size())
                voiceCh = 0;
            if (voiceWhat == 5) {
                ui::Select("bk.vch", "Channel", voiceCh, names);
                ui::Gap(6.f);
            }
            if (ui::Btn("bk.voicego", "Do it", Icon::Check))
                a.Do("voice", jobj({{"gid", gid},
                                    {"user", who},
                                    {"what", keys[voiceWhat]},
                                    {"channelId", chans[(size_t)voiceCh]}}));
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        if (ui::CardBegin("bk.joins", "Clean up after a raid",
                          "Find everyone who joined in the last minutes. Look first, then decide.")) {
            ui::Num("bk.mins", "Joined in the last (minutes)", minutes, 1, 10080, 120.f);
            ui::Gap(6.f);
            ui::Num("bk.age", "Only accounts younger than (days)", maxAge, 0, 3650, 120.f);
            Help("0 means any age.");
            ui::Gap(8.f);
            if (ui::Btn("bk.look", "Show them", Icon::Search)) {
                long long m = (long long)minutes, age = (long long)maxAge;
                Query(a, "recentJoins", jobj({{"gid", gid}, {"minutes", m}, {"maxAge", age}}),
                      [this, m, age](const Json& r) {
                          joins = r;
                          joins["minutes"] = m;
                          joins["maxAge"] = age;
                          looked = true;
                      });
            }
            if (looked) {
                const std::vector<Json>& rows = joins["rows"].arr();
                ui::Gap(8.f);
                if (rows.empty())
                    ui::Note("Nobody matches.", col::good);
                else {
                    ui::Text(Plural((long long)rows.size(), "person", "people"));
                    ui::Gap(6.f);
                    ui::List("bk.rows", (int)rows.size(), 40.f, 220.f,
                             [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                                 const Json& r = rows[(size_t)i];
                                 float wd = mx.x - mn.x;
                                 ui::Cell(dl, mn, 14.f, wd * .4f, r["name"].asStr());
                                 ui::Cell(dl, mn, wd * .45f, wd * .27f, ClockIso(r["joined"].asStr()),
                                          col::textDim);
                                 ui::Cell(dl, mn, wd * .74f, wd * .25f, r["age_days"].text() + " d old",
                                          col::textMute);
                             });
                    ui::Gap(8.f);
                    ui::Input("bk.creason", "Reason", cleanReason, "raid clean-up");
                    ui::Gap(8.f);
                    if (ui::Btn("bk.kickall", "Kick all of them", Icon::Close, BtnStyle::Ghost))
                        Clean(a, gid, "kick");
                    ImGui::SameLine(0.f, 8.f);
                    if (ui::Btn("bk.banall", "Ban all of them", Icon::Ban, BtnStyle::Primary))
                        Clean(a, gid, "ban");
                }
            }
        }
        ui::CardEnd();
        ui::ColumnEnd();
    }
};

// Insights
struct InsightsPage : PageBase {
    Fetch data;
    int range = 1;

    void Show(App&) override { data.Reset(); }

    void Draw(App& a) override {
        ui::Title(
            "Insights",
            "Who on your team does how much, what happens most, and who keeps causing trouble. Counted from the saved cases.");
        ui::Gap(12.f);
        if (a.ServerBar("in", false))
            return;
        static const long long days[] = {7, 30, 90, 365};
        std::string gid = a.Gid();
        ui::Gap(14.f);
        ui::Seg("in.range", range, {"7 days", "30 days", "90 days", "A year"});
        std::string key = gid + "|" + std::to_string(range);
        data.Ensure(a, "insights", jobj({{"gid", gid}, {"days", days[range]}}), key);
        ui::Gap(14.f);
        if (!data.Ready(key)) {
            ui::Text(data.error().empty() ? "Counting..." : data.error(), col::textMute);
            return;
        }
        const Json& r = data.data();
        if (ui::CardBegin("in.days",
                          ("Actions per day (" + Plural(r["total"].asInt(), "action") + " in total)").c_str(),
                          range > 1 ? "The chart shows the last 30 days." : nullptr)) {
            const std::vector<Json>& v = r["per_day"].arr();
            long long top = 1;
            for (const Json& x : v)
                top = std::max(top, x["n"].asInt());
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 p = ImGui::GetCursorScreenPos();
            float w = ui::Avail(), h = 120.f, step = v.empty() ? w : w / (float)v.size();
            dl->AddLine(ImVec2(p.x, p.y + h), ImVec2(p.x + w, p.y + h), Fade(col::border), 1.f);
            for (size_t i = 0; i < v.size(); i++) {
                float x0 = p.x + step * (float)i, bw = std::min(24.f, step - 4.f), x = x0 + (step - bw) * .5f,
                      bh = (h - 18.f) * (float)v[i]["n"].asInt() / (float)top;
                if (v[i]["n"].asInt() > 0)
                    dl->AddRectFilled(ImVec2(x, p.y + h - std::max(3.f, bh)), ImVec2(x + bw, p.y + h),
                                      Fade(col::accent), 4.f, ImDrawFlags_RoundCornersTop);
                if (v[i]["n"].asInt() == top && top > 0 && v[i]["n"].asInt() > 0)
                    TxtC(dl, F.small, ImVec2(x0 - 10.f, p.y + h - bh - 18.f),
                         ImVec2(x0 + step + 10.f, p.y + h - bh), Fade(col::text), v[i]["n"].text().c_str());
                if (ImGui::IsMouseHoveringRect(ImVec2(x0, p.y), ImVec2(x0 + step, p.y + h + 20.f)))
                    ImGui::SetTooltip("%s: %s", v[i]["day"].asStr().c_str(),
                                      Plural(v[i]["n"].asInt(), "action").c_str());
            }
            if (!v.empty()) {
                Txt(dl, F.small, ImVec2(p.x, p.y + h + 6.f), Fade(col::textMute),
                    v.front()["day"].asStr().c_str());
                TxtR(dl, F.small, ImVec2(p.x + w, p.y + h + 6.f), Fade(col::textMute),
                     v.back()["day"].asStr().c_str());
            }
            ImGui::Dummy(ImVec2(w, h + 26.f));
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("in.mods", "Your team")) {
            const std::vector<Json>& m = r["mods"].arr();
            if (m.empty())
                ui::Note("No cases in this time.", col::textMute);
            else {
                float W = ui::Avail();
                const float cx[] = {.40f, .52f, .64f, .76f, .88f};
                const char* heads[] = {"Total", "Warns", "Timeouts", "Kicks", "Bans"};
                ImDrawList* dl = ImGui::GetWindowDrawList();
                ImVec2 p = ImGui::GetCursorScreenPos();
                for (int i = 0; i < 5; i++)
                    Txt(dl, F.small, ImVec2(p.x + W * cx[i], p.y), Fade(col::textMute), heads[i]);
                ImGui::Dummy(ImVec2(W, 18.f));
                ui::List("in.modrows", (int)m.size(), 40.f, std::min(320.f, 40.f * (float)m.size() + 8.f),
                         [&](int i, ImDrawList* l, ImVec2 mn, ImVec2, bool) {
                             const Json& x = m[(size_t)i];
                             const char* k[] = {"total", "warn", "timeout", "kick", "ban"};
                             ui::Cell(l, mn, 14.f, W * .36f, x["name"].asStr());
                             for (int c = 0; c < 5; c++)
                                 ui::Cell(l, mn, W * cx[c], W * .1f, x[k[c]].text(),
                                          c ? col::textDim : col::text);
                         });
            }
        }
        ui::CardEnd();
        ui::Gap(14.f);
        std::vector<float> w = ui::Columns(2, 16.f);
        ui::ColumnBegin(w[0]);
        if (ui::CardBegin("in.kinds", "What happened")) {
            if (r["kinds"].size() == 0)
                ui::Note("Nothing yet.", col::textMute);
            for (const Json& k : r["kinds"].arr())
                ui::Text(k["n"].text() + " x " + k["name"].asStr());
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        if (ui::CardBegin("in.users", "Most cases", "People who come up again and again.")) {
            if (r["users"].size() == 0)
                ui::Note("Nobody.", col::textMute);
            for (size_t i = 0; i < r["users"].size(); i++) {
                const Json& u = r["users"].at(i);
                std::string uid = u["id"].asStr(), nm = u["name"].asStr();
                if (i)
                    ui::Gap(4.f);
                if (ui::Btn(("in.user." + uid).c_str(), (nm + "  (" + u["n"].text() + ")").c_str(),
                            Icon::User, BtnStyle::Ghost))
                    OpenActionDialog(a, gid, uid, nm, "note");
            }
        }
        ui::CardEnd();
        ui::ColumnEnd();
    }
};

// namespace
}  // namespace

std::unique_ptr<PageBase> MakeModulePage(Page p) {
    auto page = [](const char* t, const char* s, std::vector<std::string> ids) {
        return std::unique_ptr<PageBase>(new ModulePage(t, s, std::move(ids)));
    };
    switch (p) {
        case Page::EventLog:
            return page("Event Log",
                        "A diary of your server: what was deleted, edited, renamed or changed, and by whom.",
                        {"eventlog"});
        case Page::AntiNuke:
            return page("Anti-Nuke",
                        "If a moderator's account is hacked, this stops it from emptying your server.",
                        {"antinuke"});
        case Page::Tickets:
            return std::unique_ptr<PageBase>(new TicketsPage());
        case Page::Reports:
            return page("Reports & Ideas",
                        "Let members tell you about problems and share ideas, without pinging everyone.",
                        {"reports", "suggestions"});
        case Page::SelfRoles:
            return page("Verify & Roles",
                        "A button to get in, buttons to pick roles, and roles that survive leaving.",
                        {"verify", "selfroles", "rolekeep"});
        case Page::Replies:
            return page("Auto Replies & Tags", "Answer the same questions without typing the same answers.",
                        {"autoreply", "tags"});
        case Page::Schedule:
            return page("Channel Helpers", "Reminders, sticky messages, and channels that tidy themselves.",
                        {"schedule", "sticky", "autoclean"});
        case Page::Names:
            return page("Names & Watchlist", "Keep nicknames decent and keep an eye on certain people.",
                        {"names", "watch"});
        case Page::Bulk:
            return std::unique_ptr<PageBase>(new BulkPage());
        case Page::Insights:
            return std::unique_ptr<PageBase>(new InsightsPage());
        default:
            return nullptr;
    }
}

// namespace vg
}  // namespace vg
