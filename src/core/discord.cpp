#include "discord.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace vg {

static const char* friendlyCode(int code) {
    switch (code) {
        case 10004:
            return "Discord doesn't know that server (the bot isn't in it, or it was deleted).";
        case 10003:
            return "That channel doesn't exist.";
        case 10013:
            return "That user doesn't exist.";
        case 10007:
            return "That person is not in the server.";
        case 10008:
            return "That message doesn't exist (maybe it was already deleted).";
        case 10026:
            return "That user is not banned.";
        case 10011:
            return "That role doesn't exist.";
        case 50007:
            return "Can't send a private message to that person (they closed their DMs).";
        case 30001:
            return "The user is already in the maximum number of servers (100/200).";
        case 30005:
            return "The server has the maximum number of roles.";
        case 30013:
            return "The server has the maximum number of channels.";
        case 40007:
            return "The user is banned from the active server - unban them first.";
        case 50001:
            return "Missing access - the bot isn't in that server or can't see that channel.";
        case 50013:
            return "Missing permissions - give the bot's role the needed permission (and put it above the roles it hands out).";
        case 50025:
            return "That login (access token) is no longer valid - the member must verify again.";
        case 50035:
            return "Discord rejected the data that was sent.";
        case 20001:
            return "Bots can't do this.";
        case 90001:
            return "Not allowed to add this user (they may have blocked the app).";
        default:
            return nullptr;
    }
}

std::string ApiError::friendlyFor(int status, int code, const std::string& apiMsg) {
    if (const char* f = friendlyCode(code))
        return f;
    if (status == 401)
        return "Discord says the bot token is wrong or was reset. Copy a fresh token from the Developer Portal.";
    if (status == 403)
        return "Discord says the bot isn't allowed to do that.";
    if (status == 404)
        return "Discord says that doesn't exist.";
    if (!apiMsg.empty())
        return apiMsg;
    return "HTTP " + std::to_string(status);
}

ApiError::ApiError(int status_, int code_, const std::string& apiMsg, const std::string& path_)
    : std::runtime_error(friendlyFor(status_, code_, apiMsg) + " (HTTP " + std::to_string(status_) +
                         (code_ ? ", code " + std::to_string(code_) : std::string()) + ")"),
      status(status_),
      code(code_),
      apiMessage(apiMsg),
      path(path_) {}

Headers reasonHeader(const std::string& reason) {
    if (reason.empty())
        return {};
    return {{"X-Audit-Log-Reason", urlEncode(clip(reason, 480))}};
}

Api::Api(Net* net, std::string tok, std::string base)
    : token(std::move(tok)), net_(net), base_(std::move(base)) {
    while (!base_.empty() && base_.back() == '/')
        base_.pop_back();
}

void Api::wait(double seconds) {
    double left = seconds;
    while (left > 0) {
        if (cancel && cancel->isSet())
            throw Cancelled();
        double step = std::min(0.25, left);
        if (sleeper)
            sleeper(step);
        else
            sleepMs((long long)(step * 1000));
        left -= step;
    }
    if (cancel && cancel->isSet())
        throw Cancelled();
}

Json Api::call(const std::string& method, const std::string& path, const Json& body) {
    ApiOpts o;
    o.json = &body;
    return send(method, path, o).data;
}

ApiResult Api::send(const std::string& method, const std::string& path, const ApiOpts& o) {
    std::string url = base_ + path;
    if (!o.params.empty())
        url += "?" + formEncode(o.params);
    HttpRequest req;
    req.method = method;
    req.url = url;
    req.headers.push_back(
        {"User-Agent", "DiscordBot (https://github.com/bemwee/Vanguard, 1.0) VanguardRestore"});
    req.headers.push_back({"Accept", "application/json"});
    if (o.json) {
        req.body = o.json->dump();
        req.headers.push_back({"Content-Type", "application/json"});
    } else if (!o.raw.empty()) {
        req.body = o.raw;
        req.headers.push_back({"Content-Type", o.rawType});
    } else if (!o.form.empty()) {
        req.body = formEncode(o.form);
        req.headers.push_back({"Content-Type", "application/x-www-form-urlencoded"});
    }
    if (!o.bearer.empty())
        req.headers.push_back({"Authorization", "Bearer " + o.bearer});
    else if (o.bot && !token.empty())
        req.headers.push_back({"Authorization", "Bot " + token});
    for (const auto& h : o.headers)
        req.headers.push_back(h);

    int attempt = 0;
    for (;;) {
        if (cancel && cancel->isSet())
            throw Cancelled();
        HttpResponse res = net_->http(req);
        if (res.status == 0) {
            if (++attempt > 2)
                throw ApiError(0, 0, "No connection to Discord (" + res.error + "). Check your internet.",
                               path);
            wait(1.5 * attempt);
            continue;
        }
        Json data;
        if (!res.body.empty())
            data = Json::parse(res.body);
        if (res.status == 429) {
            if (++attempt > maxRetries)
                throw ApiError(429, 0, "Discord keeps rate-limiting us. Try again in a minute.", path);
            double w = 1.0;
            if (data["retry_after"].isNumber())
                w = data["retry_after"].asNum();
            else {
                std::string ra = res.header("retry-after");
                if (!ra.empty())
                    w = std::atof(ra.c_str());
            }
            if (!std::isfinite(w) || w < 0)
                w = 1.0;
            wait(std::min(w, 60.0) + 0.1);
            continue;
        }
        if (res.status >= 500) {
            if (++attempt > 3)
                throw ApiError(res.status, 0, "Discord is having problems right now.", path);
            wait(1.0 * attempt);
            continue;
        }
        if (res.status >= 400) {
            int code = data.isObj() ? (int)data["code"].asInt() : 0;
            std::string msg = data.isObj() ? data["message"].asStr() : std::string();
            throw ApiError(res.status, code, msg, path);
        }
        return {res.status, data};
    }
}

std::vector<Json> Api::myGuilds() {
    std::vector<Json> out;
    std::string after;
    for (;;) {
        ApiOpts o;
        o.params = {{"limit", "200"}, {"with_counts", "true"}};
        if (!after.empty())
            o.params.push_back({"after", after});
        Json page = call("GET", "/users/@me/guilds", o);
        for (const auto& g : page.arr())
            out.push_back(g);
        if (page.size() < 200)
            return out;
        after = page.at(page.size() - 1)["id"].asStr();
    }
}

Json Api::guild(const std::string& gid) {
    ApiOpts o;
    o.params = {{"with_counts", "true"}};
    return call("GET", "/guilds/" + gid, o);
}

std::vector<Json> Api::channels(const std::string& gid) {
    return call("GET", "/guilds/" + gid + "/channels").arr();
}

std::vector<Json> Api::roles(const std::string& gid) {
    return call("GET", "/guilds/" + gid + "/roles").arr();
}

std::vector<Json> Api::members(const std::string& gid, const std::function<void(size_t)>& progress) {
    std::vector<Json> out;
    std::string after = "0";
    for (;;) {
        ApiOpts o;
        o.params = {{"limit", "1000"}, {"after", after}};
        Json page = call("GET", "/guilds/" + gid + "/members", o);
        for (const auto& m : page.arr())
            out.push_back(m);
        if (progress)
            progress(out.size());
        if (page.size() < 1000)
            return out;
        after = page.at(page.size() - 1)["user"]["id"].asStr();
    }
}

std::string Api::addMember(const std::string& gid, const std::string& uid, const std::string& at,
                           const std::string& nick, const std::vector<std::string>& roles) {
    Json body = Json::object();
    body["access_token"] = at;
    if (!nick.empty())
        body["nick"] = nick;
    if (!roles.empty()) {
        Json r = Json::array();
        for (const auto& x : roles)
            r.push(x);
        body["roles"] = r;
    }
    ApiOpts o;
    o.json = &body;
    return send("PUT", "/guilds/" + gid + "/members/" + uid, o).status == 201 ? "added" : "already";
}

Json Api::oauthToken(const std::string& id, const std::string& secret,
                     std::vector<std::pair<std::string, std::string>> fields) {
    ApiOpts o;
    o.bot = false;
    o.form = {{"client_id", id}, {"client_secret", secret}};
    for (auto& f : fields)
        o.form.push_back(f);
    return call("POST", "/oauth2/token", o);
}

Json Api::userMe(const std::string& at) {
    ApiOpts o;
    o.bearer = at;
    o.bot = false;
    return call("GET", "/users/@me", o);
}

}  // namespace vg
