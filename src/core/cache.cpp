#include "cache.h"
#include <algorithm>
#include <tuple>
#include <limits>
#include "perms.h"
#include "util.h"

namespace vg {

static GuildCache makeGuild(const Json& d) {
    GuildCache g;
    g.id = d["id"].text();
    g.name = d["name"].asStr();
    g.ownerId = d["owner_id"].text();
    g.icon = d["icon"].asStr();
    g.memberCount = d["member_count"].asInt();
    if (g.memberCount == 0)
        g.memberCount = (long long)d["members"].size();
    for (const auto& r : d["roles"].arr())
        g.roles[r["id"].text()] = r;
    for (const auto& c : d["channels"].arr())
        g.channels[c["id"].text()] = c;
    for (const auto& t : d["threads"].arr())
        g.channels[t["id"].text()] = t;
    for (const auto& m : d["members"].arr())
        if (m["user"].isObj())
            g.members[m["user"]["id"].text()] = m;
    g.voiceKnown = d["voice_states"].isArr();
    for (const auto& v : d["voice_states"].arr())
        if (!v["channel_id"].text().empty())
            g.voice[v["user_id"].text()] = v["channel_id"].text();
    return g;
}

void Cache::clear() {
    std::lock_guard<std::mutex> l(mu_);
    guilds_.clear();
}

std::string Cache::apply(const std::string& t, const Json& d) {
    std::lock_guard<std::mutex> l(mu_);
    auto G = [&](const std::string& id) -> GuildCache* {
        auto it = guilds_.find(id);
        return it == guilds_.end() ? nullptr : &it->second;
    };
    if (t == "READY") {
        if (d["user"].isObj())
            me_ = d["user"];
        if (d["application"].isObj())
            appId_ = d["application"]["id"].text();
        return "";
    }
    if (t == "GUILD_CREATE") {
        GuildCache g = makeGuild(d);
        // a server read over REST doesn't say who is in voice
        if (auto* old = G(g.id))
            if (!g.voiceKnown) {
                g.voice = old->voice;
                g.voiceKnown = old->voiceKnown;
            }
        guilds_[g.id] = g;
        return d["id"].text();
    }
    if (t == "GUILD_MEMBERS_CHUNK") {
        std::string id = d["guild_id"].text();
        if (auto* g = G(id))
            for (const auto& m : d["members"].arr())
                if (m["user"].isObj())
                    g->members[m["user"]["id"].text()] = m;
        return id;
    }
    if (t == "GUILD_DELETE") {
        std::string id = d["id"].text();
        if (!d["unavailable"].asBool())
            guilds_.erase(id);
        else if (auto* g = G(id))
            g->unavailable = true;
        return id;
    }
    if (t == "GUILD_UPDATE") {
        std::string id = d["id"].text();
        if (auto* g = G(id)) {
            g->name = d["name"].asStr();
            if (!d["owner_id"].isNull())
                g->ownerId = d["owner_id"].text();
            if (d["icon"].isStr())
                g->icon = d["icon"].asStr();
            if (d["roles"].isArr()) {
                g->roles.clear();
                for (const auto& r : d["roles"].arr())
                    g->roles[r["id"].text()] = r;
            }
        }
        return id;
    }
    if (t == "CHANNEL_CREATE" || t == "CHANNEL_UPDATE" || t == "THREAD_CREATE") {
        if (auto* g = G(d["guild_id"].text()))
            g->channels[d["id"].text()] = d;
        return d["guild_id"].text();
    }
    if (t == "CHANNEL_DELETE" || t == "THREAD_DELETE") {
        if (auto* g = G(d["guild_id"].text()))
            g->channels.erase(d["id"].text());
        return d["guild_id"].text();
    }
    if (t == "GUILD_ROLE_CREATE" || t == "GUILD_ROLE_UPDATE") {
        if (auto* g = G(d["guild_id"].text()))
            if (d["role"].isObj())
                g->roles[d["role"]["id"].text()] = d["role"];
        return d["guild_id"].text();
    }
    if (t == "GUILD_ROLE_DELETE") {
        if (auto* g = G(d["guild_id"].text())) {
            std::string rid = d["role_id"].text();
            g->roles.erase(rid);
            for (auto& kv : g->members) {
                Json nr = Json::array();
                for (const auto& r : kv.second["roles"].arr())
                    if (r.text() != rid)
                        nr.push(r);
                kv.second["roles"] = nr;
            }
        }
        return d["guild_id"].text();
    }
    if (t == "GUILD_MEMBER_ADD") {
        if (auto* g = G(d["guild_id"].text()))
            if (d["user"].isObj()) {
                g->members[d["user"]["id"].text()] = d;
                g->memberCount++;
            }
        return d["guild_id"].text();
    }
    if (t == "GUILD_MEMBER_UPDATE") {
        if (auto* g = G(d["guild_id"].text()))
            if (d["user"].isObj()) {
                Json& m = g->members[d["user"]["id"].text()];
                if (!m.isObj())
                    m = Json::object();
                for (const auto& k : d.keys())
                    m[k] = d[k];
            }
        return d["guild_id"].text();
    }
    if (t == "GUILD_MEMBER_REMOVE") {
        if (auto* g = G(d["guild_id"].text()))
            if (d["user"].isObj()) {
                g->members.erase(d["user"]["id"].text());
                g->voice.erase(d["user"]["id"].text());
                g->memberCount = std::max(0LL, g->memberCount - 1);
            }
        return d["guild_id"].text();
    }
    if (t == "VOICE_STATE_UPDATE") {
        if (auto* g = G(d["guild_id"].text())) {
            std::string uid = d["user_id"].text(), cid = d["channel_id"].text();
            if (cid.empty())
                g->voice.erase(uid);
            else
                g->voice[uid] = cid;
            // people the bot hasn't met yet
            if (d["member"]["user"].isObj() && !g->members.count(uid))
                g->members[uid] = d["member"];
        }
        return d["guild_id"].text();
    }
    return "";
}

std::string Cache::voiceChannel(const std::string& gid, const std::string& uid) const {
    std::lock_guard<std::mutex> l(mu_);
    auto g = guilds_.find(gid);
    if (g == guilds_.end())
        return "";
    auto v = g->second.voice.find(uid);
    return v == g->second.voice.end() ? "" : v->second;
}

bool Cache::knowsVoice(const std::string& gid) const {
    std::lock_guard<std::mutex> l(mu_);
    auto g = guilds_.find(gid);
    return g != guilds_.end() && g->second.voiceKnown;
}

std::vector<std::string> Cache::inVoice(const std::string& gid, const std::string& cid) const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<std::string> out;
    auto g = guilds_.find(gid);
    if (g != guilds_.end())
        for (const auto& kv : g->second.voice)
            if (kv.second == cid)
                out.push_back(kv.first);
    return out;
}

bool Cache::hasGuild(const std::string& gid) const {
    std::lock_guard<std::mutex> l(mu_);
    return guilds_.count(gid) > 0;
}

bool Cache::guild(const std::string& gid, GuildCache& out) const {
    std::lock_guard<std::mutex> l(mu_);
    auto it = guilds_.find(gid);
    if (it == guilds_.end())
        return false;
    out = it->second;
    return true;
}

std::vector<std::string> Cache::guildIds() const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<std::string> v;
    for (auto& kv : guilds_)
        v.push_back(kv.first);
    return v;
}

size_t Cache::guildCount() const {
    std::lock_guard<std::mutex> l(mu_);
    return guilds_.size();
}

bool Cache::guildBasics(const std::string& gid, std::string& name, std::string& owner, long long& members,
                        size_t& channels, size_t& roles) const {
    std::lock_guard<std::mutex> l(mu_);
    auto it = guilds_.find(gid);
    if (it == guilds_.end())
        return false;
    name = it->second.name;
    owner = it->second.ownerId;
    members = it->second.memberCount;
    channels = it->second.channels.size();
    roles = it->second.roles.size();
    return true;
}

std::string Cache::guildName(const std::string& gid) const {
    std::lock_guard<std::mutex> l(mu_);
    auto it = guilds_.find(gid);
    return it == guilds_.end() ? "" : it->second.name;
}

std::string Cache::ownerId(const std::string& gid) const {
    std::lock_guard<std::mutex> l(mu_);
    auto it = guilds_.find(gid);
    return it == guilds_.end() ? "" : it->second.ownerId;
}

Json Cache::member(const std::string& gid, const std::string& uid) const {
    std::lock_guard<std::mutex> l(mu_);
    auto it = guilds_.find(gid);
    if (it == guilds_.end())
        return Json();
    auto m = it->second.members.find(uid);
    return m == it->second.members.end() ? Json() : m->second;
}

void Cache::putMember(const std::string& gid, const Json& m) {
    std::lock_guard<std::mutex> l(mu_);
    auto it = guilds_.find(gid);
    if (it != guilds_.end() && m["user"].isObj())
        it->second.members[m["user"]["id"].text()] = m;
}

void Cache::dropMember(const std::string& gid, const std::string& uid) {
    std::lock_guard<std::mutex> l(mu_);
    auto it = guilds_.find(gid);
    if (it != guilds_.end())
        it->second.members.erase(uid);
}

void Cache::patchMember(const std::string& gid, const std::string& uid, const std::string& key,
                        const Json& value) {
    std::lock_guard<std::mutex> l(mu_);
    auto it = guilds_.find(gid);
    if (it == guilds_.end())
        return;
    auto m = it->second.members.find(uid);
    if (m != it->second.members.end())
        m->second[key] = value;
}

void Cache::setMemberRoles(const std::string& gid, const std::string& uid, const Json& roles) {
    patchMember(gid, uid, "roles", roles);
}

Json Cache::channel(const std::string& gid, const std::string& cid) const {
    std::lock_guard<std::mutex> l(mu_);
    auto it = guilds_.find(gid);
    if (it == guilds_.end())
        return Json();
    auto c = it->second.channels.find(cid);
    return c == it->second.channels.end() ? Json() : c->second;
}

void Cache::putChannel(const std::string& gid, const Json& c) {
    std::lock_guard<std::mutex> l(mu_);
    auto it = guilds_.find(gid);
    if (it != guilds_.end())
        it->second.channels[c["id"].text()] = c;
}

void Cache::patchChannel(const std::string& gid, const std::string& cid, const std::string& key,
                         const Json& value) {
    std::lock_guard<std::mutex> l(mu_);
    auto it = guilds_.find(gid);
    if (it == guilds_.end())
        return;
    auto c = it->second.channels.find(cid);
    if (c != it->second.channels.end())
        c->second[key] = value;
}

Json Cache::role(const std::string& gid, const std::string& rid) const {
    std::lock_guard<std::mutex> l(mu_);
    auto it = guilds_.find(gid);
    if (it == guilds_.end())
        return Json();
    auto r = it->second.roles.find(rid);
    return r == it->second.roles.end() ? Json() : r->second;
}

std::vector<Json> Cache::roles(const std::string& gid) const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<Json> v;
    auto it = guilds_.find(gid);
    if (it != guilds_.end())
        for (auto& kv : it->second.roles)
            v.push_back(kv.second);
    return v;
}

std::vector<Json> Cache::channels(const std::string& gid) const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<Json> v;
    auto it = guilds_.find(gid);
    if (it != guilds_.end())
        for (auto& kv : it->second.channels)
            v.push_back(kv.second);
    return v;
}

std::vector<Json> Cache::members(const std::string& gid) const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<Json> v;
    auto it = guilds_.find(gid);
    if (it != guilds_.end())
        for (auto& kv : it->second.members)
            v.push_back(kv.second);
    return v;
}

Json Cache::holders(const std::string& gid, const std::string& rid) const {
    std::lock_guard<std::mutex> l(mu_);
    Json out = Json::array();
    auto it = guilds_.find(gid);
    if (it == guilds_.end())
        return out;
    for (auto& kv : it->second.members)
        for (const auto& r : kv.second["roles"].arr())
            if (r.text() == rid)
                out.push(kv.first);
    return out;
}

std::vector<Json> Cache::textChannels(const std::string& gid) const {
    std::vector<Json> v;
    for (auto& c : channels(gid)) {
        long long t = c["type"].asInt();
        if (t == 0 || t == 5)
            v.push_back(c);
    }
    // the order people see in Discord: channels without a category first, then category by category
    std::map<std::string, long long> cat;
    for (auto& c : channels(gid))
        if (c["type"].asInt() == 4)
            cat[c["id"].text()] = c["position"].asInt();
    auto place = [&](const Json& c) {
        auto it = cat.find(c["parent_id"].text());
        return std::make_tuple(it == cat.end() ? -1LL : it->second, it == cat.end() ? "" : it->first,
                               c["position"].asInt());
    };
    std::stable_sort(v.begin(), v.end(), [&](const Json& a, const Json& b) { return place(a) < place(b); });
    return v;
}

Json Cache::findRole(const std::string& gid, const std::string& query) const {
    std::string q = trim(query);
    if (q.empty())
        return Json();
    std::string id;
    // first run of >= minLen digits
    auto digitsIn = [&](const std::string& s, size_t minLen) -> std::string {
        size_t i = 0;
        while (i < s.size()) {
            if (s[i] >= '0' && s[i] <= '9') {
                size_t j = i;
                while (j < s.size() && s[j] >= '0' && s[j] <= '9')
                    j++;
                if (j - i >= minLen && j - i <= 21)
                    return s.substr(i, j - i);
                i = j;
            } else
                i++;
        }
        return "";
    };
    if (q.size() > 3 && q.compare(0, 3, "<@&") == 0 && q.back() == '>')
        id = q.substr(3, q.size() - 4);
    else if (allDigits(q) && q.size() <= 21)
        id = q;
    else
        id = digitsIn(q, 15);
    if (!id.empty()) {
        Json r = role(gid, id);
        if (r.isObj())
            return r;
    }
    std::string n = lower(q[0] == '@' ? q.substr(1) : q);
    for (auto& r : roles(gid))
        if (lower(r["name"].asStr()) == n)
            return r;
    return Json();
}

uint64_t Cache::permsLocked(const GuildCache& g, const Json& member, const Json* channel) const {
    if (!member.isObj())
        return 0;
    std::string uid = member["user"]["id"].text();
    if (!uid.empty() && uid == g.ownerId)
        return kAllPerms;
    uint64_t bits = 0;
    auto ev = g.roles.find(g.id);
    if (ev != g.roles.end())
        bits = permBits(ev->second["permissions"]);
    for (const auto& rid : member["roles"].arr()) {
        auto r = g.roles.find(rid.text());
        if (r != g.roles.end())
            bits |= permBits(r->second["permissions"]);
    }
    if (bits & P::ADMINISTRATOR)
        return kAllPerms;
    if (channel && (*channel)["permission_overwrites"].isArr()) {
        const auto& ow = (*channel)["permission_overwrites"].arr();
        auto hasRole = [&](const std::string& id) {
            for (const auto& r : member["roles"].arr())
                if (r.text() == id)
                    return true;
            return false;
        };
        for (const auto& o : ow)
            if (o["id"].text() == g.id) {
                bits = (bits & ~permBits(o["deny"])) | permBits(o["allow"]);
                break;
            }
        uint64_t deny = 0, allow = 0;
        for (const auto& o : ow)
            if (o["type"].asInt() == 0 && o["id"].text() != g.id && hasRole(o["id"].text())) {
                deny |= permBits(o["deny"]);
                allow |= permBits(o["allow"]);
            }
        bits = (bits & ~deny) | allow;
        for (const auto& o : ow)
            if (o["type"].asInt() == 1 && o["id"].text() == uid) {
                bits = (bits & ~permBits(o["deny"])) | permBits(o["allow"]);
                break;
            }
    }
    return bits;
}

uint64_t Cache::perms(const std::string& gid, const Json& member, const std::string& channelId) const {
    std::lock_guard<std::mutex> l(mu_);
    auto it = guilds_.find(gid);
    if (it == guilds_.end())
        return 0;
    const Json* ch = nullptr;
    if (!channelId.empty()) {
        auto c = it->second.channels.find(channelId);
        if (c != it->second.channels.end())
            ch = &c->second;
    }
    return permsLocked(it->second, member, ch);
}

double Cache::top(const std::string& gid, const Json& member) const {
    std::lock_guard<std::mutex> l(mu_);
    auto it = guilds_.find(gid);
    if (it == guilds_.end() || !member.isObj())
        return 0;
    if (member["user"]["id"].text() == it->second.ownerId && !it->second.ownerId.empty())
        return std::numeric_limits<double>::infinity();
    double top = 0;
    for (const auto& rid : member["roles"].arr()) {
        auto r = it->second.roles.find(rid.text());
        if (r != it->second.roles.end())
            top = std::max(top, r->second["position"].asNum());
    }
    return top;
}

Json Cache::me() const {
    std::lock_guard<std::mutex> l(mu_);
    return me_;
}

void Cache::setMe(const Json& m) {
    std::lock_guard<std::mutex> l(mu_);
    me_ = m;
}

std::string Cache::appId() const {
    std::lock_guard<std::mutex> l(mu_);
    return appId_;
}

void Cache::setAppId(const std::string& id) {
    std::lock_guard<std::mutex> l(mu_);
    appId_ = id;
}

std::vector<Json> Cache::guildSummaries() const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<Json> out;
    for (const auto& kv : guilds_) {
        const GuildCache& g = kv.second;
        out.push_back(jobj({{"id", g.id},
                            {"name", g.name},
                            {"members", g.memberCount},
                            {"channels", (long long)g.channels.size()},
                            {"roles", (long long)g.roles.size()},
                            {"icon", g.icon},
                            {"unavailable", g.unavailable}}));
    }
    std::sort(out.begin(), out.end(), [](const Json& a, const Json& b) {
        return lower(a["name"].asStr()) < lower(b["name"].asStr());
    });
    return out;
}

}  // namespace vg
