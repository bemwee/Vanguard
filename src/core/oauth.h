// oauth.h - saved member logins (verify), exchanging codes, refreshing tokens, and the page that catches the
// verify link.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <atomic>
#include "config.h"
#include "discord.h"

namespace vg {

constexpr const char* kScopes = "identify guilds.join";
std::string authorizeUrl(const std::string& clientId, const std::string& redirectUri,
                         const std::string& state = "");
std::vector<std::string> parseCsvLine(const std::string& line);

struct Login {
    std::string accessToken, refreshToken, username;
    double expiresAt = 0, savedAt = 0;
    bool invalid = false;
};

/// user id -> login. Saved (encrypted where possible) on every change. Same file format as the earlier
/// versions.
class TokenStore {
public:
    explicit TokenStore(const std::string& file);
    void put(const std::string& uid, const std::string& access, const std::string& refresh = "",
             double expiresIn = 0, const std::string& username = "");
    bool get(const std::string& uid, Login& out) const;
    bool usable(const std::string& uid) const;
    void markInvalid(const std::string& uid);
    void remove(const std::string& uid);
    std::vector<std::string> ids() const;
    // not counting invalid ones
    size_t count() const;
    /// JSON ({id: {...}} or a list) or CSV (user_id,access_token,refresh_token). Returns how many were added.
    int importText(const std::string& text);
    int importFile(const std::string& file);
    std::string path;

private:
    void load();
    void saveLocked();
    mutable std::mutex mu_;
    std::map<std::string, Login> t_;
};

Json exchangeCode(Api& api, const std::string& clientId, const std::string& secret,
                  const std::string& redirect, const std::string& code);
/// swap a code, learn who they are, save. Returns {userId, name}.
std::pair<std::string, std::string> verifyCode(Api& api, TokenStore& store, const std::string& clientId,
                                               const std::string& secret, const std::string& redirect,
                                               const std::string& code);
/// a usable access token, refreshed when nearly expired. Throws ApiError if they must verify again.
std::string freshToken(Api& api, TokenStore& store, const std::string& clientId, const std::string& secret,
                       const std::string& uid, bool force = false, double margin = 300);

/// The tiny local web server that catches the verify link's redirect. (Discord requires a web address for
/// this - it is not part of the app's window.)
class CallbackServer {
public:
    // may throw
    using OnCode = std::function<std::pair<std::string, std::string>(const std::string& code)>;
    using OnEvent = std::function<void(const std::string& kind, const std::string& text)>;
    CallbackServer(int port, std::string state, OnCode onCode, OnEvent onEvent = nullptr,
                   std::string host = "127.0.0.1");
    ~CallbackServer();
    /// true when listening; false + error text otherwise
    bool start(std::string& error);
    void stop();

    bool running() const { return running_.load(); }

    int port() const { return port_; }

    // the login of the person using Vanguard, not a member who verifies: other words on the web page
    bool signIn = false;

    /// handles one request without sockets (used by the tests): returns the HTTP status and fills the html
    int handle(const std::string& target, std::string& html);

private:
    void loop();
    int port_;
    std::string state_, host_;
    OnCode onCode_;
    OnEvent onEvent_;
    std::atomic<bool> running_{false}, stop_{false};
    std::thread th_;
    intptr_t sock_ = -1;
};

}  // namespace vg
