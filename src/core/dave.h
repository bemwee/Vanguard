// dave.h - DAVE, Discord's end-to-end encryption for voice channels. Discord only lets bots into a voice
// channel that speak it. The hard part (keys, MLS) is Discord's own library in third_party/voice; this is the
// conversation with the voice server around it.
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "json.h"

namespace vg {

class Dave {
public:
    /// a message for the voice server: either JSON, or an opcode with raw bytes
    struct Reply {
        Json json;
        int op = 0;
        std::string data;
    };

    using Replies = std::vector<Reply>;

    // the newest version this library speaks
    static int version();

    Dave(const std::string& channelId, const std::string& selfId);
    ~Dave();
    Dave(const Dave&) = delete;
    Dave& operator=(const Dave&) = delete;

    /// the voice server has chosen a version; 0 = no end-to-end encryption
    Replies start(int protocolVersion);
    /// a JSON message with one of DAVE's opcodes, or somebody coming and going
    Replies onJson(int op, const Json& d);
    /// a binary message, without the sequence number and the opcode in front of it
    Replies onBinary(int op, const std::string& payload);

    /// false = this packet can't be sent yet, there is no key
    bool encrypt(uint32_t ssrc, const std::string& opus, std::string& out);

private:
    void prepare(int transition, int protocolVersion);
    void execute(int transition);
    // from now on packets are encrypted with what the group has agreed on
    void useKeys(int protocolVersion);
    Reply keyPackage();
    Replies startOver(int transition);
    struct Handles;
    std::unique_ptr<Handles> h_;
    std::string selfId_;
    uint64_t group_ = 0;
    int version_ = 0;
    // transition -> the version it leads to
    std::map<int, int> pending_;
    // the sound is encrypted on another thread
    std::mutex encMu_;
};

}  // namespace vg
