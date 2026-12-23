// pagekit.h - small helpers the pages share
#pragma once
#include <map>
#include <memory>
#include <cmath>
#include "../core/util.h"
#include "app.h"

namespace vg {
namespace pg {

inline bool IsLoader(const std::string& busy) {
    return busy == "Connect" || busy == "Load source" || busy == "Load active server" ||
           busy == "Refresh servers";
}

inline std::string Plural(long long n, const char* one, const char* many = nullptr) {
    std::string w = n == 1 ? one : (many ? many : (std::string(one) + "s"));
    return Commas(n) + " " + w;
}

/// a Premium page without a key: says what it is and where to enter one. True = that is all there is to show.
inline bool Locked(App& a, const char* what, float gap = 14.f) {
    if (a.St()["license"]["premium"].asBool())
        return false;
    ui::Gap(gap);
    if (ui::CardBegin("pr.locked", (std::string(what) + " is part of Premium").c_str(),
                      "Your settings are kept. It starts working as soon as you enter a key.")) {
        if (ui::Btn("pr.key", "Enter a key", Icon::Key))
            a.GoTo(Page::License);
    }
    ui::CardEnd();
    return true;
}

inline long long Cnt(const Json& arr, size_t i) {
    return arr.at(i).asInt();
}

/// asks the controller something and hands you the answer (errors become a red toast; the answer never
/// becomes a toast)
inline void Query(App& a, const std::string& action, const Json& params,
                  std::function<void(const Json&)> ok) {
    a.C().async(action, params, [ok](const Controller::Result& r) {
        if (!r.ok) {
            Toast(r.error.empty() ? std::string("Something went wrong.") : r.error, false);
            return;
        }
        if (ok)
            ok(r.data);
    });
}

/// runs several actions one after the other; stops at the first problem (its red toast is shown). `done` runs
/// after the last one.
inline void RunSeq(App& a, std::vector<std::pair<std::string, Json>> steps,
                   std::function<void()> done = nullptr) {
    struct S {
        std::vector<std::pair<std::string, Json>> steps;
        size_t i = 0;
        std::function<void()> done;
        std::function<void(S*)> next;
    };

    auto s = std::make_shared<S>();
    s->steps = std::move(steps);
    s->done = std::move(done);
    std::shared_ptr<std::function<void()>> go = std::make_shared<std::function<void()>>();
    App* ap = &a;
    *go = [s, go, ap]() {
        if (s->i >= s->steps.size()) {
            std::function<void()> d = s->done;
            *go = nullptr;
            if (d)
                d();
            return;
        }
        std::pair<std::string, Json> st = s->steps[s->i++];
        ap->C().async(st.first, st.second, [s, go](const Controller::Result& r) {
            if (!r.ok) {
                Toast(r.error.empty() ? std::string("Something went wrong.") : r.error, false);
                *go = nullptr;
                return;
            }
            if (*go)
                (*go)();
        });
    };
    (*go)();
}

/// starts a long job (copy channels, pull members). Tells the person when something else is already running.
inline void StartJob(App& a, const std::string& action, const Json& params = Json::object()) {
    Query(a, action, params, [](const Json& r) {
        if (r["started"].isBool() && !r["started"].asBool())
            Toast(
                r["why"].asStr().empty()
                    ? std::string("Something else is still running - wait for it to finish, or press Cancel.")
                    : r["why"].asStr(),
                false);
    });
}

/// a tick box drawn at its centre
inline void DrawTick(ImDrawList* dl, ImVec2 c, bool on, float alpha = 1.f) {
    ImVec2 a(c.x - 10.f, c.y - 10.f), b(c.x + 10.f, c.y + 10.f);
    if (on) {
        dl->AddRectFilled(a, b, Fade(col::accent, alpha), Corner(6.f));
        DrawIcon(dl, Icon::Check, c, 14.f, Fade(TextOn(col::accent), alpha), 2.f);
    } else
        dl->AddRect(a, b, Fade(col::borderHi, alpha), Corner(6.f), 0, 1.5f);
}

inline std::string Clock(double ts) {
    std::string s = stampOf(ts);
    if (s.size() < 15)
        return "";
    return s.substr(9, 2) + ":" + s.substr(11, 2) + ":" + s.substr(13, 2);
}

inline std::string ClockIso(const std::string& iso) {
    double t = parseIso(iso);
    return t > 0 ? Clock(t) : std::string();
}

inline std::string StampIso(const std::string& iso) {
    double t = parseIso(iso);
    return t > 0 ? ui::When(t) : iso;
}

inline std::string Initial(const std::string& s) {
    std::string t = trim(s);
    if (t.empty())
        return "?";
    size_t n = 1;
    while (n < t.size() && (t[n] & 0xC0) == 0x80)
        n++;
    std::string r = t.substr(0, n);
    if (n == 1)
        r[0] = (char)std::toupper((unsigned char)r[0]);
    return r;
}

// A settings object edited in place ("draft"), saved with one button
struct Draft {
    // `owner` = what it was loaded for (the server id)
    Json v;
    bool loaded = false;
    std::string owner;
    std::map<std::string, std::string> sbuf;
    std::map<std::string, double> nbuf;

    void Set(const Json& j, const std::string& forWhom = "") {
        v = j;
        loaded = true;
        owner = forWhom;
        sbuf.clear();
        nbuf.clear();
    }

    void Clear() {
        loaded = false;
        owner.clear();
        sbuf.clear();
        nbuf.clear();
        v = Json();
    }

    static Json* Find(Json& root, const std::string& path, bool create) {
        Json* cur = &root;
        size_t i = 0;
        while (i <= path.size()) {
            size_t j = path.find('.', i);
            if (j == std::string::npos)
                j = path.size();
            std::string k = path.substr(i, j - i);
            // "frames.0.details": a number picks an item of a list
            if (cur->isArr()) {
                if (k.empty() || !allDigits(k) || k.size() > 6)
                    return nullptr;
                size_t ix = (size_t)std::stoul(k);
                if (ix >= cur->size())
                    return nullptr;
                cur = &cur->arrMut()[ix];
                i = j + 1;
                continue;
            }
            if (!create && !(cur->isObj() && cur->has(k)))
                return nullptr;
            cur = &(*cur)[k];
            i = j + 1;
        }
        return cur;
    }

    Json& At(const std::string& path) {
        Json* j = Find(v, path, true);
        static Json scratch;
        if (!j) {
            scratch = Json();
            return scratch;
        }
        return *j;
    }

    bool B(const std::string& path) {
        Json* j = Find(v, path, false);
        return j && j->asBool();
    }

    std::string S(const std::string& path) {
        Json* j = Find(v, path, false);
        return j ? j->asStr() : std::string();
    }

    double N(const std::string& path) {
        Json* j = Find(v, path, false);
        return j ? j->asNum() : 0.0;
    }
};

/// all of these edit draft.v[path]; `id` is the widget id prefix; they return true when the value changed
inline bool DSwitch(Draft& d, const std::string& id, const std::string& path, const char* label,
                    const char* hint = nullptr) {
    bool on = d.B(path);
    if (ui::Switch((id + "." + path).c_str(), label, &on, hint)) {
        d.At(path) = on;
        return true;
    }
    return false;
}

inline bool DText(Draft& d, const std::string& id, const std::string& path, const char* label,
                  const char* ph = "", float width = 0.f) {
    auto it = d.sbuf.find(path);
    if (it == d.sbuf.end())
        it = d.sbuf.emplace(path, d.S(path)).first;
    if (ui::Input((id + "." + path).c_str(), label, it->second, ph, width)) {
        d.At(path) = it->second;
        return true;
    }
    return false;
}

inline bool DArea(Draft& d, const std::string& id, const std::string& path, const char* label,
                  float height = 84.f) {
    auto it = d.sbuf.find(path);
    if (it == d.sbuf.end())
        it = d.sbuf.emplace(path, d.S(path)).first;
    if (ui::InputMulti((id + "." + path).c_str(), label, it->second, height)) {
        d.At(path) = it->second;
        return true;
    }
    return false;
}

inline bool DNum(Draft& d, const std::string& id, const std::string& path, const char* label, double lo,
                 double hi, float width = 110.f) {
    auto it = d.nbuf.find(path);
    if (it == d.nbuf.end())
        it = d.nbuf.emplace(path, d.N(path)).first;
    if (ui::Num((id + "." + path).c_str(), label, it->second, lo, hi, width)) {
        d.At(path) = (long long)std::llround(std::max(lo, std::min(hi, it->second)));
        return true;
    }
    return false;
}

// (value, label)
using Choices = std::vector<std::pair<std::string, std::string>>;

inline bool DPick(Draft& d, const std::string& id, const std::string& path, const char* label,
                  const Choices& items, float width = 0.f) {
    std::vector<std::string> names;
    int idx = -1;
    std::string cur = d.S(path);
    for (size_t i = 0; i < items.size(); i++) {
        names.push_back(items[i].second);
        if (items[i].first == cur)
            idx = (int)i;
    }
    if (idx < 0 && !items.empty() && cur.empty())
        idx = 0;
    if (ui::Select((id + "." + path).c_str(), label, idx, names, width)) {
        d.At(path) = items[(size_t)idx].first;
        return true;
    }
    return false;
}

/// "None" + the server's text channels (from the bot's guildInfo)
inline Choices ChannelChoices(const Json& info, const char* none = "None") {
    Choices c{{"", none}};
    for (const Json& x : info["text"].arr()) {
        std::string cat = x["category"].asStr();
        c.push_back({x["id"].asStr(), "#" + x["name"].asStr() + (cat.empty() ? "" : "  (" + cat + ")")});
    }
    return c;
}

/// the server's roles for ui::MultiSelect. giveable = leave out bot and booster roles, nobody can hand those
/// out
inline std::vector<ui::Option> RoleOptions(const Json& info, bool giveable) {
    std::vector<ui::Option> out;
    for (const Json& x : info["roles"].arr()) {
        if (giveable && x["managed"].asBool())
            continue;
        long long c = x["color"].asInt();
        out.push_back({x["id"].asStr(), x["name"].asStr(),
                       c ? IM_COL32((c >> 16) & 255, (c >> 8) & 255, c & 255, 255) : col::textMute});
    }
    return out;
}

/// many roles, saved as "id, id". Names from older versions are understood too.
inline bool DRoles(Draft& d, const std::string& id, const std::string& path, const char* label,
                   const Json& info, bool giveable, const char* none = "Click to pick roles...") {
    std::vector<ui::Option> items = RoleOptions(info, giveable);
    std::vector<std::string> picked;
    std::string saved = trim(d.S(path));
    auto add = [&](const std::string& word, bool keep) {
        for (const ui::Option& o : items)
            if (o.id == word || lower(o.name) == lower(word)) {
                picked.push_back(o.id);
                return true;
            }
        if (keep) {
            items.push_back({word, word + "  (not in this server)", col::warn});
            picked.push_back(word);
        }
        return false;
    };
    // a role's name can have a comma in it
    if (!saved.empty() && !add(saved, false))
        for (const std::string& part : split(saved, ','))
            if (!trim(part).empty())
                add(trim(part), true);
    if (!ui::MultiSelect((id + "." + path).c_str(), label, picked, items, none))
        return false;
    d.At(path) = join(picked, ", ");
    return true;
}

/// what the bot can be "doing" in its status
inline const Choices& BotDoing() {
    static const Choices c = {{"none", "Nothing"},           {"playing", "Playing"},
                              {"listening", "Listening to"}, {"watching", "Watching"},
                              {"competing", "Competing in"}, {"streaming", "Streaming"},
                              {"custom", "Custom text"}};
    return c;
}

inline int IndexOf(const Choices& c, const std::string& v) {
    for (size_t i = 0; i < c.size(); i++)
        if (c[i].first == v)
            return (int)i;
    return -1;
}

/// a value inside the saved settings by dotted path ("options.dry_run"); a null Json when it isn't there
inline const Json& CfgAt(const Json& cfg, const std::string& key) {
    static const Json none;
    const Json* cur = &cfg;
    size_t i = 0;
    while (i <= key.size()) {
        size_t j = key.find('.', i);
        if (j == std::string::npos)
            j = key.size();
        std::string k = key.substr(i, j - i);
        if (!cur->isObj() || !cur->has(k))
            return none;
        cur = &(*cur)[k];
        i = j + 1;
    }
    return *cur;
}

/// an on/off switch that is one saved setting. Shows the new position at once (the saved value arrives a
/// moment later).
inline bool CfgSwitch(App& a, const char* id, const char* label, const std::string& key, bool def,
                      const char* hint = nullptr) {
    // key -> (value just chosen, until when to trust it)
    static std::map<std::string, std::pair<bool, double>> pend;
    const Json& cur = CfgAt(a.St()["cfg"], key);
    bool v = cur.isBool() ? cur.asBool() : def;
    std::map<std::string, std::pair<bool, double>>::iterator it = pend.find(key);
    if (it != pend.end()) {
        if (ImGui::GetTime() < it->second.second)
            v = it->second.first;
        else
            pend.erase(it);
    }
    bool nv = v;
    if (ui::Switch(id, label, &nv, hint)) {
        pend[key] = std::make_pair(nv, ImGui::GetTime() + 1.0);
        a.Do("app.setCfg", jobj({{"key", key}, {"value", nv}}));
        return true;
    }
    return false;
}

/// one label + "?" help line for a row of controls
inline void Help(const char* t) {
    ui::Note(t, col::textMute);
}

inline void Inline(const char* t) {
    ImGui::SameLine(0.f, 10.f);
    ImGui::BeginGroup();
    ImGui::Dummy(ImVec2(1.f, 24.f));
    ImGui::AlignTextToFramePadding();
    ui::Note(t);
    ImGui::EndGroup();
}

/// the "do something to this person" box (warn, timeout, kick, ban, ...). `after` runs once it worked.
void OpenActionDialog(App& a, const std::string& gid, const std::string& uid, const std::string& name,
                      const std::string& kind = "warn", std::function<void()> after = nullptr);

}  // namespace pg
}  // namespace vg
