#include "restore.h"
#include <algorithm>

namespace vg {

const char* const kResultNames[] = {"added", "already", "would_add", "no_login", "login_expired",
                                    "bot",   "banned",  "blocked",   "full",     "failed"};
const size_t kResultCount = sizeof(kResultNames) / sizeof(kResultNames[0]);

std::string channelTypeName(long long t) {
    switch (t) {
        case 0:
            return "Text";
        case 2:
            return "Voice";
        case 4:
            return "Category";
        case 5:
            return "Announcement";
        case 13:
            return "Stage";
        case 15:
            return "Forum";
        case 16:
            return "Media";
        default:
            return std::to_string(t);
    }
}

static bool textLike(long long t) {
    return t == 0 || t == 5 || t == 15 || t == 16;
}

static bool voiceLike(long long t) {
    return t == 2 || t == 13;
}

// when the target server isn't a Community server
static bool fallbackType(long long t, long long& to) {
    switch (t) {
        case 5:
            to = 0;
            return true;
        case 13:
            to = 2;
            return true;
        case 15:
            to = 0;
            return true;
        case 16:
            to = 0;
            return true;
        default:
            return false;
    }
}

static void doProgress(const ProgressFn& p, long long d, long long t, const std::string& s) {
    if (p)
        p(d, t, s);
}

static void doLog(const LogFn& l, const char* lv, const std::string& s) {
    if (l)
        l(lv, s);
}

static bool isCancelled(Api& api) {
    return api.cancel && api.cancel->isSet();
}

// Snapshots
Json takeSnapshot(Api& api, const std::string& gid, const ProgressFn& progress, const LogFn& log) {
    Json g = api.guild(gid);
    auto chans = api.channels(gid);
    auto roles = api.roles(gid);
    Json snap = Json::object();
    snap["version"] = 1;
    snap["taken_at"] = nowSec();
    Json gj = Json::object();
    gj["id"] = g["id"].text();
    gj["name"] = g["name"].asStr();
    gj["member_count"] = g["approximate_member_count"].asInt();
    snap["guild"] = gj;
    std::vector<Json> chv;
    for (const auto& c : chans) {
        Json o = Json::object();
        o["id"] = c["id"].text();
        o["name"] = c["name"].asStr();
        o["type"] = c["type"].asInt(0);
        o["parent_id"] = c["parent_id"].isNull() ? Json() : Json(c["parent_id"].text());
        o["position"] = c["position"].asInt(0);
        o["topic"] = c["topic"].isStr() ? c["topic"] : Json();
        o["nsfw"] = c["nsfw"].asBool();
        o["bitrate"] = c["bitrate"].isNumber() ? c["bitrate"] : Json();
        o["user_limit"] = c["user_limit"].isNumber() ? c["user_limit"] : Json();
        o["rate_limit_per_user"] = c["rate_limit_per_user"].asInt(0);
        chv.push_back(o);
    }
    std::stable_sort(chv.begin(), chv.end(), [](const Json& a, const Json& b) {
        bool ac = a["type"].asInt() != 4, bc = b["type"].asInt() != 4;
        if (ac != bc)
            return !ac;
        return a["position"].asInt() < b["position"].asInt();
    });
    Json chj = Json::array();
    for (auto& c : chv)
        chj.push(c);
    snap["channels"] = chj;
    Json rj = Json::array();
    for (const auto& r : roles) {
        Json o = Json::object();
        o["id"] = r["id"].text();
        o["name"] = r["name"].asStr();
        o["color"] = r["color"].asInt(0);
        o["hoist"] = r["hoist"].asBool();
        o["mentionable"] = r["mentionable"].asBool();
        o["permissions"] = r["permissions"].isNull() ? std::string("0") : r["permissions"].text();
        o["position"] = r["position"].asInt(0);
        o["managed"] = r["managed"].asBool();
        rj.push(o);
    }
    snap["roles"] = rj;
    Json mj = Json::array();
    snap["members_error"] = "";
    try {
        auto raw = api.members(gid, [&](size_t n) {
            doProgress(progress, (long long)n, 0, "Reading members... " + std::to_string(n));
        });
        for (const auto& m : raw) {
            const Json& u = m["user"];
            Json o = Json::object();
            o["id"] = u["id"].text();
            o["username"] = u["username"].asStr();
            o["global_name"] = u["global_name"].isStr() ? u["global_name"] : Json();
            o["nick"] = m["nick"].isStr() ? m["nick"] : Json();
            Json rl = Json::array();
            for (const auto& r : m["roles"].arr())
                rl.push(r.text());
            o["roles"] = rl;
            o["joined_at"] = m["joined_at"].isStr() ? m["joined_at"] : Json();
            o["bot"] = u["bot"].asBool();
            mj.push(o);
        }
    } catch (const ApiError& e) {
        snap["members_error"] = std::string(e.what());
        doLog(log, "warn",
              std::string("Couldn't read the member list: ") + e.what() +
                  "  (Switch on 'Server Members Intent' for your bot in the Discord Developer Portal.)");
        mj = Json::array();
    }
    snap["members"] = mj;
    return snap;
}

std::string snapshotDir(const std::string& base) {
    std::string d = pathJoin(base, "snapshots");
    makeDirs(d);
    return d;
}

std::string saveSnapshot(const std::string& base, const Json& snap) {
    std::string name = safeName(snap["guild"]["name"].asStr());
    if (name.empty())
        name = "server";
    if (name.size() > 60)
        name = name.substr(0, 60);
    std::string file = pathJoin(snapshotDir(base), snap["guild"]["id"].text() + "_" + name + "_" +
                                                       stampOf(snap["taken_at"].asNum()) + ".json");
    if (!atomicWrite(file, snap.dump()))
        throw UserError("Could not save the snapshot to " + file);
    return file;
}

Json loadSnapshot(const std::string& file) {
    std::string text;
    if (!readFile(file, text))
        throw UserError("Could not read " + file);
    std::string err;
    Json s = Json::parse(text, &err);
    if (!err.empty() || !s.isObj() || !s["guild"].isObj() || !s["channels"].isArr())
        throw UserError("That isn't a Vanguard snapshot file.");
    if (!s["members"].isArr())
        s["members"] = Json::array();
    if (!s["roles"].isArr())
        s["roles"] = Json::array();
    if (!s["members_error"].isStr())
        s["members_error"] = "";
    return s;
}

std::vector<SnapInfo> listSnapshots(const std::string& base) {
    std::vector<SnapInfo> out;
    std::string dir = pathJoin(base, "snapshots");
    for (const auto& n : listFiles(dir)) {
        if (!endsWith(n, ".json"))
            continue;
        std::string p = pathJoin(dir, n);
        try {
            Json s = loadSnapshot(p);
            SnapInfo i;
            i.path = p;
            i.file = n;
            i.name = s["guild"]["name"].asStr();
            if (i.name.empty())
                i.name = "?";
            i.id = s["guild"]["id"].text();
            i.when = s["taken_at"].asNum();
            i.members = s["members"].size();
            i.channels = s["channels"].size();
            out.push_back(i);
        } catch (const UserError&) {
        }
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const SnapInfo& a, const SnapInfo& b) { return a.when > b.when; });
    return out;
}

// Copy roles
RoleReport copyRoles(Api& api, const Json& snap, const std::string& targetGid, const ProgressFn& progress,
                     const LogFn& log, bool dryRun) {
    std::set<std::string> existing;
    for (const auto& r : api.roles(targetGid))
        existing.insert(lower(r["name"].asStr()));
    std::vector<Json> all = snap["roles"].arr(), todo;
    std::stable_sort(all.begin(), all.end(), [](const Json& a, const Json& b) {
        return a["position"].asInt() < b["position"].asInt();
    });
    std::string gid = snap["guild"]["id"].text();
    for (const auto& r : all) {
        std::string nm = lower(r["name"].asStr());
        if (r["managed"].asBool() || r["id"].text() == gid || nm == "@everyone" || existing.count(nm))
            continue;
        todo.push_back(r);
    }
    RoleReport rep;
    rep.skipped = (long long)all.size() - (long long)todo.size();
    for (size_t i = 0; i < todo.size(); i++) {
        const Json& r = todo[i];
        std::string name = r["name"].asStr();
        try {
            doProgress(progress, (long long)i, (long long)todo.size(), name);
            if (!dryRun) {
                Json p = Json::object();
                p["name"] = name;
                p["color"] = r["color"].asInt();
                p["hoist"] = r["hoist"].asBool();
                p["mentionable"] = r["mentionable"].asBool();
                p["permissions"] = r["permissions"].text("0");
                api.createRole(targetGid, p);
                api.wait(0.4);
            }
            rep.created.push_back(name);
            doLog(log, "ok", std::string(dryRun ? "Would create role " : "Created role ") + name);
        } catch (const Cancelled&) {
            rep.cancelled = true;
            break;
        } catch (const ApiError& e) {
            rep.failed.push_back({name, e.what()});
            doLog(log, "error", "Role " + name + ": " + e.what());
            if ((e.status == 401 || e.status == 403) && (e.code == 0 || e.code == 50001 || e.code == 50013)) {
                doLog(log, "error", "Stopping: the bot can't manage roles there.");
                break;
            }
        }
    }
    doProgress(progress, (long long)todo.size(), (long long)todo.size(), "done");
    return rep;
}

// Copy channels
static std::string ckey(long long type, const std::string& name, const std::string& parent) {
    return std::to_string(type) + "|" + lower(name) + "|" + lower(parent);
}

ChannelReport copyChannels(Api& api, const Json& snap, const std::string& targetGid,
                           const std::set<std::string>& include, const ProgressFn& progress, const LogFn& log,
                           bool dryRun) {
    std::map<std::string, const Json*> src;
    for (const auto& c : snap["channels"].arr())
        src[c["id"].text()] = &c;
    // a ticked channel needs its category
    std::set<std::string> need = include;
    for (const auto& cid : include) {
        auto it = src.find(cid);
        if (it == src.end())
            continue;
        const Json& pj = (*it->second)["parent_id"];
        if (pj.isNull())
            continue;
        std::string p = pj.text();
        auto pit = src.find(p);
        if (pit != src.end() && !need.count(p)) {
            need.insert(p);
            doLog(log, "info",
                  "Category '" + (*pit->second)["name"].asStr() +
                      "' will be created too (its channels need it).");
        }
    }
    std::vector<const Json*> cats, rest;
    size_t chosen = 0;
    for (const auto& c : snap["channels"].arr()) {
        if (!need.count(c["id"].text()))
            continue;
        chosen++;
        (c["type"].asInt() == 4 ? cats : rest).push_back(&c);
    }
    auto byPos = [](const Json* a, const Json* b) {
        return (*a)["position"].asInt() < (*b)["position"].asInt();
    };
    std::stable_sort(cats.begin(), cats.end(), byPos);
    auto parentPos = [&](const Json* c) -> long long {
        const Json& p = (*c)["parent_id"];
        if (p.isNull())
            return -1;
        auto it = src.find(p.text());
        return it == src.end() ? -1 : (*it->second)["position"].asInt();
    };
    std::stable_sort(rest.begin(), rest.end(), [&](const Json* a, const Json* b) {
        long long pa = parentPos(a), pb = parentPos(b);
        if (pa != pb)
            return pa < pb;
        return byPos(a, b);
    });

    auto existing = api.channels(targetGid);
    std::map<std::string, const Json*> exById;
    for (const auto& c : existing)
        exById[c["id"].text()] = &c;
    std::map<std::string, std::string> exKeys;
    for (const auto& c : existing) {
        std::string pn;
        if (!c["parent_id"].isNull()) {
            auto it = exById.find(c["parent_id"].text());
            if (it != exById.end())
                pn = (*it->second)["name"].asStr();
        }
        exKeys[ckey(c["type"].asInt(), c["name"].asStr(), pn)] = c["id"].text();
    }
    // source category id -> target category id
    std::map<std::string, std::string> catMap;
    ChannelReport rep;
    rep.total = chosen;
    long long done = 0;

    auto make = [&](const Json& c, const std::string& parentTarget) -> Json {
        long long type = c["type"].asInt();
        Json p = Json::object();
        p["name"] = c["name"].asStr();
        p["type"] = type;
        if (!parentTarget.empty())
            p["parent_id"] = parentTarget;
        if (textLike(type)) {
            if (c["topic"].isStr() && !c["topic"].asStr().empty())
                p["topic"] = clip(c["topic"].asStr(), 1024);
            p["nsfw"] = c["nsfw"].asBool();
            if ((type == 0 || type == 15) && c["rate_limit_per_user"].asInt() > 0)
                p["rate_limit_per_user"] = c["rate_limit_per_user"].asInt();
        }
        if (voiceLike(type)) {
            if (c["bitrate"].asInt() > 0)
                p["bitrate"] = std::max(8000LL, std::min(c["bitrate"].asInt(), 96000LL));
            if (c["user_limit"].asInt() > 0)
                p["user_limit"] = c["user_limit"].asInt();
        }
        try {
            return api.createChannel(targetGid, p);
        } catch (const ApiError& e) {
            long long to;
            // not a Community server: use the plain type
            if (e.status == 400 && fallbackType(type, to)) {
                p["type"] = to;
                p.erase("rate_limit_per_user");
                doLog(log, "warn",
                      "'" + c["name"].asStr() + "' became a " + channelTypeName(to) +
                          " channel (the active server isn't a Community server).");
                return api.createChannel(targetGid, p);
            }
            throw;
        }
    };

    std::vector<const Json*> order = cats;
    order.insert(order.end(), rest.begin(), rest.end());
    for (const Json* cp : order) {
        const Json& c = *cp;
        if (isCancelled(api)) {
            rep.cancelled = true;
            break;
        }
        long long type = c["type"].asInt();
        std::string name = c["name"].asStr(), cid = c["id"].text();
        std::string parentSrcId = c["parent_id"].isNull() ? "" : c["parent_id"].text();
        auto pit = parentSrcId.empty() ? src.end() : src.find(parentSrcId);
        std::string parentTarget;
        if (!parentSrcId.empty() && catMap.count(parentSrcId))
            parentTarget = catMap[parentSrcId];
        std::string key =
            ckey(type, name, (pit != src.end() && type != 4) ? (*pit->second)["name"].asStr() : "");
        doProgress(progress, done, (long long)chosen, name);
        try {
            if (exKeys.count(key)) {
                if (type == 4)
                    catMap[cid] = exKeys[key];
                rep.existing.push_back(name);
                doLog(log, "info", "Already there: " + name);
            } else if (dryRun) {
                if (type == 4)
                    catMap[cid] = "dry-" + cid;
                rep.created.push_back(name);
                doLog(log, "ok", "Would create " + channelTypeName(type) + " channel " + name);
            } else {
                Json nw = make(c, parentTarget);
                if (type == 4)
                    catMap[cid] = nw["id"].text();
                rep.created.push_back(name);
                doLog(log, "ok", "Created " + channelTypeName(type) + " channel " + name);
                api.wait(0.5);
            }
        } catch (const Cancelled&) {
            rep.cancelled = true;
            break;
        } catch (const ApiError& e) {
            rep.failed.push_back({name, e.what()});
            doLog(log, "error", name + ": " + e.what());
            if (e.status == 401 || e.status == 403) {
                doLog(
                    log, "error",
                    "Stopping: the bot isn't allowed to create channels in the active server (give it 'Manage Channels').");
                break;
            }
        }
        done++;
    }
    doProgress(progress, done, (long long)chosen, "done");
    return rep;
}

// Pull members
PullReport pullMembers(Api& api, TokenStore& store, const std::string& clientId,
                       const std::string& clientSecret, const Json& snap, const std::string& targetGid,
                       const std::vector<std::string>& ids, const PullOptions& opt,
                       const ProgressFn& progress, const LogFn& log, bool dryRun) {
    std::map<std::string, const Json*> members;
    for (const auto& m : snap["members"].arr())
        members[m["id"].text()] = &m;
    // source role id -> name
    std::map<std::string, std::string> roleName;
    for (const auto& r : snap["roles"].arr())
        roleName[r["id"].text()] = r["name"].asStr();
    // lower name -> target role id
    std::map<std::string, std::string> targetRoles;
    if (opt.copyRoles && snap["roles"].size() > 0 && !dryRun) {
        try {
            for (const auto& r : api.roles(targetGid))
                if (!r["managed"].asBool() && r["id"].text() != targetGid)
                    targetRoles[lower(r["name"].asStr())] = r["id"].text();
        } catch (const ApiError& e) {
            doLog(log, "warn",
                  std::string("Couldn't read the active server's roles, so roles won't be copied: ") +
                      e.what());
        }
    }
    PullReport rep;
    rep.total = ids.size();
    for (size_t i = 0; i < kResultCount; i++)
        rep.counts[kResultNames[i]] = 0;
    bool warnedRoles = false;
    auto record = [&](const std::string& uid, const std::string& name, const std::string& result,
                      const std::string& detail = "") {
        rep.counts[result]++;
        rep.results.push_back({uid, name, result, detail});
    };
    static const Json kEmpty = Json::object();

    for (size_t n = 0; n < ids.size(); n++) {
        const std::string& uid = ids[n];
        auto mit = members.find(uid);
        const Json& m = mit == members.end() ? kEmpty : *mit->second;
        std::string name = m["nick"].asStr();
        if (name.empty())
            name = m["global_name"].asStr();
        if (name.empty())
            name = m["username"].asStr();
        if (name.empty()) {
            Login l;
            if (store.get(uid, l))
                name = l.username;
        }
        if (name.empty())
            name = uid;
        doProgress(progress, (long long)n, (long long)ids.size(), name);
        if (isCancelled(api)) {
            rep.cancelled = true;
            break;
        }
        if (m["bot"].asBool()) {
            record(uid, name, "bot", "bots can't be pulled");
            continue;
        }
        if (!store.usable(uid)) {
            record(uid, name, "no_login", "has not verified yet");
            continue;
        }
        std::string token;
        try {
            token = freshToken(api, store, clientId, clientSecret, uid);
        } catch (const Cancelled&) {
            rep.cancelled = true;
            break;
        } catch (const ApiError&) {
            record(uid, name, "login_expired", "must verify again");
            continue;
        }
        if (dryRun) {
            record(uid, name, "would_add");
            continue;
        }
        std::vector<std::string> roles;
        if (!targetRoles.empty()) {
            for (const auto& r : m["roles"].arr()) {
                auto rn = roleName.find(r.text());
                if (rn == roleName.end())
                    continue;
                auto tr = targetRoles.find(lower(rn->second));
                if (tr != targetRoles.end())
                    roles.push_back(tr->second);
            }
        }
        std::string nick = opt.copyNicknames ? m["nick"].asStr() : "";
        try {
            int tries = 0;
            bool added = false;
            for (;;) {
                tries++;
                try {
                    std::string res = api.addMember(targetGid, uid, token, nick, roles);
                    record(uid, name, res);
                    doLog(log, "ok",
                          std::string(res == "added" ? "Added" : "Already in the server") + ": " + name);
                    added = res == "added";
                    break;
                } catch (const ApiError& e) {
                    // the member's token went stale: refresh once (a plain 401 means
                    if (e.code == 50025) {
                        // the BOT token is wrong)
                        if (tries > 2) {
                            record(uid, name, "login_expired", "must verify again");
                            store.markInvalid(uid);
                            break;
                        }
                        try {
                            token = freshToken(api, store, clientId, clientSecret, uid, true);
                            continue;
                        } catch (const ApiError&) {
                            store.markInvalid(uid);
                            record(uid, name, "login_expired", "must verify again");
                            break;
                        }
                    }
                    // can't set roles/nickname: add plainly
                    if (e.code == 50013 && (!roles.empty() || !nick.empty()) && tries < 3) {
                        if (!warnedRoles) {
                            doLog(
                                log, "warn",
                                "The bot can't set roles/nicknames there - adding members without them. (Needs 'Manage Roles' / 'Manage Nicknames', with the bot's role above the others.)");
                            warnedRoles = true;
                        }
                        roles.clear();
                        nick.clear();
                        continue;
                    }
                    throw;
                }
            }
            if (added)
                api.wait(opt.delaySeconds);
        } catch (const Cancelled&) {
            rep.cancelled = true;
            break;
        } catch (const ApiError& e) {
            if (e.code == 40007)
                record(uid, name, "banned", e.what());
            else if (e.code == 30001)
                record(uid, name, "full", e.what());
            else if (e.status == 429) {
                rep.aborted = e.what();
                break;
            } else if (e.status == 401) {
                rep.aborted =
                    "Discord rejected the bot token (HTTP 401). Press Connect again, or paste a fresh token from the Developer Portal.";
                doLog(log, "error", rep.aborted);
                break;
            } else if (e.code == 50001 || e.code == 10004 ||
                       ((e.status == 401 || e.status == 403) && (e.code == 0 || e.code == 50013))) {
                record(uid, name, "blocked", e.what());
                rep.aborted =
                    std::string(
                        "The bot can't add members to the active server: make sure it is IN that server and has the 'Create Invite' permission. (") +
                    e.what() + ")";
                doLog(log, "error", rep.aborted);
                break;
            } else {
                record(uid, name, "failed", e.what());
                doLog(log, "error", name + ": " + e.what());
            }
        }
    }
    doProgress(progress, (long long)rep.results.size(), (long long)ids.size(), "done");
    return rep;
}

// Csv
std::string reportsDir(const std::string& base) {
    std::string d = pathJoin(base, "reports");
    makeDirs(d);
    return d;
}

std::string writeReportCsv(const std::string& base, const std::vector<MemberResult>& results,
                           const std::string& prefix) {
    std::string file = pathJoin(reportsDir(base), prefix + "_" + stampNow() + ".csv");
    std::string text = "\xEF\xBB\xBF" + csvLine({"user_id", "name", "result", "detail"});
    for (const auto& r : results)
        text += csvLine({r.id, csvSafe(r.name), r.result, csvSafe(r.detail)});
    if (!writeFile(file, text))
        throw UserError("Could not write " + file);
    return file;
}

std::pair<std::string, int> exportUnverifiedCsv(const std::string& base, const Json& snap,
                                                const TokenStore& store, const std::set<std::string>* ids) {
    std::string file = pathJoin(reportsDir(base), "not_verified_" + stampNow() + ".csv");
    int n = 0;
    std::string text = "\xEF\xBB\xBF" + csvLine({"user_id", "username", "display_name", "joined_at"});
    for (const auto& m : snap["members"].arr()) {
        std::string id = m["id"].text();
        if (m["bot"].asBool() || (ids && !ids->count(id)) || store.usable(id))
            continue;
        std::string dn = m["global_name"].asStr();
        if (dn.empty())
            dn = m["nick"].asStr();
        text += csvLine({id, csvSafe(m["username"].asStr()), csvSafe(dn), m["joined_at"].asStr()});
        n++;
    }
    if (!writeFile(file, text))
        throw UserError("Could not write " + file);
    return {file, n};
}

// namespace vg
}  // namespace vg
