// modulepage.h - a page made of module settings. The card is drawn from the module's description in
// src/core/moddefs.cpp: there is no page code per setting.
#pragma once
#include <algorithm>
#include "../core/modules.h"
#include "../core/premium.h"
#include "pagekit.h"

namespace vg {
namespace pg {

inline Choices OptionChoices(const std::string& type) {
    Choices c;
    for (const auto& o : split(type.substr(5), '|')) {
        std::string l = o;
        l[0] = (char)std::toupper((unsigned char)l[0]);
        c.push_back({o, l});
    }
    return c;
}

inline bool HasPanel(const std::string& id) {
    return id == "tickets" || id == "verify" || id == "selfroles" || id == "streamer";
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
        else if (f.type == "voice") {
            Choices c{{"", "Pick a voice channel..."}};
            for (const Json& x : in["voice"].arr())
                if (!x["stage"].asBool())
                    c.push_back({x["id"].asStr(), x["name"].asStr()});
            DPick(dr, id, path, label, c);
        } else if (f.type == "category") {
            Choices c{{"", "No category"}};
            for (const Json& x : in["categories"].arr())
                c.push_back({x["id"].asStr(), x["name"].asStr()});
            DPick(dr, id, path, label, c);
        }
        // by id: a renamed role keeps working
        else if (f.type == "role") {
            Choices c{{"", "Pick a role..."}};
            for (const Json& x : in["roles"].arr())
                if (!x["managed"].asBool())
                    c.push_back({x["id"].asStr(), x["name"].asStr()});
            DPick(dr, id, path, label, c);
        } else if (startsWith(f.type, "pick:"))
            DPick(dr, id, path, label, OptionChoices(f.type));
        else {
            DText(dr, id, path, label, hint ? hint : "");
            return;
        }
        if (hint)
            Help(hint);
    }

    /// tick the roles here and each gets its own entry below
    void PickRoles(Draft& dr, const std::string& id, const ModDef& m) {
        const std::string key = m.item[0].key;
        std::vector<std::string> had, now;
        for (const Json& x : dr.v["items"].arr())
            if (!x[key].asStr().empty())
                had.push_back(x[key].asStr());
        now = had;
        bool changed = ui::MultiSelect((id + ".roles").c_str(), "Roles", now, RoleOptions(info.data(), true),
                                       "Click to pick roles...");
        ui::Gap(8.f);
        if (!changed)
            return;
        auto in = [](const std::vector<std::string>& v, const std::string& x) {
            return std::find(v.begin(), v.end(), x) != v.end();
        };
        std::vector<Json>& v = dr.At("items").arrMut();
        // empty entries make room, unticked ones go
        v.erase(std::remove_if(v.begin(), v.end(), [&](const Json& x) { return !in(now, x[key].asStr()); }),
                v.end());
        for (const std::string& r : now) {
            if (in(had, r))
                continue;
            if (v.size() >= m.maxItems) {
                Toast("That's the most there can be: " + std::to_string(m.maxItems) + " roles.", false);
                break;
            }
            Json it = Json::object();
            for (const ModField& f : m.item)
                it[f.key] = f.def;
            it[key] = r;
            v.push_back(it);
        }
        dr.sbuf.clear();
        dr.nbuf.clear();
    }

    void DrawModule(App& a, const std::string& gid, const ModDef& m) {
        if (premium::needs(m.id) && Locked(a, m.name.c_str(), 0.f))
            return;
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
                if (m.item[0].type == "role")
                    PickRoles(dr, id, m);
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
                        // the text boxes are filled again from what is left
                        std::vector<Json>& v = dr.At("items").arrMut();
                        v.erase(v.begin() + (long)i);
                        dr.sbuf.clear();
                        dr.nbuf.clear();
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
                ui::Select((id + ".where").c_str(),
                           m.id == "streamer" ? "Post the card with my links in" : "Post the button in", ch,
                           names, std::max(100.f, ui::Avail() - 118.f));
                ImGui::SameLine(0.f, 10.f);
                ui::Wrap(104.f);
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

    // above the settings card
    virtual void Before(App&, const std::string&) {}

    void Draw(App& a) override {
        ui::Title(title, sub);
        if (premium::needs(ids[0]) && Locked(a, title))
            return;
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
            Before(a, gid);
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

}  // namespace pg
}  // namespace vg
