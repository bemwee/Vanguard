// voice.h - one connection to a voice channel: Discord's voice server (WebSocket) and the sound itself (UDP).
// Only sends; Vanguard never listens to what people say.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "dave.h"
#include "net.h"

namespace vg {

// 20 ms of sound: that is one packet
constexpr int kSampleRate = 48000, kFrame = 960;

class VoiceConnection {
public:
    struct Options {
        Net* net = nullptr;
        std::string guildId, channelId, userId;
        // from VOICE_STATE_UPDATE and VOICE_SERVER_UPDATE
        std::string sessionId, token, endpoint;
        // waits for the voice server; the tests are less patient
        int recvMs = 100, retryMs = 1000;
        std::function<void(const std::string&)> log;
    };

    enum State {
        Connecting,
        Ready,
        // the session is over, but asking Discord for a new one helps
        Lost,
        // thrown out, or the channel is gone: don't come back
        Gone
    };

    explicit VoiceConnection(const Options& o);
    ~VoiceConnection();

    State state() const { return state_.load(); }

    // why it is Lost or Gone
    std::string why() const;

    /// one Opus packet of 20 ms. false = not connected, nothing was sent.
    bool send(const std::string& opus);
    /// call when the sound stops, or listeners hear a click
    void silence();

private:
    enum Next { Resume, Stop };

    void run();
    // one WebSocket, from connecting to closing
    Next session(bool resume);
    Next closed(int code);
    void onMessage(int op, const Json& d);
    bool openMedia(const Json& ready);
    void finish(State s, const std::string& why);
    void tell(const Json& j);
    void tell(const Dave::Replies& r);
    void speaking(bool on);
    // RTP header + encryption for the way to the voice server
    std::string seal(const std::string& payload);
    void log(const std::string& t);

    Options o_;
    Dave dave_;
    std::atomic<State> state_{Connecting};
    std::atomic<bool> quit_{false};
    mutable std::mutex mu_;
    std::string why_;

    // the socket is used by the connection thread and by whoever plays
    std::mutex wsMu_;
    std::unique_ptr<WebSocket> ws_;
    long long seqAck_ = -1;
    long long heartbeatMs_ = 0;

    std::mutex mediaMu_;
    std::unique_ptr<UdpSocket> udp_;
    std::string mode_, key_;
    uint32_t ssrc_ = 0, nonce_ = 0, timestamp_ = 0;
    uint16_t sequence_ = 0;
    bool speaking_ = false;
    std::thread th_;
};

}  // namespace vg
