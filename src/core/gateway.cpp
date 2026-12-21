#include "gateway.h"
#include <algorithm>
#include <chrono>
#include <random>

namespace vg {

const char* gatewayFatalText(int code) {
    switch (code) {
        case 4004:
            return "Discord rejected the bot token (it is wrong or was reset).";
        case 4010:
            return "Discord rejected the connection settings (bad shard).";
        case 4011:
            return "Discord says this bot needs sharding.";
        case 4012:
            return "Discord does not support this connection version.";
        case 4013:
            return "Discord rejected the intents Vanguard asked for.";
        default:
            return nullptr;
    }
}

using Clock = std::chrono::steady_clock;

static long long msSince(Clock::time_point t) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count();
}

Gateway::Gateway(const Options& o, GatewayHandlers h) : o_(o), h_(std::move(h)), presence_(o.presence) {}

Gateway::~Gateway() {
    stop();
}

void Gateway::setState(const std::string& s, const std::string& detail) {
    {
        std::lock_guard<std::mutex> l(mu_);
        state_ = s;
    }
    if (h_.onState)
        h_.onState(s, detail);
}

bool Gateway::sendJson(const Json& j) {
    std::lock_guard<std::mutex> l(sendMu_);
    return ws_ && ws_->send(j.dump());
}

bool Gateway::setPresence(const Json& p) {
    Json full =
        jobj({{"since", Json()}, {"afk", false}, {"status", "online"}, {"activities", Json::array()}});
    for (const auto& k : p.keys())
        full[k] = p[k];
    {
        std::lock_guard<std::mutex> l(sendMu_);
        presence_ = full;
    }
    return sendJson(jobj({{"op", 3}, {"d", full}}));
}

bool Gateway::sleepInterruptible(int ms) {
    auto t0 = Clock::now();
    while (want_.load() && msSince(t0) < ms)
        sleepMs(std::min<long long>(20, ms - msSince(t0)));
    return want_.load();
}

void Gateway::start() {
    if (want_.exchange(true))
        return;
    tries_ = 0;
    if (th_.joinable())
        th_.join();
    th_ = std::thread([this] { run(); });
}

void Gateway::stop() {
    bool was = want_.exchange(false);
    if (th_.joinable())
        th_.join();
    {
        std::lock_guard<std::mutex> l(sendMu_);
        if (ws_) {
            ws_->close(1000);
            ws_.reset();
        }
    }
    sessionId_.clear();
    resumeUrl_.clear();
    seq_ = -1;
    if (was)
        setState("offline");
}

void Gateway::run() {
    std::mt19937 rng((unsigned)nowMs());
    while (want_.load()) {
        setState(tries_ ? "reconnecting" : "connecting");
        // Where to connect
        std::string url = resumeUrl_;
        if (url.empty()) {
            if (!o_.urlOverride.empty())
                url = o_.urlOverride;
            else {
                try {
                    url = o_.rest->call("GET", "/gateway/bot")["url"].asStr();
                } catch (const Cancelled&) {
                    break;
                } catch (const ApiError& e) {
                    if (h_.onLog)
                        h_.onLog(std::string("Couldn't ask Discord where to connect: ") + e.what());
                    if (e.status == 401) {
                        want_.store(false);
                        setState("offline", "bad token");
                        if (h_.onFatal)
                            h_.onFatal(4004, gatewayFatalText(4004));
                        break;
                    }
                }
            }
        }
        std::unique_ptr<WebSocket> ws;
        if (!url.empty()) {
            std::string err;
            while (!url.empty() && url.back() == '/')
                url.pop_back();
            ws = o_.net->openSocket(url + "/?v=10&encoding=json", err);
            if (!ws && h_.onLog)
                h_.onLog("Gateway connect failed: " + err);
        }
        if (!ws) {
            int wait = o_.backoffMs[std::min<size_t>((size_t)tries_, o_.backoffMs.size() - 1)];
            tries_++;
            setState("reconnecting", "retrying in " + std::to_string(wait / 1000) + "s");
            if (!sleepInterruptible(wait))
                break;
            continue;
        }
        {
            std::lock_guard<std::mutex> l(sendMu_);
            ws_ = std::move(ws);
        }

        // The connection
        bool acked = true, helloSeen = false, wantResumeNow = false, dropKeep = true, closedByPeer = false;
        long long interval = 0;
        auto nextBeat = Clock::now();
        auto lastBeat = Clock::now();
        auto identifyAt = Clock::time_point::max();
        int closeCode = 0;
        while (want_.load()) {
            std::string raw;
            int code = 0;
            WebSocket::Result r;
            {
                WebSocket* w;
                {
                    std::lock_guard<std::mutex> l(sendMu_);
                    w = ws_.get();
                }
                if (!w)
                    break;
                r = w->recv(raw, o_.recvMs, code);
            }
            if (r == WebSocket::Closed) {
                closeCode = code;
                closedByPeer = true;
                break;
            }
            if (r == WebSocket::Timeout) {
                // a real socket already waited; a fake one answers at once
                sleepMs(2);
            } else {
                std::string perr;
                Json m = Json::parse(raw, &perr);
                if (!perr.empty() || !m.isObj())
                    continue;
                if (m["s"].isInt())
                    seq_ = m["s"].asInt();
                long long op = m["op"].asInt();
                if (op == 10) {
                    interval = std::max(1000LL, m["d"]["heartbeat_interval"].asInt());
                    helloSeen = true;
                    acked = true;
                    nextBeat = Clock::now() +
                               std::chrono::milliseconds(
                                   (long long)(interval *
                                               (std::uniform_int_distribution<int>(0, 999)(rng) / 1000.0)));
                    identifyAt = Clock::now();
                } else if (op == 11) {
                    acked = true;
                    latency_.store(msSince(lastBeat));
                } else if (op == 1) {
                    sendJson(jobj({{"op", 1}, {"d", seq_ >= 0 ? Json(seq_) : Json()}}));
                } else if (op == 7) {
                    if (h_.onLog)
                        h_.onLog("Discord asked us to reconnect.");
                    wantResumeNow = true;
                    dropKeep = true;
                    break;
                } else if (op == 9) {
                    bool resumable = m["d"].asBool();
                    if (h_.onLog)
                        h_.onLog(std::string("Session ") +
                                 (resumable ? "can be resumed." : "is gone - logging in again."));
                    if (!resumable) {
                        sessionId_.clear();
                        resumeUrl_.clear();
                        seq_ = -1;
                    }
                    identifyAt = Clock::now() + std::chrono::milliseconds(200);
                } else if (op == 0) {
                    std::string t = m["t"].asStr();
                    if (t == "READY") {
                        sessionId_ = m["d"]["session_id"].asStr();
                        resumeUrl_ = m["d"]["resume_gateway_url"].asStr();
                        tries_ = 0;
                        setState("online");
                    } else if (t == "RESUMED") {
                        tries_ = 0;
                        setState("online");
                    }
                    if (h_.onDispatch)
                        h_.onDispatch(t, m["d"]);
                }
            }
            if (helloSeen) {
                if (Clock::now() >= identifyAt) {
                    identifyAt = Clock::time_point::max();
                    if (!sessionId_.empty() && seq_ >= 0)
                        sendJson(jobj(
                            {{"op", 6},
                             {"d", jobj({{"token", o_.token}, {"session_id", sessionId_}, {"seq", seq_}})}}));
                    else {
                        Json d =
                            jobj({{"token", o_.token},
                                  {"intents", o_.intents},
#ifdef _WIN32
                                  {"properties",
                                   jobj({{"os", "windows"}, {"browser", "vanguard"}, {"device", "vanguard"}})}
#else
                                  {"properties",
                                   jobj({{"os", "linux"}, {"browser", "vanguard"}, {"device", "vanguard"}})}
#endif
                            });
                        {
                            std::lock_guard<std::mutex> l(sendMu_);
                            if (presence_.isObj())
                                d["presence"] = presence_;
                        }
                        sendJson(jobj({{"op", 2}, {"d", d}}));
                    }
                }
                if (Clock::now() >= nextBeat) {
                    if (!acked) {
                        if (h_.onLog)
                            h_.onLog("Discord stopped answering - reconnecting.");
                        wantResumeNow = true;
                        dropKeep = true;
                        break;
                    }
                    acked = false;
                    lastBeat = Clock::now();
                    nextBeat = lastBeat + std::chrono::milliseconds(interval);
                    sendJson(jobj({{"op", 1}, {"d", seq_ >= 0 ? Json(seq_) : Json()}}));
                }
            }
        }
        {
            std::lock_guard<std::mutex> l(sendMu_);
            if (ws_) {
                ws_->close(1000);
                ws_.reset();
            }
        }
        if (!want_.load())
            break;
        (void)dropKeep;
        if (wantResumeNow) {
            tries_++;
            setState("reconnecting");
            if (!sleepInterruptible(300))
                break;
            continue;
        }
        if (closedByPeer) {
            if (closeCode == 4014) {
                want_.store(false);
                setState("offline", "intents");
                if (h_.onIntents)
                    h_.onIntents();
                break;
            }
            if (const char* f = gatewayFatalText(closeCode)) {
                want_.store(false);
                setState("offline", f);
                if (h_.onFatal)
                    h_.onFatal(closeCode, f);
                break;
            }
            if (closeCode == 4007 || closeCode == 4009) {
                sessionId_.clear();
                resumeUrl_.clear();
                seq_ = -1;
            }
            if (h_.onLog)
                h_.onLog("Connection to Discord closed (" + std::to_string(closeCode) + ") - reconnecting.");
            int wait = o_.backoffMs[std::min<size_t>((size_t)tries_, o_.backoffMs.size() - 1)];
            tries_++;
            setState("reconnecting", "retrying in " + std::to_string(wait / 1000) + "s");
            if (!sleepInterruptible(wait))
                break;
        }
    }
}

// namespace vg
}  // namespace vg
