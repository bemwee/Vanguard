// fake_discord.h - an in-memory Discord for tests. Implements Net: REST routes + a scriptable gateway.
#pragma once
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <map>
#include <set>
#include "../src/core/net.h"
#include "../src/core/json.h"
#include "../src/core/util.h"

namespace fake {
using namespace vg;

class Voice;

struct Guild {
    std::string id, name, owner;
    std::vector<Json> channels, roles;
    // uid -> member json (with .user)
    std::map<std::string, Json> members;
    // uid -> reason
    std::map<std::string, std::string> bans;
    bool botMayManageChannels = true, botMayManageRoles = true, botMayAdd = true, botMayBulkBan = true;
    bool communityServer = true;
};

class Discord : public Net {
public:
    // the gateway thread and the test thread both touch this
    mutable std::recursive_mutex mu;
    std::string botToken = "BOTTOKEN_" + std::string(40, 'x');
    std::string botId = "900";
    // more tokens that Discord also accepts for the same bot (a second saved bot in the Bots page)
    std::set<std::string> altTokens;
    std::map<std::string, Guild> guilds;
    // known users
    std::map<std::string, Json> users;
    // access token -> uid
    std::map<std::string, std::string> accessTokens;
    // refresh token -> uid
    std::map<std::string, std::string> refreshTokens;
    // access tokens Discord refuses
    std::set<std::string> invalidAccess;
    // users with closed DMs
    std::set<std::string> noDm;
    // "METHOD /path"
    std::vector<std::string> log;
    // {channel_id, content, embeds...} messages the bot sent
    std::vector<Json> sent;
    // uid -> text
    std::vector<std::pair<std::string, std::string>> dms;
    // channel -> messages (for history/purge)
    std::map<std::string, std::vector<Json>> messages;
    // interaction answers: {kind:'callback'|'edit', id, token, body}
    std::vector<Json> replies;
    // "channel:message:emoji"
    std::vector<std::string> reactions;
    // people sitting in a voice channel
    std::set<std::string> inVoice;
    // last body of PUT /applications/{id}/commands
    Json commandsRegistered;
    // address -> contents (attachments on Discord's file server)
    std::map<std::string, std::string> files;
    // webhook id -> channel, and everything posted through one: {channel_id, username, content, avatar_url,
    // files...}
    std::map<std::string, std::string> webhooks;
    std::vector<Json> hooked;
    // what GET .../audit-logs answers
    std::vector<Json> audit;
    // the last PATCH of all channel / role positions
    Json channelOrder, roleOrder;
    // last X-Audit-Log-Reason per "METHOD path"
    std::map<std::string, Json> auditLast;
    // next N requests answer 429 / 500
    int force429 = 0, force500 = 0;
    // every request whose "METHOD /path" contains this answers 403 (empty = off)
    std::string failContains;
    int failStatus = 403;
    int nextId = 1000;
    // set 403 to simulate the Server Members Intent being off
    int memberReadStatus = 200;
    std::string clientId = "111222333444555666", clientSecret = "secret";
    Json botProfile = Json::object(), appProfile = Json::object();
    // unused by REST
    std::vector<std::string> gatewayScript;
    // messages the fake gateway will deliver to the bot
    std::deque<std::string> gwOut;
    // messages the bot sent to the gateway
    std::vector<std::string> gwIn;
    int gwCloseAfter = -1;
    // the bot may join voice channels when there is a server for them (see fake_voice.h)
    Voice* voice = nullptr;
    // how often the bot joined or left
    int voiceJoins = 0, voiceLeaves = 0;
    // answers for internet radio
    std::function<std::unique_ptr<HttpStream>(const std::string& url, std::string& err)> radio;

    struct WsState {
        bool closed = false;
        int closeCode = 0;
    };

    std::string newId() { return std::to_string(nextId++); }

    Json mkUser(const std::string& id, const std::string& name, bool bot = false) {
        Json u = Json::object();
        u["id"] = id;
        u["username"] = name;
        u["bot"] = bot;
        users[id] = u;
        return u;
    }

    Guild& addGuild(const std::string& id, const std::string& name, const std::string& owner = "1") {
        Guild g;
        g.id = id;
        g.name = name;
        g.owner = owner;
        Json ev = Json::object();
        ev["id"] = id;
        ev["name"] = "@everyone";
        ev["position"] = 0;
        ev["permissions"] = "1071698660929";
        ev["managed"] = false;
        ev["color"] = 0;
        ev["hoist"] = false;
        ev["mentionable"] = false;
        g.roles.push_back(ev);
        guilds[id] = g;
        return guilds[id];
    }

    Json addRole(const std::string& gid, const std::string& id, const std::string& name, int pos,
                 const std::string& perms = "0") {
        Json r = Json::object();
        r["id"] = id;
        r["name"] = name;
        r["position"] = pos;
        r["permissions"] = perms;
        r["managed"] = false;
        r["color"] = 0;
        r["hoist"] = false;
        r["mentionable"] = false;
        guilds[gid].roles.push_back(r);
        return r;
    }

    Json addChannel(const std::string& gid, const std::string& id, const std::string& name, int type = 0,
                    const std::string& parent = "", int pos = 0) {
        Json c = Json::object();
        c["id"] = id;
        c["name"] = name;
        c["type"] = type;
        c["position"] = pos;
        if (!parent.empty())
            c["parent_id"] = parent;
        guilds[gid].channels.push_back(c);
        return c;
    }

    Json addMember(const std::string& gid, const std::string& uid, const std::string& name,
                   const std::vector<std::string>& roles = {}, bool bot = false,
                   const std::string& nick = "") {
        Json m = Json::object();
        m["user"] = mkUser(uid, name, bot);
        if (!nick.empty())
            m["nick"] = nick;
        Json r = Json::array();
        for (auto& x : roles)
            r.push(x);
        m["roles"] = r;
        m["joined_at"] = "2024-01-02T03:04:05.000000+00:00";
        guilds[gid].members[uid] = m;
        return m;
    }

    void addLogin(const std::string& uid, const std::string& access, const std::string& refresh) {
        accessTokens[access] = uid;
        refreshTokens[refresh] = uid;
    }

    int count(const std::string& prefix) const {
        std::lock_guard<std::recursive_mutex> l(mu);
        int n = 0;
        for (auto& l : log)
            if (startsWith(l, prefix))
                n++;
        return n;
    }

    bool saw(const std::string& line) const {
        std::lock_guard<std::recursive_mutex> l(mu);
        for (auto& l : log)
            if (l == line)
                return true;
        return false;
    }

    HttpResponse http(const HttpRequest& req) override;
    std::unique_ptr<WebSocket> openSocket(const std::string& url, std::string& err) override;

    std::unique_ptr<UdpSocket> openUdp(const std::string& host, int port, std::string& err) override;
    std::unique_ptr<HttpStream> openStream(const std::string& url, const Headers& h,
                                           std::string& err) override;

    /// somebody joins, moves or leaves ("") a voice channel
    void voiceState(const std::string& uid, const std::string& channelId);

    // -- helpers used by the gateway fake
    void onGateway(const Json& m);

    void deliver(const std::string& op) {
        std::lock_guard<std::recursive_mutex> l(mu);
        gwOut.push_back(op);
    }

private:
    HttpResponse reply(int status, const Json& body = Json(), const Headers& h = {}) {
        HttpResponse r;
        r.status = status;
        r.headers = h;
        if (!body.isNull())
            r.body = body.dump();
        return r;
    }

    HttpResponse err(int status, int code, const std::string& msg) {
        Json j = Json::object();
        j["code"] = code;
        j["message"] = msg;
        return reply(status, j);
    }

    HttpResponse route(const HttpRequest& req, const std::string& method, const std::vector<std::string>& seg,
                       const std::map<std::string, std::string>& q, const Json& body,
                       const std::string& auth);
};

}  // namespace fake
