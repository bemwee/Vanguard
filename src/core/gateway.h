// gateway.h - Discord's live connection (WebSocket): hello, heartbeat, identify, resume, reconnect. Runs on
// its own thread.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include "discord.h"

namespace vg {

namespace intents {
constexpr int GUILDS = 1 << 0, GUILD_MEMBERS = 1 << 1, GUILD_MODERATION = 1 << 2, GUILD_VOICE_STATES = 1 << 7,
              GUILD_MESSAGES = 1 << 9, MESSAGE_CONTENT = 1 << 15;
constexpr int PRIVILEGED = GUILD_MEMBERS | MESSAGE_CONTENT;
// namespace intents
}  // namespace intents

// null when the close code is not fatal
const char* gatewayFatalText(int code);

struct GatewayHandlers {
    // offline connecting reconnecting online
    std::function<void(const std::string& state, const std::string& detail)> onState;
    std::function<void(const std::string& type, const Json& data)> onDispatch;
    std::function<void(int code, const std::string& message)> onFatal;
    // 4014: privileged intents are off
    std::function<void()> onIntents;
    std::function<void(const std::string& text)> onLog;
};

class Gateway {
public:
    struct Options {
        Net* net = nullptr;
        Api* rest = nullptr;
        std::string token;
        int intents = 0;
        Json presence;
        std::string urlOverride;
        std::vector<int> backoffMs = {1000, 2000, 5000, 10000, 30000};
        int recvMs = 250;
    };

    Gateway(const Options& o, GatewayHandlers h);
    ~Gateway();
    void start();
    void stop();

    bool wantOpen() const { return want_.load(); }

    std::string state() const {
        std::lock_guard<std::mutex> l(mu_);
        return state_;
    }

    long long latencyMs() const { return latency_.load(); }

    bool requestMembers(const std::string& gid) {
        return sendJson(jobj({{"op", 8}, {"d", jobj({{"guild_id", gid}, {"query", ""}, {"limit", 0}})}}));
        // Discord answers with GUILD_MEMBERS_CHUNK events
    }

    // change status/activity right now
    bool setPresence(const Json& p);

private:
    void run();
    void setState(const std::string& s, const std::string& detail = "");
    bool sendJson(const Json& j);
    bool sleepInterruptible(int ms);
    Options o_;
    GatewayHandlers h_;
    std::thread th_;
    std::atomic<bool> want_{false};
    mutable std::mutex mu_;
    std::string state_ = "offline";
    std::mutex sendMu_;
    std::unique_ptr<WebSocket> ws_;
    std::atomic<long long> latency_{0};
    // session
    long long seq_ = -1;
    std::string sessionId_, resumeUrl_;
    int tries_ = 0;
    Json presence_;
};

// namespace vg
}  // namespace vg
