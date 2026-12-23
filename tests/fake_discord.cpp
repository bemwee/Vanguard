#include "fake_discord.h"
#include "fake_voice.h"
#include <algorithm>

namespace fake {

static std::map<std::string, std::string> parseQuery(const std::string& qs) {
    std::map<std::string, std::string> q;
    for (auto& p : split(qs, '&')) {
        if (p.empty())
            continue;
        size_t e = p.find('=');
        q[urlDecode(p.substr(0, e))] = e == std::string::npos ? "" : urlDecode(p.substr(e + 1));
    }
    return q;
}

HttpResponse Discord::http(const HttpRequest& req) {
    std::lock_guard<std::recursive_mutex> lock(mu);
    std::string url = req.url;
    auto file = files.find(url);
    if (file != files.end()) {
        HttpResponse r;
        r.status = 200;
        r.headers = {{"content-length", std::to_string(file->second.size())}};
        if (req.method == "GET")
            r.body = file->second;
        log.push_back(req.method + " " + url);
        return r;
    }
    size_t p = url.find("/api/v10");
    if (p == std::string::npos)
        return reply(404, Json());
    std::string rest = url.substr(p + 8), qs;
    size_t qm = rest.find('?');
    if (qm != std::string::npos) {
        qs = rest.substr(qm + 1);
        rest = rest.substr(0, qm);
    }
    log.push_back(req.method + " " + rest);
    std::string auth, reason;
    for (auto& h : req.headers) {
        if (lower(h.first) == "authorization")
            auth = h.second;
        if (lower(h.first) == "x-audit-log-reason")
            reason = urlDecode(h.second);
    }
    if (!reason.empty())
        auditLast[req.method + " " + rest] = Json(reason);
    if (force429 > 0) {
        force429--;
        Json j = Json::object();
        j["retry_after"] = 0.5;
        j["message"] = "rate limited";
        return reply(429, j, {{"Retry-After", "1"}});
    }
    if (force500 > 0) {
        force500--;
        return reply(500, Json());
    }
    if (!failContains.empty() && (req.method + " " + rest).find(failContains) != std::string::npos) {
        Json j = Json::object();
        j["message"] = "Missing Permissions";
        j["code"] = 50013;
        return reply(failStatus, j);
    }
    std::vector<std::string> seg;
    for (auto& s : split(rest, '/'))
        if (!s.empty())
            seg.push_back(s);
    Json body;
    if (!req.body.empty() && !startsWith(req.body, "client_id") && !startsWith(req.body, "grant_type") &&
        !startsWith(req.body, "code"))
        body = Json::parse(req.body);
    std::map<std::string, std::string> q = parseQuery(qs);
    if (req.body.find('=') != std::string::npos && body.isNull()) {
        for (auto& kv : parseQuery(req.body))
            q[kv.first] = kv.second;
    }
    return route(req, req.method, seg, q, body, auth);
}

HttpResponse Discord::route(const HttpRequest& req, const std::string& m, const std::vector<std::string>& s,
                            const std::map<std::string, std::string>& q, const Json& body,
                            const std::string& auth) {
    bool botAuth =
        auth == "Bot " + botToken || (auth.rfind("Bot ", 0) == 0 && altTokens.count(auth.substr(4)) > 0);
    auto qv = [&](const char* k) {
        auto it = q.find(k);
        return it == q.end() ? std::string() : it->second;
    };

    // OAuth (no bot auth)
    if (s.size() == 2 && s[0] == "oauth2" && s[1] == "token" && m == "POST") {
        if (qv("client_id") != clientId || qv("client_secret") != clientSecret)
            return err(401, 0, "invalid_client");
        std::string gt = qv("grant_type");
        if (gt == "refresh_token") {
            auto it = refreshTokens.find(qv("refresh_token"));
            if (it == refreshTokens.end())
                return err(400, 0, "invalid_grant");
            std::string uid = it->second, na = "acc_" + newId(), nr = "ref_" + newId();
            refreshTokens.erase(it);
            accessTokens[na] = uid;
            refreshTokens[nr] = uid;
            Json j = Json::object();
            j["access_token"] = na;
            j["refresh_token"] = nr;
            j["expires_in"] = 604800;
            j["scope"] = "identify guilds.join";
            j["token_type"] = "Bearer";
            return reply(200, j);
        }
        if (gt == "authorization_code") {
            std::string code = qv("code");
            if (!startsWith(code, "code_"))
                return err(400, 0, "invalid_grant");
            std::string uid = code.substr(5), na = "acc_" + newId(), nr = "ref_" + newId();
            accessTokens[na] = uid;
            refreshTokens[nr] = uid;
            Json j = Json::object();
            j["access_token"] = na;
            j["refresh_token"] = nr;
            j["expires_in"] = 604800;
            j["scope"] = "identify guilds.join";
            j["token_type"] = "Bearer";
            return reply(200, j);
        }
        return err(400, 0, "unsupported_grant_type");
    }
    if (startsWith(auth, "Bearer ")) {
        std::string at = auth.substr(7);
        if (s.size() == 2 && s[0] == "users" && s[1] == "@me" && m == "GET") {
            auto it = accessTokens.find(at);
            if (it == accessTokens.end() || invalidAccess.count(at))
                return err(401, 0, "401: Unauthorized");
            return reply(200, users[it->second]);
        }
        return err(401, 0, "401: Unauthorized");
    }
    if (!botAuth)
        return err(401, 0, "401: Unauthorized");

    // /users
    if (s[0] == "users") {
        if (s.size() == 2 && s[1] == "@me" && m == "GET") {
            Json u = mkUser(botId, "RestoreBot", true);
            for (auto& k : botProfile.keys())
                u[k] = botProfile[k];
            return reply(200, u);
        }
        if (s.size() == 2 && s[1] == "@me" && m == "PATCH") {
            for (auto& k : body.keys())
                botProfile[k] = body[k];
            return reply(200, botProfile);
        }
        if (s.size() == 3 && s[1] == "@me" && s[2] == "guilds") {
            Json arr = Json::array();
            for (auto& kv : guilds) {
                Json g = Json::object();
                g["id"] = kv.first;
                g["name"] = kv.second.name;
                g["approximate_member_count"] = (long long)kv.second.members.size();
                arr.push(g);
            }
            return reply(200, arr);
        }
        if (s.size() == 3 && s[1] == "@me" && s[2] == "channels" && m == "POST") {
            std::string uid = body["recipient_id"].asStr();
            if (noDm.count(uid))
                return err(403, 50007, "Cannot send messages to this user");
            Json c = Json::object();
            c["id"] = "dm" + uid;
            return reply(200, c);
        }
        if (s.size() == 2 && m == "GET") {
            auto it = users.find(s[1]);
            if (it == users.end())
                return err(404, 10013, "Unknown User");
            return reply(200, it->second);
        }
    }
    if (s[0] == "oauth2" && s.size() == 3 && s[1] == "applications") {
        Json a = Json::object();
        a["id"] = clientId;
        a["name"] = "RestoreApp";
        a["bot_public"] = true;
        for (auto& k : appProfile.keys())
            a[k] = appProfile[k];
        if (m == "GET")
            return reply(200, a);
    }
    if (s[0] == "applications" && s.size() == 2 && s[1] == "@me" && m == "PATCH") {
        for (auto& k : body.keys())
            appProfile[k] = body[k];
        return reply(200, appProfile);
    }
    if (s[0] == "gateway" && s.size() == 2) {
        Json g = Json::object();
        g["url"] = "wss://gateway.fake";
        return reply(200, g);
    }

    // Webhooks
    if (s[0] == "channels" && s.size() == 3 && s[2] == "webhooks" && m == "POST") {
        std::string id = newId();
        webhooks[id] = s[1];
        return reply(200, jobj({{"id", id}, {"token", "hooktoken"}}));
    }
    if (s[0] == "webhooks" && s.size() == 3 && webhooks.count(s[1])) {
        if (m == "DELETE") {
            webhooks.erase(s[1]);
            return reply(204);
        }
        Json b = body;
        long long files_ = 0;
        if (b.isNull()) {
            // a file upload: the JSON is the first part
            size_t from = req.body.find("\r\n\r\n") + 4;
            b = Json::parse(req.body.substr(from, req.body.find("\r\n--", from) - from));
            for (size_t at = 0; (at = req.body.find("name=\"files[", at)) != std::string::npos; at++)
                files_++;
        }
        if (contains(lower(b["username"].asStr()), "discord"))
            return err(400, 50035, "Username cannot contain discord");
        std::string id =
            std::to_string(((unsigned long long)(nowSec() * 1000.0) + 4000 - 1420070400000ULL) << 22 |
                           (unsigned long long)(nextId++ & 0x3FFFFF));
        Json at = Json::array();
        for (long long i = 0; i < files_; i++)
            at.push(jobj({{"url", "https://cdn.discordapp.com/new/" + id + "/" + std::to_string(i)}}));
        b["id"] = id;
        b["channel_id"] = webhooks[s[1]];
        b["webhook_id"] = s[1];
        b["attachments"] = at;
        hooked.push_back(b);
        return reply(200, b);
    }
    if (s[0] == "attachments")
        return reply(200, jobj({{"refreshed_urls", jarr({jobj({{"refreshed", ""}})})}}));

    // Channels
    if (s[0] == "channels" && s.size() >= 2) {
        std::string cid = s[1];
        if (s.size() == 3 && s[2] == "messages" && m == "POST") {
            Json msg = body.isObj() ? body : Json::object();
            msg["channel_id"] = cid;
            msg["id"] = newId();
            sent.push_back(msg);
            if (startsWith(cid, "dm"))
                dms.push_back({cid.substr(2), body["content"].asStr()});
            Json a = Json::object();
            a["id"] = botId;
            a["username"] = "RestoreBot";
            a["bot"] = true;
            msg["author"] = a;
            msg["content"] = body["content"];
            messages[cid].push_back(msg);
            return reply(200, msg);
        }
        if (s.size() == 3 && s[2] == "messages" && m == "GET") {
            auto& v = messages[cid];
            Json arr = Json::array();
            int lim = std::atoi(qv("limit").c_str());
            if (lim <= 0)
                lim = 50;
            unsigned long long before = std::strtoull(qv("before").c_str(), nullptr, 10);
            for (int i = (int)v.size() - 1; i >= 0 && (int)arr.size() < lim; i--) {
                if (before && std::strtoull(v[(size_t)i]["id"].asStr().c_str(), nullptr, 10) >= before)
                    continue;
                arr.push(v[(size_t)i]);
            }
            return reply(200, arr);
        }
        if (s.size() == 4 && s[2] == "messages" && m == "DELETE") {
            auto& v = messages[cid];
            for (size_t i = 0; i < v.size(); i++)
                if (v[i]["id"].asStr() == s[3]) {
                    v.erase(v.begin() + (long)i);
                    return reply(204);
                }
            return err(404, 10008, "Unknown Message");
        }
        if (s.size() == 4 && s[2] == "messages" && s[3] == "bulk-delete" && m == "POST") {
            auto& v = messages[cid];
            for (auto& id : body["messages"].arr())
                for (size_t i = 0; i < v.size(); i++)
                    if (v[i]["id"].asStr() == id.asStr()) {
                        v.erase(v.begin() + (long)i);
                        break;
                    }
            return reply(204);
        }
        if (s.size() == 4 && s[2] == "messages" && m == "PATCH") {
            for (auto& x : messages[cid])
                if (x["id"].asStr() == s[3]) {
                    for (auto& k : body.keys())
                        x[k] = body[k];
                    return reply(200, x);
                }
            return err(404, 10008, "Unknown Message");
        }
        if (s.size() == 7 && s[2] == "messages" && s[4] == "reactions" && s[6] == "@me" && m == "PUT") {
            reactions.push_back(cid + ":" + s[3] + ":" + urlDecode(s[5]));
            return reply(204);
        }
        for (auto& kv : guilds)
            for (auto& c : kv.second.channels)
                if (c["id"].asStr() == cid) {
                    if (s.size() == 2 && m == "GET")
                        return reply(200, c);
                    if (s.size() == 2 && m == "PATCH") {
                        for (auto& k : body.keys())
                            c[k] = body[k];
                        return reply(200, c);
                    }
                    if (s.size() == 2 && m == "DELETE") {
                        Json cc = c;
                        auto& v = kv.second.channels;
                        v.erase(std::remove_if(v.begin(), v.end(),
                                               [&](const Json& x) { return x["id"].asStr() == cid; }),
                                v.end());
                        return reply(200, cc);
                    }
                    if (s.size() == 4 && s[2] == "permissions" && m == "PUT") {
                        Json& ow = c["permission_overwrites"];
                        if (!ow.isArr())
                            ow = Json::array();
                        Json o = body;
                        o["id"] = s[3];
                        bool done = false;
                        for (auto& x : ow.arrMut())
                            if (x["id"].asStr() == s[3]) {
                                x = o;
                                done = true;
                            }
                        if (!done)
                            ow.push(o);
                        return reply(204);
                    }
                    if (s.size() == 4 && s[2] == "permissions" && m == "DELETE") {
                        Json& ow = c["permission_overwrites"];
                        if (ow.isArr()) {
                            auto& v = ow.arrMut();
                            v.erase(std::remove_if(v.begin(), v.end(),
                                                   [&](const Json& x) { return x["id"].asStr() == s[3]; }),
                                    v.end());
                        }
                        return reply(204);
                    }
                }
        return err(404, 10003, "Unknown Channel");
    }

    // Guilds
    if (s[0] == "guilds" && s.size() >= 2) {
        auto git = guilds.find(s[1]);
        if (git == guilds.end())
            return err(404, 10004, "Unknown Guild");
        Guild& g = git->second;
        if (s.size() == 2 && m == "GET") {
            Json j = Json::object();
            j["id"] = g.id;
            j["name"] = g.name;
            j["owner_id"] = g.owner;
            j["approximate_member_count"] = (long long)g.members.size();
            return reply(200, j);
        }
        if (s.size() == 3 && s[2] == "audit-logs") {
            Json a = Json::array();
            for (const Json& x : audit)
                if (x["action_type"].text() == qv("action_type"))
                    a.push(x);
            return reply(200, jobj({{"audit_log_entries", a}}));
        }
        if (s.size() == 3 && m == "PATCH" && (s[2] == "channels" || s[2] == "roles")) {
            (s[2] == "roles" ? roleOrder : channelOrder) = body;
            for (const Json& x : body.arr())
                for (Json& y : s[2] == "roles" ? g.roles : g.channels)
                    if (y["id"].asStr() == x["id"].asStr())
                        y["position"] = x["position"];
            return s[2] == "roles" ? reply(200, body) : reply(204);
        }
        if (s.size() == 4 && s[2] == "roles")
            for (size_t i = 0; i < g.roles.size(); i++) {
                if (g.roles[i]["id"].asStr() != s[3])
                    continue;
                if (m == "PATCH") {
                    for (auto& k : body.keys())
                        g.roles[i][k] = body[k];
                    return reply(200, g.roles[i]);
                }
                if (m == "DELETE") {
                    g.roles.erase(g.roles.begin() + (long)i);
                    return reply(204);
                }
            }
        if (s.size() == 3 && s[2] == "channels") {
            if (m == "GET") {
                Json a = Json::array();
                for (auto& c : g.channels)
                    a.push(c);
                return reply(200, a);
            }
            if (m == "POST") {
                if (!g.botMayManageChannels)
                    return err(403, 50013, "Missing Permissions");
                int type = (int)body["type"].asInt();
                if (!g.communityServer && (type == 5 || type == 13 || type == 15))
                    return err(400, 50035, "Invalid Form Body");
                Json c = body;
                c["id"] = newId();
                c["position"] = (long long)g.channels.size();
                g.channels.push_back(c);
                return reply(201, c);
            }
        }
        if (s.size() == 3 && s[2] == "roles") {
            if (m == "GET") {
                Json a = Json::array();
                for (auto& r : g.roles)
                    a.push(r);
                return reply(200, a);
            }
            if (m == "POST") {
                if (!g.botMayManageRoles)
                    return err(403, 50013, "Missing Permissions");
                Json r = body;
                r["id"] = newId();
                r["position"] = (long long)g.roles.size();
                r["managed"] = false;
                g.roles.push_back(r);
                return reply(200, r);
            }
        }
        if (s.size() >= 3 && s[2] == "members") {
            if (s.size() == 3 && m == "GET") {
                if (memberReadStatus != 200)
                    return err(memberReadStatus, 0, "Missing Access");
                int lim = std::atoi(qv("limit").c_str());
                if (lim <= 0)
                    lim = 1000;
                unsigned long long after = std::strtoull(qv("after").c_str(), nullptr, 10);
                std::vector<std::pair<unsigned long long, Json>> v;
                for (auto& kv : g.members) {
                    unsigned long long id = std::strtoull(kv.first.c_str(), nullptr, 10);
                    if (id > after)
                        v.push_back({id, kv.second});
                }
                std::sort(v.begin(), v.end(),
                          [](const std::pair<unsigned long long, Json>& a,
                             const std::pair<unsigned long long, Json>& b) { return a.first < b.first; });
                Json a = Json::array();
                for (size_t i = 0; i < v.size() && (int)i < lim; i++)
                    a.push(v[i].second);
                return reply(200, a);
            }
            if (s.size() == 4 && s[3] == "search" && m == "GET") {
                Json a = Json::array();
                std::string needle = lower(qv("query"));
                for (auto& kv : g.members)
                    if (contains(lower(kv.second["user"]["username"].asStr()), needle) ||
                        contains(lower(kv.second["nick"].asStr()), needle))
                        a.push(kv.second);
                return reply(200, a);
            }
            if (s.size() >= 4) {
                std::string uid = s[3] == "@me" ? botId : s[3];
                if (s.size() == 4 && m == "GET") {
                    auto it = g.members.find(uid);
                    if (it == g.members.end())
                        return err(404, 10007, "Unknown Member");
                    return reply(200, it->second);
                }
                // add a member with their OAuth token
                if (s.size() == 4 && m == "PUT") {
                    if (!g.botMayAdd)
                        return err(403, 50013, "Missing Permissions");
                    std::string at = body["access_token"].asStr();
                    auto it = accessTokens.find(at);
                    if (it == accessTokens.end() || it->second != uid || invalidAccess.count(at))
                        return err(401, 50025, "Invalid OAuth2 access token");
                    if (g.bans.count(uid))
                        return err(403, 40007, "User banned from this guild.");
                    if (g.members.count(uid))
                        return reply(204);
                    Json mem = Json::object();
                    mem["user"] = users.count(uid) ? users[uid] : mkUser(uid, "user" + uid);
                    if (body.has("nick")) {
                        if (!g.botMayManageRoles)
                            return err(403, 50013, "Missing Permissions");
                        mem["nick"] = body["nick"];
                    }
                    mem["roles"] = body["roles"].isArr() ? body["roles"] : Json::array();
                    if (body.has("roles") && !g.botMayManageRoles)
                        return err(403, 50013, "Missing Permissions");
                    g.members[uid] = mem;
                    return reply(201, mem);
                }
                if (s.size() == 4 && m == "PATCH") {
                    auto it = g.members.find(uid);
                    if (it == g.members.end())
                        return err(404, 10007, "Unknown Member");
                    if ((body.has("mute") || body.has("deaf") || body.has("channel_id")) &&
                        !inVoice.count(uid))
                        return err(400, 40032, "Target user is not connected to voice.");
                    for (auto& k : body.keys()) {
                        it->second[k] = body[k];
                    }
                    return reply(200, it->second);
                }
                if (s.size() == 4 && m == "DELETE") {
                    auto it = g.members.find(uid);
                    if (it == g.members.end())
                        return err(404, 10007, "Unknown Member");
                    g.members.erase(it);
                    return reply(204);
                }
                if (s.size() == 6 && s[4] == "roles") {
                    auto it = g.members.find(uid);
                    if (it == g.members.end())
                        return err(404, 10007, "Unknown Member");
                    Json& rl = it->second["roles"];
                    if (!rl.isArr())
                        rl = Json::array();
                    if (m == "PUT") {
                        bool has = false;
                        for (auto& x : rl.arr())
                            if (x.asStr() == s[5])
                                has = true;
                        if (!has)
                            rl.push(s[5]);
                        return reply(204);
                    }
                    if (m == "DELETE") {
                        auto& v = rl.arrMut();
                        v.erase(std::remove_if(v.begin(), v.end(),
                                               [&](const Json& x) { return x.asStr() == s[5]; }),
                                v.end());
                        return reply(204);
                    }
                }
            }
        }
        if (s.size() == 3 && s[2] == "bulk-ban" && m == "POST") {
            if (!g.botMayBulkBan)
                return err(403, 50013, "Missing Permissions");
            Json good = Json::array(), bad = Json::array();
            for (auto& id : body["user_ids"].arr()) {
                if (g.bans.count(id.asStr()) || !users.count(id.asStr())) {
                    bad.push(id);
                    continue;
                }
                g.bans[id.asStr()] = "bulk";
                g.members.erase(id.asStr());
                good.push(id);
            }
            if (!good.size())
                return err(400, 500000, "Failed to ban users");
            return reply(200, jobj({{"banned_users", good}, {"failed_users", bad}}));
        }
        if (s.size() >= 3 && s[2] == "bans") {
            if (s.size() == 3 && m == "GET") {
                Json a = Json::array();
                for (auto& kv : g.bans) {
                    Json b = Json::object();
                    b["reason"] = kv.second;
                    b["user"] = users.count(kv.first) ? users[kv.first] : mkUser(kv.first, kv.first);
                    a.push(b);
                }
                return reply(200, a);
            }
            if (s.size() == 4) {
                std::string uid = s[3] == "@me" ? botId : s[3];
                if (m == "GET") {
                    auto it = g.bans.find(uid);
                    if (it == g.bans.end())
                        return err(404, 10026, "Unknown Ban");
                    Json b = Json::object();
                    b["reason"] = it->second;
                    b["user"] = users[uid];
                    return reply(200, b);
                }
                if (m == "PUT") {
                    if (!users.count(uid))
                        return err(404, 10013, "Unknown User");
                    g.bans[uid] = auditLast.count("PUT " + std::string("/guilds/") + g.id + "/bans/" + uid)
                                      ? auditLast["PUT /guilds/" + g.id + "/bans/" + uid].asStr()
                                      : "";
                    g.members.erase(uid);
                    return reply(204);
                }
                if (m == "DELETE") {
                    if (!g.bans.count(uid))
                        return err(404, 10026, "Unknown Ban");
                    g.bans.erase(uid);
                    return reply(204);
                }
            }
        }
    }
    if (s[0] == "applications" && s.size() >= 3 && s[2] == "commands" && m == "PUT") {
        commandsRegistered = body;
        return reply(200, body);
    }
    if (s[0] == "applications" && s.size() >= 5 && s[2] == "guilds" && m == "PUT")
        return reply(200, body);
    if (s[0] == "interactions" && s.size() == 4 && m == "POST") {
        replies.push_back(jobj({{"kind", "callback"}, {"id", s[1]}, {"token", s[2]}, {"body", body}}));
        return reply(204);
    }
    if (s[0] == "webhooks" && s.size() == 5 && m == "PATCH") {
        replies.push_back(jobj({{"kind", "edit"}, {"id", s[1]}, {"token", s[2]}, {"body", body}}));
        return reply(200, Json::object());
    }
    if (s[0] == "interactions" || s[0] == "webhooks")
        return reply(200, Json::object());
    return err(404, 0, "404: Not Found (fake: " + m + " " + join(s, "/") + ")");
}

// Gateway fake
namespace {
class FakeWs : public WebSocket {
public:
    explicit FakeWs(Discord* d) : d_(d) {}

    bool send(const std::string& t) override {
        std::lock_guard<std::recursive_mutex> l(d_->mu);
        if (closed_)
            return false;
        d_->gwIn.push_back(t);
        d_->onGateway(Json::parse(t));
        return true;
    }

    Result recv(std::string& msg, int, int& code) override {
        std::lock_guard<std::recursive_mutex> l(d_->mu);
        if (closed_) {
            code = 1000;
            return Closed;
        }
        if (!d_->gwOut.empty()) {
            msg = d_->gwOut.front();
            d_->gwOut.pop_front();
            if (msg.rfind("CLOSE:", 0) == 0) {
                code = std::atoi(msg.c_str() + 6);
                closed_ = true;
                return Closed;
            }
            return Message;
        }
        return Timeout;
    }

    void close(int) override { closed_ = true; }

private:
    Discord* d_;
    bool closed_ = false;
};
}  // namespace

std::unique_ptr<WebSocket> Discord::openSocket(const std::string& url, std::string& err_) {
    std::lock_guard<std::recursive_mutex> l(mu);
    log.push_back("WS " + url);
    if (url.find("refuse") != std::string::npos) {
        err_ = "refused";
        return nullptr;
    }
    if (voice && url.find("voice.test") != std::string::npos)
        return voice->openSocket();
    return std::unique_ptr<WebSocket>(new FakeWs(this));
}

std::unique_ptr<UdpSocket> Discord::openUdp(const std::string&, int, std::string& e) {
    e = voice ? "" : "no voice server";
    return voice ? voice->openUdp() : nullptr;
}

std::unique_ptr<HttpStream> Discord::openStream(const std::string& url, const Headers&, std::string& e) {
    e = "no such station";
    return radio ? radio(url, e) : nullptr;
}

void Discord::voiceState(const std::string& uid, const std::string& cid) {
    std::lock_guard<std::recursive_mutex> l(mu);
    Json d = jobj({{"guild_id", "1"},
                   {"user_id", uid},
                   {"channel_id", cid.empty() ? Json() : Json(cid)},
                   {"session_id", "vs-" + uid},
                   {"member", guilds["1"].members[uid]}});
    gwOut.push_back(jobj({{"op", 0}, {"t", "VOICE_STATE_UPDATE"}, {"s", 5000}, {"d", d}}).dump());
}

void Discord::onGateway(const Json& m) {
    if (m["op"].asInt(-1) != 4)
        return;
    std::string cid = m["d"]["channel_id"].asStr();
    (cid.empty() ? voiceLeaves : voiceJoins)++;
    if (!voice)
        return;
    voiceState(botId, cid);
    if (!cid.empty())
        gwOut.push_back(
            jobj({{"op", 0},
                  {"t", "VOICE_SERVER_UPDATE"},
                  {"s", 5001},
                  {"d", jobj({{"guild_id", "1"}, {"token", "voicetoken"}, {"endpoint", "voice.test"}})}})
                .dump());
}

}  // namespace fake
