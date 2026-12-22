// discord.h - a careful Discord REST client: waits out rate limits, retries server errors, explains errors in
// plain English.
#pragma once
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>
#include "json.h"
#include "net.h"
#include "util.h"

namespace vg {

constexpr const char* kApiBase = "https://discord.com/api/v10";

struct ApiError : std::runtime_error {
    int status;
    int code;
    std::string apiMessage, path;
    ApiError(int status_, int code_, const std::string& apiMsg, const std::string& path_);
    static std::string friendlyFor(int status, int code, const std::string& apiMsg);
};

struct ApiOpts {
    // JSON body
    const Json* json = nullptr;
    // form body (when json is null and form is not empty)
    std::vector<std::pair<std::string, std::string>> form;
    // anything else (file uploads), with its content type
    std::string raw, rawType;
    // query string
    std::vector<std::pair<std::string, std::string>> params;
    // user access token instead of the bot token
    std::string bearer;
    bool bot = true;
    Headers headers;
};

struct ApiResult {
    int status = 0;
    Json data;
};

class Api {
public:
    Api(Net* net, std::string token = "", std::string base = kApiBase);

    std::string token;
    // optional; checked while waiting
    Flag* cancel = nullptr;
    int maxRetries = 5;
    /// replaced in tests so rate-limit waits take no real time. Receives seconds.
    std::function<void(double)> sleeper;

    Net* net() const { return net_; }

    const std::string& base() const { return base_; }

    ApiResult send(const std::string& method, const std::string& path, const ApiOpts& o = ApiOpts());

    Json call(const std::string& method, const std::string& path, const ApiOpts& o = ApiOpts()) {
        return send(method, path, o).data;
    }

    Json call(const std::string& method, const std::string& path, const Json& body);
    /// waits in small steps so Cancel reacts quickly; throws Cancelled
    void wait(double seconds);

    // Bot endpoints
    Json me() { return call("GET", "/users/@me"); }

    Json application() { return call("GET", "/oauth2/applications/@me"); }

    std::vector<Json> myGuilds();
    Json guild(const std::string& gid);
    std::vector<Json> channels(const std::string& gid);
    std::vector<Json> roles(const std::string& gid);
    std::vector<Json> members(const std::string& gid, const std::function<void(size_t)>& progress = nullptr);

    Json createChannel(const std::string& gid, const Json& payload) {
        return call("POST", "/guilds/" + gid + "/channels", payload);
    }

    Json createRole(const std::string& gid, const Json& payload) {
        return call("POST", "/guilds/" + gid + "/roles", payload);
    }

    /// "added" (new) or "already"
    std::string addMember(const std::string& gid, const std::string& uid, const std::string& accessToken,
                          const std::string& nick, const std::vector<std::string>& roles);
    Json oauthToken(const std::string& clientId, const std::string& secret,
                    std::vector<std::pair<std::string, std::string>> fields);
    Json userMe(const std::string& accessToken);

private:
    Net* net_;
    std::string base_;
};

/// Reason text for the audit log (url-encoded header value)
Headers reasonHeader(const std::string& reason);

}  // namespace vg
