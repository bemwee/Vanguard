// pages_srv.cpp - Chat, Server Channels, Server Members, Logs, Database
#include <algorithm>
#include <cmath>
#include <cstdio>
#include "pagekit.h"
#include "pages.h"

namespace vg {
namespace {
using namespace pg;

bool NoServer(App& a, const char* id, bool withBot = false) {
    return a.ServerBar(id, withBot);
}

std::string Bytes(double n) {
    char b[48];
    if (n > 1048576.0)
        std::snprintf(b, sizeof b, "%.1f MB", n / 1048576.0);
    else
        std::snprintf(b, sizeof b, "%lld KB", (long long)std::max(1.0, std::round(n / 1024.0)));
    return b;
}

// Chat
struct Chat : PageBase {
    Fetch chans, hist, info;
    int chan = 0, tab = 0;
    std::vector<std::string> roles;
    std::string rolesOf;
    std::string text, eTitle, eDesc, eColor = "#e8394d";
    bool ping = false;

    void Show(App&) override {
        chans.Reset();
        hist.Reset();
        info.Reset();
        chan = 0;
    }

    void Draw(App& a) override {
        ui::Title("Chat", "Read a channel and speak in it as your bot - plain messages or embeds.");
        if (NoServer(a, "ch"))
            return;
        std::string gid = a.Gid();
        chans.Ensure(a, "chatChannels", jobj({{"gid", gid}}), gid);
        info.Ensure(a, "guildInfo", jobj({{"gid", gid}}), gid);
        if (rolesOf != gid) {
            roles.clear();
            rolesOf = gid;
        }
        Choices cc{{"", "Pick a channel..."}};
        if (chans.Ready(gid))
            for (const Json& c : chans.data().arr())
                cc.push_back(
                    {c["id"].asStr(), (c["category"].asStr().empty() ? "" : c["category"].asStr() + " / ") +
                                          "#" + c["name"].asStr()});
        if (chan >= (int)cc.size())
            chan = 0;
        std::string cid = cc[(size_t)chan].first;
        if (!cid.empty())
            hist.Ensure(a, "chatHistory", jobj({{"gid", gid}, {"channelId", cid}, {"limit", 60}}),
                        gid + "|" + cid + "|" + std::to_string(reload) + "|" +
                            std::to_string((long long)(ImGui::GetTime() / 3.0)));
        ui::Gap(14.f);
        std::vector<std::string> names;
        for (const auto& c : cc)
            names.push_back(c.second);
        ui::Select("ch.channel", "Channel", chan, names, 380.f);
        ImGui::SameLine(0.f, 12.f);
        ui::Wrap(120.f);
        ImGui::BeginGroup();
        ui::Nudge(18.f);
        if (ui::Btn("ch.reload", "Reload", Icon::Restore, BtnStyle::Ghost)) {
            reload++;
        }
        ImGui::EndGroup();
        if (hist.loaded() && !cid.empty() && !hist.data()["channel"]["topic"].asStr().empty())
            ui::Note(hist.data()["channel"]["topic"].asStr(), col::textMute);
        ui::Gap(10.f);
        const std::vector<Json>& rows = cid.empty() ? std::vector<Json>() : hist.data()["rows"].arr();
        if (rows.empty())
            ui::Text(cid.empty() ? "Pick a channel above." : "Nothing here yet.", col::textMute);
        ui::List(
            "ch.list", (int)rows.size(), 62.f, std::max(180.f, std::min(360.f, ui::FillHeight(330.f, 180.f))),
            [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                const Json& m = rows[(size_t)i];
                Avatar(dl, ImVec2(mn.x + 30.f, mn.y + 24.f), 15.f, col::accentDim,
                       Initial(m["author_display"].asStr()).c_str());
                std::string who = m["author_display"].asStr() + (m["is_bot"].asBool() ? "  BOT" : "");
                Txt(dl, F.body, ImVec2(mn.x + 56.f, mn.y + 8.f), Fade(col::text), who.c_str());
                Txt(dl, F.small, ImVec2(mn.x + 66.f + TextSz(F.body, who.c_str()).x, mn.y + 11.f),
                    Fade(col::textMute), ClockIso(m["ts"].asStr()).c_str());
                std::string line = m["content"].asStr();
                for (char& c : line)
                    if (c == '\n')
                        c = ' ';
                if (line.empty() && m["media"].size())
                    line = "(" + m["media"].at(0).at(0).asStr() + ")";
                Txt(dl, F.body, ImVec2(mn.x + 56.f, mn.y + 32.f), Fade(col::textDim),
                    Fit(F.body, line, mx.x - mn.x - 80.f).c_str());
            },
            -1, true);
        ui::Gap(14.f);
        if (ui::CardBegin("ch.send")) {
            ui::Seg("ch.tab", tab, {"Message", "Embed (fancy box)"});
            ui::Gap(10.f);
            ui::MultiSelect("ch.roles", "Roles to ping", roles,
                            info.Ready(gid) ? RoleOptions(info.data(), false) : std::vector<ui::Option>(),
                            "Nobody - click to pick roles...");
            ui::Gap(8.f);
            if (tab == 0) {
                ui::InputMulti("ch.text", nullptr, text, 80.f);
                ui::Gap(6.f);
                ui::Switch("ch.ping", "Allow @everyone / @here", &ping);
                ui::Gap(4.f);
                if (ui::Btn("ch.sendbtn", "Send", Icon::Chat))
                    SendText(a, gid, cid);
            } else {
                ui::Input("ch.etitle", "Title", eTitle, "Title");
                ui::Gap(6.f);
                ui::InputMulti("ch.edesc", "Text", eDesc, 90.f);
                ui::Gap(6.f);
                ui::Input("ch.ecolor", "Colour (hex, like #e8394d)", eColor, "#e8394d", 200.f);
                ui::Gap(8.f);
                if (ui::Btn("ch.embedbtn", "Send embed", Icon::Chat)) {
                    if (cid.empty())
                        Toast("Pick a channel first.", false);
                    else
                        a.Do("chatEmbed",
                             jobj({{"gid", gid},
                                   {"channelId", cid},
                                   {"title", eTitle},
                                   {"description", eDesc},
                                   {"color", eColor},
                                   {"roles", RoleList()}}),
                             [this](const Json&) {
                                 roles.clear();
                                 eTitle.clear();
                                 eDesc.clear();
                                 reload++;
                             });
                }
            }
        }
        ui::CardEnd();
    }

    Json RoleList() const {
        Json out = Json::array();
        for (const std::string& r : roles)
            out.push(r);
        return out;
    }

    void SendText(App& a, const std::string& gid, const std::string& cid) {
        if (cid.empty()) {
            Toast("Pick a channel first.", false);
            return;
        }
        bool everyone =
            ping && (text.find("@everyone") != std::string::npos || text.find("@here") != std::string::npos);
        std::string t = text;
        bool pg2 = ping;
        App* ap = &a;
        Json rl = RoleList();
        auto go = [this, ap, gid, cid, t, pg2, rl]() {
            ap->Do(
                "chatSend",
                jobj({{"gid", gid}, {"channelId", cid}, {"text", t}, {"pingEveryone", pg2}, {"roles", rl}}),
                [this](const Json& r) {
                    if (!r["quiet"].asStr().empty())
                        Toast(r["quiet"].asStr(), false);
                    text.clear();
                    roles.clear();
                    reload++;
                });
        };
        if (everyone)
            ui::Confirm("Ping everyone?", "This message can notify every member.", "Send it", true, go);
        else
            go();
    }

    long long reload = 0;
};

// Server channels
struct SrvChannels : PageBase {
    Fetch list;
    long long rev = 0;

    void Show(App&) override { list.Reset(); }

    static Icon TypeIcon(int t) {
        return t == 4                 ? Icon::Folder
               : t == 2               ? Icon::Signal
               : t == 5               ? Icon::Chat
               : (t == 15 || t == 16) ? Icon::List
                                      : Icon::Hash;
    }

    void Draw(App& a) override {
        ui::Title(
            "Channels",
            "Create, rename, delete, lock or slow down channels on a live server - changes happen on Discord straight away.");
        if (NoServer(a, "sc"))
            return;
        std::string gid = a.Gid();
        list.Ensure(a, "channelList", jobj({{"gid", gid}}), gid + "|" + std::to_string(rev));
        // order: loose channels, then each category with its channels
        std::vector<Json> out;
        const std::vector<Json>& all = list.Ready(gid + "|" + std::to_string(rev)) || list.loaded()
                                           ? list.data().arr()
                                           : std::vector<Json>();
        std::vector<Json> cats, kids;
        for (const Json& c : all)
            (c["type"].asInt() == 4 ? cats : kids).push_back(c);
        auto byPos = [](const Json& x, const Json& y) {
            return x["position"].asInt() < y["position"].asInt();
        };
        std::stable_sort(cats.begin(), cats.end(), byPos);
        auto kidsOf = [&](const std::string& pid) {
            std::vector<Json> v;
            for (const Json& c : kids)
                if (c["parent_id"].asStr() == pid)
                    v.push_back(c);
            std::stable_sort(v.begin(), v.end(), [](const Json& x, const Json& y) {
                bool vx = x["type"].asInt() == 2, vy = y["type"].asInt() == 2;
                return vx != vy ? vy : x["position"].asInt() < y["position"].asInt();
            });
            return v;
        };
        for (const Json& c : kidsOf(""))
            out.push_back(c);
        for (const Json& cat : cats) {
            out.push_back(cat);
            for (const Json& c : kidsOf(cat["id"].asStr()))
                out.push_back(c);
        }
        ui::Tag(std::to_string(all.size()) + " channels", col::accentHi, "sc.count");
        ui::Gap(14.f);
        if (ui::CardBegin("sc.card")) {
            if (ui::Btn("sc.newtext", "Text channel", Icon::Plus))
                Create(a, gid, "text", cats);
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("sc.newvoice", "Voice channel", Icon::Plus, BtnStyle::Ghost))
                Create(a, gid, "voice", cats);
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("sc.newcat", "Category", Icon::Plus, BtnStyle::Ghost))
                Create(a, gid, "category", cats);
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("sc.reload", "Refresh", Icon::Restore, BtnStyle::Ghost))
                rev++;
            ui::Gap(10.f);
            if (out.empty())
                ui::Text("No channels.", col::textMute);
            ui::List("sc.list", (int)out.size(), 46.f, ui::FillHeight(60.f, 260.f),
                     [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                         const Json& c = out[(size_t)i];
                         int t = (int)c["type"].asInt();
                         bool cat = t == 4, text = t == 0 || t == 5;
                         float cy = (mn.y + mx.y) * .5f;
                         float ind = !cat && !c["parent_id"].asStr().empty() ? 28.f : 0.f;
                         DrawIcon(dl, TypeIcon(t), ImVec2(mn.x + 26.f + ind, cy), 16.f,
                                  Fade(cat ? col::text : col::accentHi), 1.6f);
                         std::string nm = c["name"].asStr();
                         Txt(dl, cat ? F.mid : F.body,
                             ImVec2(mn.x + 46.f + ind, cy - (cat ? F.mid : F.body)->FontSize * .5f),
                             Fade(cat ? col::text : col::textDim),
                             Fit(cat ? F.mid : F.body, nm, mx.x - mn.x - 400.f).c_str());
                         float tx = mn.x + 56.f + ind +
                                    TextSz(cat ? F.mid : F.body,
                                           Fit(cat ? F.mid : F.body, nm, mx.x - mn.x - 400.f).c_str())
                                        .x;
                         if (c["locked"].asBool()) {
                             Txt(dl, F.small, ImVec2(tx, cy - 7.f), Fade(col::warn), "Locked");
                             tx += 56.f;
                         }
                         if (c["slowmode"].asInt() > 0)
                             Txt(dl, F.small, ImVec2(tx, cy - 7.f), Fade(IM_COL32(94, 162, 255, 255)),
                                 ("Slowmode " + std::to_string(c["slowmode"].asInt()) + "s").c_str());
                         // buttons (right to left): delete, rename, slowmode, lock
                         float x = mx.x - 14.f;
                         struct B {
                             const char* id;
                             Icon ic;
                             bool show;
                         } bs[] = {{"del", Icon::Close, true},
                                   {"ren", Icon::List, true},
                                   {"slow", Icon::Clock, text},
                                   {"lock", c["locked"].asBool() ? Icon::Check : Icon::Ban, text}};
                         for (auto& b : bs) {
                             if (!b.show)
                                 continue;
                             ImVec2 a1(x - 32.f, cy - 16.f), b1(x, cy + 16.f);
                             bool hv = false;
                             ImGui::PushID(b.id);
                             ImGui::PushID(i);
                             bool click = Hit("##b", a1, b1, &hv);
                             ImGui::PopID();
                             ImGui::PopID();
                             DebugPoints()[std::string("sc.") + b.id + "#" + std::to_string(i)] =
                                 ImVec2((a1.x + b1.x) * .5f, cy);
                             dl->AddRectFilled(a1, b1, Fade(hv ? col::cardHi : col::bg), Corner(8.f));
                             dl->AddRect(a1, b1, Fade(col::border), Corner(8.f), 0, 1.f);
                             DrawIcon(dl, b.ic, ImVec2((a1.x + b1.x) * .5f, cy), 14.f,
                                      Fade(std::string(b.id) == "del" && hv ? col::accentHi : col::textDim),
                                      1.6f);
                             x -= 40.f;
                             if (click)
                                 Act(a, gid, c, b.id);
                         }
                     });
        }
        ui::CardEnd();
    }

    void Act(App& a, const std::string& gid, const Json& c, const std::string& what) {
        std::string cid = c["id"].asStr(), nm = c["name"].asStr();
        App* ap = &a;
        if (what == "lock")
            ap->Do("lockChannel", jobj({{"gid", gid}, {"channelId", cid}, {"lock", !c["locked"].asBool()}}),
                   [this](const Json&) { rev++; });
        else if (what == "del")
            ui::Confirm("Delete \"" + nm + "\"?",
                        c["type"].asInt() == 4 ? "The channels inside stay, but lose their category."
                                               : "Its messages are gone for good.",
                        "Delete it", true, [this, ap, gid, cid]() {
                            ap->Do("chanDelete", jobj({{"gid", gid}, {"channelId", cid}}),
                                   [this](const Json&) { rev++; });
                        });
        else if (what == "ren") {
            auto name = std::make_shared<std::string>(nm);
            ui::Dialog d;
            d.title = "Rename \"" + nm + "\"";
            d.ok = "Rename";
            d.body = [name]() {
                ui::Input("sc.rename", "New name", *name, "");
            };
            d.onOk = [this, ap, gid, cid, name]() {
                ap->Do("chanRename", jobj({{"gid", gid}, {"channelId", cid}, {"name", *name}}),
                       [this](const Json&) { rev++; });
                return true;
            };
            ui::OpenDialog(d);
        } else if (what == "slow") {
            auto sec = std::make_shared<double>((double)c["slowmode"].asInt());
            ui::Dialog d;
            d.title = "Slowmode in #" + nm;
            d.ok = "Set";
            d.body = [sec]() {
                ui::Num("sc.slowsec", "Seconds between messages", *sec, 0, 21600, 140.f);
                ui::Note("0 turns slowmode off. The most Discord allows is 21600 (6 hours).", col::textMute);
            };
            d.onOk = [this, ap, gid, cid, sec]() {
                ap->Do("slowmode", jobj({{"gid", gid}, {"channelId", cid}, {"seconds", (long long)*sec}}),
                       [this](const Json&) { rev++; });
                return true;
            };
            ui::OpenDialog(d);
        }
    }

    void Create(App& a, const std::string& gid, const std::string& kind, const std::vector<Json>& cats) {
        auto name = std::make_shared<std::string>();
        auto parent = std::make_shared<int>(0);
        auto names = std::make_shared<std::vector<std::string>>();
        auto ids = std::make_shared<std::vector<std::string>>();
        names->push_back("No category");
        ids->push_back("");
        for (const Json& c : cats) {
            names->push_back(c["name"].asStr());
            ids->push_back(c["id"].asStr());
        }
        App* ap = &a;
        ui::Dialog d;
        d.title = "New " + kind + (kind == "category" ? "" : " channel");
        d.ok = "Create";
        d.body = [name, parent, names, kind]() {
            ui::Input("sc.name", "Name", *name, kind == "text" ? "general-chat" : "Name");
            if (kind == "text")
                ui::Note("Spaces become dashes, capitals become small letters.", col::textMute);
            if (kind != "category") {
                ui::Gap(8.f);
                ui::Select("sc.parent", "Inside category", *parent, *names);
            }
        };
        d.onOk = [this, ap, gid, kind, name, parent, ids]() {
            ap->Do(
                "chanCreate",
                jobj({{"gid", gid}, {"kind", kind}, {"name", *name}, {"parentId", (*ids)[(size_t)*parent]}}),
                [this](const Json&) { rev++; });
            return true;
        };
        ui::OpenDialog(d);
    }
};

// Server members
struct SrvMembers : PageBase {
    Fetch list;
    std::string q;
    int view = 0;
    long long rev = 0;

    void Show(App&) override { list.Reset(); }

    void Draw(App& a) override {
        ui::Title(
            "Server Members",
            "Everyone in the server. Click a person to moderate them, or look at the ban list to unban someone.");
        if (NoServer(a, "sm"))
            return;
        std::string gid = a.Gid();
        std::string key = gid + "|" + std::to_string(view) + "|" + q + "|" + std::to_string(rev);
        if (view == 0)
            list.Ensure(a, "memberList", jobj({{"gid", gid}, {"q", q}, {"limit", 500}}), key);
        else
            list.Ensure(a, "banList", jobj({{"gid", gid}}), key);
        std::vector<Json> rows;
        long long total = 0;
        if (list.Ready(key)) {
            if (view == 0) {
                rows = list.data()["rows"].arr();
                total = list.data()["total"].asInt();
            } else {
                std::string f = lower(q);
                for (const Json& b : list.data().arr())
                    if (f.empty() || lower(b["name"].asStr()).find(f) != std::string::npos ||
                        b["id"].asStr() == f)
                        rows.push_back(b);
                total = (long long)list.data().size();
            }
        }
        ui::Tag(view == 1 ? std::to_string(total) + " banned" : Commas(total) + " members", col::accentHi,
                "sm.count");
        ui::Gap(14.f);
        if (!list.error().empty() && !list.loading()) {
            ui::Callout(list.error(), 1);
            ui::Gap(10.f);
        }
        if (ui::CardBegin("sm.card")) {
            ui::Input("sm.search", nullptr, q, "Search by name or ID...", 300.f);
            ImGui::SameLine(0.f, 12.f);
            ui::Seg("sm.view", view, {"Members", "Banned"});
            ImGui::SameLine(0.f, 12.f);
            if (ui::Btn("sm.reload", "Refresh", Icon::Restore, BtnStyle::Ghost))
                rev++;
            ui::Gap(10.f);
            if (rows.empty())
                ui::Text(view == 1        ? "Nobody is banned."
                         : list.loading() ? "Loading..."
                                          : "Nobody matches.",
                         col::textMute);
            ui::ListResult lr = ui::List(
                "sm.list", (int)rows.size(), 54.f, ui::FillHeight(70.f, 260.f),
                [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                    const Json& m = rows[(size_t)i];
                    float cy = (mn.y + mx.y) * .5f;
                    bool ban = view == 1;
                    std::string disp = ban ? m["name"].asStr() : m["display"].asStr();
                    Avatar(dl, ImVec2(mn.x + 30.f, cy), 15.f, col::accentDim, Initial(disp).c_str());
                    Txt(dl, F.body, ImVec2(mn.x + 56.f, mn.y + 8.f), Fade(col::text),
                        Fit(F.body, disp, mx.x - mn.x - 420.f).c_str());
                    Txt(dl, F.small, ImVec2(mn.x + 56.f, mn.y + 30.f), Fade(col::textMute),
                        ("@" + m["name"].asStr() + " - " + m["id"].asStr()).c_str());
                    float tx = mx.x - 170.f;
                    if (ban)
                        TxtR(dl, F.small, ImVec2(tx, cy - 7.f), Fade(col::accent),
                             Fit(F.small, m["reason"].asStr().empty() ? "No reason" : m["reason"].asStr(),
                                 240.f)
                                 .c_str());
                    else {
                        std::string tags;
                        if (m["bot"].asBool())
                            tags += "BOT  ";
                        if (m["timeout"].isStr() && !m["timeout"].asStr().empty())
                            tags += "Timed out  ";
                        for (size_t k = 0; k < m["roles"].size() && k < 3; k++)
                            tags += m["roles"].at(k).asStr() + "  ";
                        if (m["roles"].size() > 3)
                            tags += "+" + std::to_string(m["roles"].size() - 3);
                        TxtR(dl, F.small, ImVec2(tx, cy - 7.f), Fade(col::textDim),
                             Fit(F.small, tags, 280.f).c_str());
                    }
                    ImVec2 a1(mx.x - 150.f, cy - 17.f), b1(mx.x - 14.f, cy + 17.f);
                    bool hv = false;
                    ImGui::PushID("act");
                    ImGui::PushID(i);
                    bool click = Hit("##act", a1, b1, &hv);
                    ImGui::PopID();
                    ImGui::PopID();
                    DebugPoints()["sm.act#" + std::to_string(i)] = ImVec2((a1.x + b1.x) * .5f, cy);
                    dl->AddRectFilled(a1, b1, Fade(hv ? col::accent : col::accentDim), Corner(9.f));
                    TxtC(dl, F.body, a1, b1, Fade(TextOn(hv ? col::accent : col::accentDim)),
                         ban ? "Unban" : "Moderate");
                    if (click)
                        Pick(a, gid, m, ban);
                });
            if (lr.clicked >= 0 && view == 0)
                Pick(a, gid, rows[(size_t)lr.clicked], false);
            ui::Note(Commas((long long)rows.size()) + " shown" +
                         (view == 0 && total > (long long)rows.size() ? " - search to narrow it down" : ""),
                     col::textMute);
        }
        ui::CardEnd();
    }

    void Pick(App& a, const std::string& gid, const Json& m, bool ban) {
        std::string id = m["id"].asStr(), nm = ban ? m["name"].asStr() : m["display"].asStr();
        App* ap = &a;
        if (!ban) {
            OpenActionDialog(a, gid, id, nm, "warn", [this]() { rev++; });
            return;
        }
        ui::Confirm("Unban " + nm + "?", "They can join again with an invite.", "Unban", false,
                    [this, ap, gid, id]() {
                        ap->Do("act",
                               jobj({{"gid", gid},
                                     {"kind", "unban"},
                                     {"uid", id},
                                     {"reason", "unbanned from the panel"}}),
                               [this](const Json&) { rev++; });
                    });
    }
};

// Logs
struct Logs : PageBase {
    Fetch rows;
    std::string q;
    int scope = 0;
    long long rev = 0;

    void Show(App&) override { rows.Reset(); }

    void Draw(App& a) override {
        ui::Title(
            "Logs",
            "A record of everything done through Vanguard - from the panel, slash commands, buttons and Auto Moderation.");
        if (NoServer(a, "lg"))
            return;
        std::string gid = a.Gid();
        rows.Ensure(a, "actions", jobj({{"gid", scope == 1 ? std::string() : gid}, {"limit", 500}}),
                    gid + "|" + std::to_string(scope) + "|" + std::to_string(rev) + "|" +
                        std::to_string((long long)(ImGui::GetTime() / 3.0)));
        std::vector<const Json*> list;
        std::string f = lower(q);
        const std::vector<Json>& all = rows.data()["rows"].arr();
        for (size_t i = all.size(); i-- > 0;) {
            const Json& r = all[i];
            if (f.empty() ||
                lower(r["text"].asStr() + " " + r["who"].asStr() + " " + r["guild"].asStr()).find(f) !=
                    std::string::npos)
                list.push_back(&r);
        }
        ui::Tag(Commas((long long)list.size()) + " entries", col::accentHi, "lg.count");
        ui::Gap(14.f);
        if (ui::CardBegin("lg.card")) {
            ui::Input("lg.search", nullptr, q, "Filter the log...", 300.f);
            ImGui::SameLine(0.f, 12.f);
            ui::Seg("lg.scope", scope, {"This server", "Every server"});
            ui::Gap(10.f);
            if (ui::Btn("lg.save", "Save as text", Icon::Download, BtnStyle::Ghost)) {
                std::string path = a.PickFile("Save the log", "*.txt", true, "vanguard_log.txt");
                if (!path.empty()) {
                    std::string out;
                    for (const Json& r : all)
                        out += r["ts"].asStr() + "\t" + r["guild"].asStr() + "\t" + r["who"].asStr() + "\t" +
                               r["text"].asStr() + "\r\n";
                    try {
                        atomicWrite(path, out);
                        Toast("Saved the log.", true);
                    } catch (const std::exception& e) {
                        Toast(std::string("Couldn't save: ") + e.what(), false);
                    }
                }
            }
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("lg.clear", "Clear", Icon::Close, BtnStyle::Ghost)) {
                App* ap = &a;
                ui::Confirm("Clear the whole log?", "This only removes the log lines - cases stay.",
                            "Clear it", true, [this, ap]() {
                                ap->Do(
                                    "clearActions", Json::object(), [this](const Json&) { rev++; },
                                    "Log cleared.");
                            });
            }
            ui::Gap(10.f);
            if (list.empty())
                ui::Text("Nothing has been done yet.", col::textMute);
            ui::List("lg.list", (int)list.size(), 40.f, ui::FillHeight(60.f, 260.f),
                     [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                         const Json& r = *list[(size_t)i];
                         float w = mx.x - mn.x;
                         Txt(dl, F.small, ImVec2(mn.x + 14.f, mn.y + 20.f - F.small->FontSize * .5f),
                             Fade(col::textMute), StampIso(r["ts"].asStr()).c_str());
                         ui::Cell(dl, mn, 150.f, w * 0.16f, r["guild"].asStr(), col::textDim, F.small);
                         ui::Cell(dl, mn, 150.f + w * 0.17f, w * 0.14f, r["who"].asStr(), col::textDim,
                                  F.small);
                         ui::Cell(dl, mn, 150.f + w * 0.32f, w * 0.66f - 150.f, r["text"].asStr(), col::text,
                                  F.small);
                     });
        }
        ui::CardEnd();
    }
};

// Database
struct Database : PageBase {
    Fetch stats;
    double days = 30;
    long long rev = 0;
    std::string backupPath;

    void Show(App&) override { stats.Reset(); }

    void Draw(App& a) override {
        ui::Title(
            "Database",
            "Vanguard keeps cases, notes, settings and (optionally) the messages it sees in one small file on your computer.");
        if (NoServer(a, "db"))
            return;
        std::string gid = a.Gid();
        stats.Ensure(
            a, "dbStats", jobj({{"gid", gid}}),
            gid + "|" + std::to_string(rev) + "|" + std::to_string((long long)(ImGui::GetTime() / 5.0)));
        const Json& s = stats.data();
        ui::Gap(14.f);
        float w3 = std::floor((ui::Avail() - 32.f) / 3.f);

        struct S {
            const char* id;
            const char* label;
            std::string v;
            Icon ic;
        };

        std::vector<S> cards = {{"db.messages", "Saved messages", Commas(s["messages"].asInt()), Icon::Chat},
                                {"db.here", "...in this server", Commas(s["here"].asInt()), Icon::Server},
                                {"db.cases", "Cases", Commas(s["cases"].asInt()), Icon::Folder},
                                {"db.notes", "Notes", Commas(s["notes"].asInt()), Icon::List},
                                {"db.actions", "Log entries", Commas(s["actions"].asInt()), Icon::Activity},
                                {"db.size", "File size", Bytes(s["size"].asNum()), Icon::Database}};
        for (size_t i = 0; i < cards.size(); i++) {
            if (i % 3)
                ImGui::SameLine(0.f, 16.f);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 mn = ImGui::GetCursorScreenPos(), mx(mn.x + w3, mn.y + 96.f);
            Card(dl, mn, mx, 0.f);
            Txt(dl, F.small, ImVec2(mn.x + 20.f, mn.y + 16.f), Fade(col::textDim), cards[i].label);
            Txt(dl, F.title, ImVec2(mn.x + 20.f, mn.y + 38.f), Fade(col::text), cards[i].v.c_str());
            DrawIcon(dl, cards[i].ic, ImVec2(mx.x - 34.f, mn.y + 34.f), 20.f, Fade(col::accentHi), 1.7f);
            DebugPoints()[cards[i].id] = ImVec2((mn.x + mx.x) * .5f, (mn.y + mx.y) * .5f);
            ImGui::Dummy(ImVec2(w3, 96.f));
            if (i % 3 == 2 && i + 1 < cards.size())
                ImGui::Dummy(ImVec2(1.f, 6.f));
        }
        ui::Gap(14.f);
        std::vector<float> w = ui::Columns(2, 16.f);
        ui::ColumnBegin(w[0]);
        if (ui::CardBegin("db.msgs", "Saved messages",
                          "The Moderation page shows them. Turn this off if you don't want chat stored.")) {
            bool on = s["archive"].asBool(true);
            if (ui::Switch("db.archive", "Save the messages the bot sees", &on,
                           "Only while the bot is online."))
                a.Do(
                    "dbArchive", jobj({{"on", on}}), [this](const Json&) { rev++; },
                    on ? "Messages are saved again." : "Messages are no longer saved.");
            ui::Gap(10.f);
            ui::Num("db.days", "Delete messages older than (days)", days, 1, 3650, 120.f);
            ui::Gap(4.f);
            App* ap = &a;
            long long dd = (long long)days;
            if (ui::Btn("db.deleteold", "Delete old messages", Icon::Close, BtnStyle::Ghost))
                ui::Confirm("Delete messages older than " + std::to_string(dd) + " days?",
                            "Cases and notes are not touched.", "Delete them", true, [this, ap, dd]() {
                                ap->Do("dbDeleteOld", jobj({{"days", dd}}), [this](const Json& r) {
                                    rev++;
                                    Toast("Deleted " + Commas(r["deleted"].asInt()) + " messages.", true);
                                });
                            });
            ui::Gap(8.f);
            if (ui::Btn("db.clearserver", "Delete this server's messages", Icon::Alert, BtnStyle::Ghost))
                ui::Confirm("Delete every saved message of this server?", "This cannot be undone.",
                            "Delete them", true, [this, ap, gid]() {
                                ap->Do("dbClearServer", jobj({{"gid", gid}}), [this](const Json& r) {
                                    rev++;
                                    Toast("Deleted " + Commas(r["deleted"].asInt()) + " messages.", true);
                                });
                            });
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        if (ui::CardBegin("db.safe", "Keep it safe",
                          "A backup is a copy of the whole database you can keep somewhere else.")) {
            if (ui::Btn("db.backup", "Make a backup", Icon::Download))
                a.Do(
                    "dbBackup", Json::object(), [this](const Json& r) { backupPath = r["path"].asStr(); },
                    "Backup saved.");
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("db.vacuum", "Tidy up the file", Icon::Wrench, BtnStyle::Ghost))
                a.Do("dbVacuum", Json::object(), [this](const Json&) { rev++; }, "Tidied up.");
            if (!backupPath.empty()) {
                ui::Gap(8.f);
                ui::Mono(backupPath, col::textMute);
            }
            ui::Gap(8.f);
            ui::Note("Database file: " + ui::Private(s["file"].asStr()), col::textMute);
        }
        ui::CardEnd();
        ui::ColumnEnd();
    }
};

}  // namespace

std::unique_ptr<PageBase> MakeSrvPage(Page p) {
    switch (p) {
        case Page::Chat:
            return std::make_unique<Chat>();
        case Page::SrvChannels:
            return std::make_unique<SrvChannels>();
        case Page::SrvMembers:
            return std::make_unique<SrvMembers>();
        case Page::Logs:
            return std::make_unique<Logs>();
        case Page::Database:
            return std::make_unique<Database>();
        default:
            return nullptr;
    }
}

}  // namespace vg
