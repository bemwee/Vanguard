// fake_voice.h - a voice server for the tests, with somebody listening in the channel. It speaks the real
// thing: MLS groups, end-to-end encryption, encrypted RTP packets. What the listener hears ends up in
// `heard`.
#pragma once
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "../src/core/audio.h"
#include "../src/core/json.h"
#include "../src/core/net.h"

namespace fake {
using namespace vg;

class Voice {
public:
    Voice(const std::string& channelId, const std::string& botId);
    ~Voice();

    std::unique_ptr<WebSocket> openSocket();
    std::unique_ptr<UdpSocket> openUdp();

    /// a second person comes in: everybody gets new keys
    void someoneJoins();
    /// a broken message about the group; the bot has to start over
    void sendRubbish();
    /// the line drops
    void hangUp(int code);

    // Set these before the bot connects
    // 0 = without end-to-end encryption
    int daveVersion = 1;
    // who makes the group: the bot, or the listener who was there first
    bool botMakesGroup = false;
    std::string mode = "aead_aes256_gcm_rtpsize";

    // What happened; lock mu to look at it
    std::recursive_mutex mu;
    std::vector<int16_t> heard;
    std::string error;
    int identified = 0, resumed = 0, packets = 0, silences = 0, unreadable = 0, invalid = 0, transitions = 0;
    int speaking = -1;
    Json identify, protocol;

private:
    friend struct VoiceWs;
    friend struct VoiceUdp;
    struct Mls;

    void onText(const Json& m);
    void onBinary(int op, const std::string& data);
    void onPacket(const std::string& p, std::deque<std::string>& answers);
    void onSound(const std::string& p);
    void tell(int op, const Json& d);
    void tellBinary(int op, const std::string& data);
    void makeGroup(const std::string& botKeyPackage);

    std::string channel_, bot_, key_;
    // message, is it binary
    std::deque<std::pair<std::string, bool>> out_;
    int close_ = 0, seq_ = 0, transition_ = 0, line_ = 0;
    long long lastSeq_ = -1, lastStamp_ = -1, lastCounter_ = -1;
    std::unique_ptr<Mls> mls_;
};

/// a tone, as long as you like
std::unique_ptr<AudioSource> tone(double hz, double sec);
/// how strong a tone is in there: 1 = nothing else
double purity(const std::vector<int16_t>& stereo, double hz);

}  // namespace fake
