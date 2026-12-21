// modutil.h - small helpers shared by modules.cpp and modpanels.cpp
#pragma once
#include <string>
#include <utility>
#include <vector>
#include "json.h"
#include "util.h"

namespace vg {
namespace modutil {

const long long RED = 0xE74C3C, GREEN = 0x2EE59D, BLUE = 0x5EA2FF, AMBER = 0xFFC83D, PURPLE = 0x8C3CFF;

/// a Discord card; fields without a value are left out (Discord refuses empty ones)
inline Json embed(const std::string& title, long long colour,
                  const std::vector<std::pair<std::string, std::string>>& fields,
                  const std::string& desc = "") {
    Json f = Json::array();
    for (auto& kv : fields)
        if (!trim(kv.second).empty())
            f.push(jobj(
                {{"name", kv.first}, {"value", clip(kv.second, 1000)}, {"inline", kv.second.size() < 60}}));
    Json e = jobj({{"title", clip(title, 250)},
                   {"color", colour},
                   {"timestamp", isoUtc()},
                   {"fields", f},
                   {"footer", jobj({{"text", "Vanguard"}})}});
    if (!desc.empty())
        e["description"] = clip(desc, 3900);
    return e;
}

inline Json noPings() {
    return jobj({{"parse", Json::array()}});
}

inline Json btn(const std::string& id, const std::string& label, int style) {
    return jobj({{"type", 2}, {"style", style}, {"label", clip(label, 76)}, {"custom_id", id}});
}

inline Json row(const std::vector<Json>& b) {
    Json c = Json::array();
    for (auto& x : b)
        c.push(x);
    return jobj({{"type", 1}, {"components", c}});
}

inline std::string userTag(const Json& u) {
    return "<@" + u["id"].text() + "> " + u["username"].asStr() + " (`" + u["id"].text() + "`)";
}

inline std::string messageLink(const std::string& gid, const std::string& cid, const std::string& mid) {
    return "https://discord.com/channels/" + gid + "/" + cid + "/" + mid;
}

/// "A, b\nC" -> {"a", "b", "c"}
inline std::vector<std::string> words(const std::string& t) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : t + ",") {
        if (c == ',' || c == '\n') {
            std::string w = lower(trim(cur));
            if (!w.empty())
                out.push_back(w);
            cur.clear();
        } else
            cur += c;
    }
    return out;
}

inline bool hasRole(const Json& member, const std::string& rid) {
    for (const Json& r : member["roles"].arr())
        if (r.text() == rid)
            return true;
    return false;
}

// namespace modutil
}  // namespace modutil

// namespace vg
}  // namespace vg
