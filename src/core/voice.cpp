#include "voice.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <vector>
#include <openssl/aead.h>
#include "util.h"

namespace vg {

using Clock = std::chrono::steady_clock;

namespace {
enum {
    IDENTIFY = 0,
    SELECT_PROTOCOL = 1,
    READY = 2,
    HEARTBEAT = 3,
    SESSION_DESCRIPTION = 4,
    SPEAKING = 5,
    HEARTBEAT_ACK = 6,
    RESUME = 7,
    HELLO = 8,
    RESUMED = 9,
    MEDIA_SINK_WANTS = 15
};

// how packets are encrypted on the way to the voice server, best first
const char* const kModes[] = {"aead_aes256_gcm_rtpsize", "aead_xchacha20_poly1305_rtpsize"};
const size_t kRtpHeader = 12, kTag = 16;

const std::string kSilence = "\xF8\xFF\xFE";

void put16(std::string& s, uint16_t v) {
    s += (char)(v >> 8);
    s += (char)v;
}

void put32(std::string& s, uint32_t v) {
    put16(s, (uint16_t)(v >> 16));
    put16(s, (uint16_t)v);
}

uint16_t get16(const std::string& s, size_t at) {
    return (uint16_t)(((unsigned char)s[at] << 8) | (unsigned char)s[at + 1]);
}

uint32_t random32() {
    std::string r = randomBytes(4);
    uint32_t v;
    std::memcpy(&v, r.data(), sizeof v);
    return v;
}

/// asks the voice server which address and port our packets come from (the router changes both)
bool discoverAddress(UdpSocket& udp, uint32_t ssrc, std::string& address, int& port) {
    std::string ask;
    put16(ask, 1);
    put16(ask, 70);
    put32(ask, ssrc);
    ask.append(66, '\0');
    for (int tries = 0; tries < 5; tries++) {
        std::string answer;
        if (!udp.send(ask))
            return false;
        while (udp.recv(answer, 1000)) {
            if (answer.size() < 74 || get16(answer, 0) != 2)
                continue;
            address = answer.substr(8, 64).c_str();
            port = get16(answer, 72);
            return !address.empty();
        }
    }
    return false;
}
}  // namespace

VoiceConnection::VoiceConnection(const Options& o)
    : o_(o), dave_(o.channelId, o.userId), timestamp_(random32()), sequence_((uint16_t)random32()) {
    th_ = std::thread([this] { run(); });
}

VoiceConnection::~VoiceConnection() {
    quit_ = true;
    if (th_.joinable())
        th_.join();
}

std::string VoiceConnection::why() const {
    std::lock_guard<std::mutex> l(mu_);
    return why_;
}

void VoiceConnection::log(const std::string& t) {
    if (o_.log)
        o_.log(t);
}

void VoiceConnection::finish(State s, const std::string& why) {
    std::lock_guard<std::mutex> l(mu_);
    if (state_ == Lost || state_ == Gone)
        return;
    why_ = why;
    state_ = s;
}

void VoiceConnection::tell(const Json& j) {
    std::lock_guard<std::mutex> l(wsMu_);
    if (ws_)
        ws_->send(j.dump());
}

void VoiceConnection::tell(const Dave::Replies& replies) {
    for (const Dave::Reply& r : replies) {
        if (r.json.isObj()) {
            tell(r.json);
            continue;
        }
        std::lock_guard<std::mutex> l(wsMu_);
        if (ws_)
            ws_->sendBinary(std::string(1, (char)r.op) + r.data);
    }
}

void VoiceConnection::run() {
    bool resume = false;
    // a line that keeps breaking is given up, and the player asks for a new session
    for (int tries = 0; tries < 4 && !quit_; tries++) {
        Next n = session(resume);
        {
            std::lock_guard<std::mutex> l(wsMu_);
            if (ws_)
                ws_->close(1000);
            ws_.reset();
        }
        if (n == Stop || quit_)
            return;
        resume = !key_.empty();
        state_ = Connecting;
        for (int waited = 0; waited < o_.retryMs && !quit_; waited += 20)
            sleepMs(20);
    }
    finish(Lost, "The voice connection kept breaking.");
}

VoiceConnection::Next VoiceConnection::session(bool resume) {
    std::string err;
    std::unique_ptr<WebSocket> ws = o_.net->openSocket("wss://" + o_.endpoint + "/?v=8", err);
    if (!ws) {
        log("Couldn't reach the voice server: " + err);
        return Resume;
    }
    WebSocket* w = ws.get();
    {
        std::lock_guard<std::mutex> l(wsMu_);
        ws_ = std::move(ws);
    }
    if (resume)
        tell(jobj({{"op", RESUME},
                   {"d", jobj({{"server_id", o_.guildId},
                               {"session_id", o_.sessionId},
                               {"token", o_.token},
                               {"seq_ack", seqAck_}})}}));
    else
        tell(jobj({{"op", IDENTIFY},
                   {"d", jobj({{"server_id", o_.guildId},
                               {"user_id", o_.userId},
                               {"session_id", o_.sessionId},
                               {"token", o_.token},
                               {"max_dave_protocol_version", Dave::version()}})}}));

    heartbeatMs_ = 0;
    const Clock::time_point opened = Clock::now();
    Clock::time_point nextBeat = opened;
    int unanswered = 0;
    while (!quit_) {
        std::string raw;
        int code = 0;
        WebSocket::Result r = w->recv(raw, o_.recvMs, code);
        if (r == WebSocket::Closed)
            return closed(code);
        if (r == WebSocket::Message && w->binary()) {
            // two bytes sequence number, one byte opcode
            if (raw.size() >= 3) {
                seqAck_ = get16(raw, 0);
                tell(dave_.onBinary((unsigned char)raw[2], raw.substr(3)));
            }
        } else if (r == WebSocket::Message) {
            Json m = Json::parse(raw);
            if (m["seq"].isInt())
                seqAck_ = m["seq"].asInt();
            int op = (int)m["op"].asInt(-1);
            if (op == HEARTBEAT_ACK)
                unanswered = 0;
            else
                onMessage(op, m["d"]);
        }
        if (state_ == Lost || state_ == Gone)
            return Stop;
        Clock::time_point now = Clock::now();
        if (heartbeatMs_ > 0 && now >= nextBeat) {
            if (unanswered >= 3) {
                log("The voice server stopped answering - reconnecting.");
                return Resume;
            }
            unanswered++;
            nextBeat = now + std::chrono::milliseconds(heartbeatMs_);
            tell(jobj({{"op", HEARTBEAT}, {"d", jobj({{"t", nowMs()}, {"seq_ack", seqAck_}})}}));
        }
        if (state_ != Ready && now - opened > std::chrono::seconds(20)) {
            log("The voice server didn't finish connecting.");
            return Resume;
        }
    }
    return Stop;
}

VoiceConnection::Next VoiceConnection::closed(int code) {
    if (quit_)
        return Stop;
    switch (code) {
        // moved, kicked, or the channel was deleted
        case 4014:
        case 4021:
        case 4022:
            finish(Gone, "Discord disconnected the bot from the voice channel.");
            return Stop;
        case 4017:
            finish(Gone, "Discord refused the encryption of this Vanguard version. Please update.");
            return Stop;
        // this session can't be continued
        case 4003:
        case 4004:
        case 4005:
        case 4006:
        case 4009:
        case 4011:
            finish(Lost, "The voice session ended (" + std::to_string(code) + ").");
            return Stop;
        default:
            log("The voice connection closed (" + std::to_string(code) + ") - reconnecting.");
            return Resume;
    }
}

void VoiceConnection::onMessage(int op, const Json& d) {
    switch (op) {
        case HELLO:
            heartbeatMs_ = std::max(500LL, d["heartbeat_interval"].asInt());
            break;
        case READY:
            if (!openMedia(d))
                finish(Lost, "The voice server can't be reached. A firewall may be blocking UDP.");
            break;
        case SESSION_DESCRIPTION: {
            {
                std::lock_guard<std::mutex> l(mediaMu_);
                key_.clear();
                for (const Json& b : d["secret_key"].arr())
                    key_ += (char)b.asInt();
                nonce_ = 0;
            }
            // nobody's microphone is wanted here
            tell(jobj({{"op", MEDIA_SINK_WANTS}, {"d", jobj({{"any", 0}})}}));
            tell(dave_.start((int)d["dave_protocol_version"].asInt()));
            state_ = Ready;
            break;
        }
        case RESUMED: {
            {
                std::lock_guard<std::mutex> l(mediaMu_);
                speaking_ = false;
            }
            state_ = Ready;
            break;
        }
        default:
            tell(dave_.onJson(op, d));
    }
}

bool VoiceConnection::openMedia(const Json& d) {
    std::string err, address;
    int port = 0;
    std::unique_ptr<UdpSocket> udp = o_.net->openUdp(d["ip"].asStr(), (int)d["port"].asInt(), err);
    uint32_t ssrc = (uint32_t)d["ssrc"].asInt();
    if (!udp || !discoverAddress(*udp, ssrc, address, port)) {
        log("No sound can be sent: " + (err.empty() ? std::string("the voice server doesn't answer") : err));
        return false;
    }
    std::string mode;
    for (const char* m : kModes)
        for (const Json& offered : d["modes"].arr())
            if (mode.empty() && offered.asStr() == m)
                mode = m;
    if (mode.empty()) {
        log("The voice server offers no encryption Vanguard knows.");
        return false;
    }
    {
        std::lock_guard<std::mutex> l(mediaMu_);
        udp_ = std::move(udp);
        ssrc_ = ssrc;
        mode_ = mode;
        speaking_ = false;
    }
    tell(jobj({{"op", SELECT_PROTOCOL},
               {"d", jobj({{"protocol", "udp"},
                           {"data", jobj({{"address", address}, {"port", port}, {"mode", mode}})}})}}));
    return true;
}

void VoiceConnection::speaking(bool on) {
    if (speaking_ == on)
        return;
    speaking_ = on;
    tell(jobj({{"op", SPEAKING}, {"d", jobj({{"speaking", on ? 1 : 0}, {"delay", 0}, {"ssrc", ssrc_}})}}));
}

std::string VoiceConnection::seal(const std::string& payload) {
    std::string packet = "\x80\x78";
    put16(packet, sequence_++);
    put32(packet, timestamp_);
    put32(packet, ssrc_);
    timestamp_ += kFrame;

    const EVP_AEAD* aead = mode_ == kModes[0] ? EVP_aead_aes_256_gcm() : EVP_aead_xchacha20_poly1305();
    if (key_.size() != EVP_AEAD_key_length(aead))
        return "";
    // the counter goes along at the end of the packet, the rest of the nonce is zero
    std::string counter;
    put32(counter, nonce_++);
    std::string nonce = counter;
    nonce.resize(EVP_AEAD_nonce_length(aead), '\0');

    auto u8 = [](const std::string& s) {
        return reinterpret_cast<const uint8_t*>(s.data());
    };
    std::vector<uint8_t> out(payload.size() + kTag);
    size_t n = 0;
    EVP_AEAD_CTX* ctx = EVP_AEAD_CTX_new(aead, u8(key_), key_.size(), kTag);
    bool ok = ctx && EVP_AEAD_CTX_seal(ctx, out.data(), &n, out.size(), u8(nonce), nonce.size(), u8(payload),
                                       payload.size(), u8(packet), kRtpHeader);
    EVP_AEAD_CTX_free(ctx);
    if (!ok)
        return "";
    packet.append(reinterpret_cast<const char*>(out.data()), n);
    return packet + counter;
}

bool VoiceConnection::send(const std::string& opus) {
    if (state_ != Ready)
        return false;
    std::lock_guard<std::mutex> l(mediaMu_);
    if (!udp_)
        return false;
    std::string frame;
    // alone in the channel there is no key yet, and nobody to hear it either
    if (!dave_.encrypt(ssrc_, opus, frame)) {
        timestamp_ += kFrame;
        return true;
    }
    speaking(true);
    std::string packet = seal(frame);
    return !packet.empty() && udp_->send(packet);
}

void VoiceConnection::silence() {
    std::lock_guard<std::mutex> l(mediaMu_);
    if (state_ != Ready || !udp_ || !speaking_)
        return;
    for (int i = 0; i < 5; i++)
        udp_->send(seal(kSilence));
    speaking(false);
}

}  // namespace vg
