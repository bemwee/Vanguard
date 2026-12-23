#include "fake_voice.h"
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>
#include <mls/messages.h>
#include <mls/state.h>
#include <openssl/aead.h>
#include <opus.h>
#define DAVE_STATIC
#include <dave/dave.h>
#include "../src/core/util.h"

namespace fake {
namespace {
using Bytes = std::vector<uint8_t>;
const uint32_t kSsrc = 4242;
const char* const kAlice = "21";
const char* const kBob = "22";

const uint8_t* u8(const std::string& s) {
    return reinterpret_cast<const uint8_t*>(s.data());
}

std::string str(const Bytes& b) {
    return std::string(b.begin(), b.end());
}

std::string be16(int v) {
    return std::string{(char)(v >> 8), (char)v};
}

uint32_t be(const std::string& s, size_t at, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++)
        v = (v << 8) | (unsigned char)s[at + (size_t)i];
    return v;
}

std::string took(uint8_t* p, size_t n) {
    std::string s(reinterpret_cast<const char*>(p), p ? n : 0);
    daveFree(p);
    return s;
}
}  // namespace

/// the keeper of the group (Discord), and the people in the channel
struct Voice::Mls {
    mlspp::CipherSuite suite{mlspp::CipherSuite::ID::P256_AES128GCM_SHA256_P256};
    mlspp::SignaturePrivateKey key = mlspp::SignaturePrivateKey::generate(suite);
    mlspp::bytes_ns::bytes group;
    std::string sender;
    DAVESessionHandle alice, bob = nullptr;
    DAVEDecryptorHandle ear;
    OpusDecoder* opus;
    uint32_t epoch = 0;

    explicit Mls(const std::string& channel) {
        uint64_t id = std::strtoull(channel.c_str(), nullptr, 10);
        Bytes g;
        for (int i = 7; i >= 0; i--)
            g.push_back((uint8_t)(id >> (i * 8)));
        group = g;
        mlspp::ExternalSender ex;
        ex.signature_key = key.public_key;
        ex.credential = mlspp::Credential::basic({0, 1, 1, 0});
        sender = str(mlspp::tls::marshal(ex));
        alice = person(kAlice, id);
        ear = daveDecryptorCreate();
        int err = 0;
        opus = opus_decoder_create(48000, 2, &err);
    }

    ~Mls() {
        daveSessionDestroy(alice);
        if (bob)
            daveSessionDestroy(bob);
        daveDecryptorDestroy(ear);
        opus_decoder_destroy(opus);
    }

    DAVESessionHandle person(const char* uid, uint64_t id) {
        DAVESessionHandle s = daveSessionCreate(nullptr, "", nullptr, nullptr);
        daveSessionInit(s, 1, id, uid);
        daveSessionSetExternalSender(s, u8(sender), sender.size());
        for (const char* other : {kAlice, kBob, "900"})
            daveSessionAddRecognizedUser(s, other);
        return s;
    }

    std::string keyPackage(DAVESessionHandle s) {
        uint8_t* p = nullptr;
        size_t n = 0;
        daveSessionGetMarshalledKeyPackage(s, &p, &n);
        return took(p, n);
    }

    std::string add(const std::string& package) {
        Bytes b(package.begin(), package.end());
        mlspp::Proposal p{mlspp::Add{mlspp::tls::get<mlspp::KeyPackage>(b)}};
        mlspp::tls::ostream out;
        out << false;
        out << std::vector<mlspp::MLSMessage>{mlspp::external_proposal(suite, group, epoch, p, 0, key)};
        return str(out.bytes());
    }

    std::string commit(DAVESessionHandle s, const std::string& proposals) {
        uint8_t* p = nullptr;
        size_t n = 0;
        daveSessionProcessProposals(s, u8(proposals), proposals.size(), &p, &n);
        return took(p, n);
    }

    static std::pair<std::string, std::string> split(const std::string& both) {
        mlspp::tls::istream in(Bytes(both.begin(), both.end()));
        mlspp::MLSMessage commit;
        in >> commit;
        mlspp::Welcome welcome;
        in >> welcome;
        return {str(mlspp::tls::marshal(commit)), str(mlspp::tls::marshal(welcome))};
    }

    static bool committed(DAVESessionHandle s, const std::string& c) {
        DAVECommitResultHandle r = daveSessionProcessCommit(s, u8(c), c.size());
        bool ok = r && !daveCommitResultIsFailed(r) && !daveCommitResultIsIgnored(r);
        daveCommitResultDestroy(r);
        return ok;
    }

    static bool welcomed(DAVESessionHandle s, const std::string& w) {
        DAVEWelcomeResultHandle r = daveSessionProcessWelcome(s, u8(w), w.size());
        if (r)
            daveWelcomeResultDestroy(r);
        return r != nullptr;
    }

    void listen() {
        DAVEKeyRatchetHandle k = daveSessionGetKeyRatchet(alice, "900");
        daveDecryptorTransitionToKeyRatchet(ear, k);
        daveKeyRatchetDestroy(k);
        epoch++;
    }
};

struct VoiceWs : WebSocket {
    Voice* v;
    int line;
    bool binary_ = false;

    explicit VoiceWs(Voice* voice) : v(voice), line(voice->line_) {}

    bool send(const std::string& t) override {
        std::lock_guard<std::recursive_mutex> l(v->mu);
        if (line == v->line_)
            v->onText(Json::parse(t));
        return line == v->line_;
    }

    bool sendBinary(const std::string& t) override {
        std::lock_guard<std::recursive_mutex> l(v->mu);
        if (line == v->line_)
            v->onBinary((unsigned char)t[0], t.substr(1));
        return line == v->line_;
    }

    Result recv(std::string& msg, int ms, int& code) override {
        for (int waited = 0; waited <= ms; waited++) {
            {
                std::lock_guard<std::recursive_mutex> l(v->mu);
                if (line != v->line_) {
                    code = 1006;
                    return Closed;
                }
                if (!v->out_.empty()) {
                    msg = v->out_.front().first;
                    binary_ = v->out_.front().second;
                    v->out_.pop_front();
                    return Message;
                }
                if (v->close_) {
                    code = v->close_;
                    v->close_ = 0;
                    v->line_++;
                    return Closed;
                }
            }
            sleepMs(1);
        }
        return Timeout;
    }

    void close(int) override {}

    bool binary() const override { return binary_; }
};

struct VoiceUdp : UdpSocket {
    Voice* v;
    std::deque<std::string> answers;

    explicit VoiceUdp(Voice* voice) : v(voice) {}

    bool send(const std::string& p) override {
        std::lock_guard<std::recursive_mutex> l(v->mu);
        v->onPacket(p, answers);
        return true;
    }

    bool recv(std::string& p, int ms) override {
        if (answers.empty()) {
            sleepMs(ms);
            return false;
        }
        p = answers.front();
        answers.pop_front();
        return true;
    }
};

Voice::Voice(const std::string& channelId, const std::string& botId) : channel_(channelId), bot_(botId) {
    // the library prints everything it does otherwise
    daveSetLogSinkCallback([](DAVELoggingSeverity, const char*, int, const char*) {});
    mls_.reset(new Mls(channelId));
}

Voice::~Voice() = default;

std::unique_ptr<WebSocket> Voice::openSocket() {
    std::lock_guard<std::recursive_mutex> l(mu);
    line_++;
    out_.clear();
    tell(8, jobj({{"heartbeat_interval", 500}, {"v", 8}}));
    return std::unique_ptr<WebSocket>(new VoiceWs(this));
}

std::unique_ptr<UdpSocket> Voice::openUdp() {
    return std::unique_ptr<UdpSocket>(new VoiceUdp(this));
}

void Voice::tell(int op, const Json& d) {
    out_.push_back({jobj({{"op", op}, {"d", d}, {"seq", ++seq_}}).dump(), false});
}

void Voice::tellBinary(int op, const std::string& data) {
    out_.push_back({be16(++seq_) + (char)op + data, true});
}

void Voice::hangUp(int code) {
    std::lock_guard<std::recursive_mutex> l(mu);
    close_ = code;
}

void Voice::onText(const Json& m) {
    const Json& d = m["d"];
    switch (m["op"].asInt()) {
        case 0:
            identified++;
            identify = d;
            // a new session starts with a new group
            mls_.reset(new Mls(channel_));
            lastSeq_ = lastStamp_ = lastCounter_ = -1;
            tell(2, jobj({{"ssrc", kSsrc},
                          {"ip", "127.0.0.1"},
                          {"port", 5000},
                          {"modes", jarr({"xsalsa20_poly1305", mode})}}));
            break;
        case 1: {
            protocol = d;
            key_ = randomBytes(32);
            Json k = Json::array();
            for (unsigned char c : key_)
                k.push((int)c);
            tell(4, jobj({{"mode", mode}, {"secret_key", k}, {"dave_protocol_version", daveVersion}}));
            tell(11, jobj({{"user_ids", jarr({kAlice})}}));
            if (daveVersion)
                tellBinary(25, mls_->sender);
            else
                daveDecryptorTransitionToPassthroughMode(mls_->ear, true);
            break;
        }
        case 3:
            out_.push_back({jobj({{"op", 6}, {"d", jobj({{"t", d["t"]}})}}).dump(), false});
            break;
        case 5:
            speaking = (int)d["speaking"].asInt();
            break;
        case 7:
            resumed++;
            tell(9, Json());
            break;
        case 23:
            transitions++;
            tell(22, jobj({{"transition_id", d["transition_id"]}}));
            break;
        case 31:
            invalid++;
            break;
        default:
            break;
    }
}

void Voice::onBinary(int op, const std::string& data) {
    if (op == 26) {
        makeGroup(data);
    } else if (op == 28 && botMakesGroup && mls_->epoch == 0) {
        auto cw = Mls::split(data);
        if (!Mls::welcomed(mls_->alice, cw.second))
            error = "the listener can't use the bot's welcome";
        mls_->listen();
        // the first group counts at once
        tellBinary(29, be16(0) + cw.first);
    }
}

void Voice::makeGroup(const std::string& bot) {
    if (mls_->epoch) {
        // it started over: so does the listener
        mls_.reset(new Mls(channel_));
        tellBinary(25, mls_->sender);
    }
    if (botMakesGroup) {
        tellBinary(27, mls_->add(mls_->keyPackage(mls_->alice)));
        return;
    }
    auto cw = Mls::split(mls_->commit(mls_->alice, mls_->add(bot)));
    if (!Mls::committed(mls_->alice, cw.first))
        error = "the listener can't use its own commit";
    mls_->listen();
    tellBinary(30, be16(++transition_) + cw.second);
}

void Voice::someoneJoins() {
    std::lock_guard<std::recursive_mutex> l(mu);
    mls_->bob = mls_->person(kBob, std::strtoull(channel_.c_str(), nullptr, 10));
    std::string add = mls_->add(mls_->keyPackage(mls_->bob));
    tell(11, jobj({{"user_ids", jarr({kBob})}}));
    tellBinary(27, add);
    auto cw = Mls::split(mls_->commit(mls_->alice, add));
    if (!Mls::committed(mls_->alice, cw.first) || !Mls::welcomed(mls_->bob, cw.second))
        error = "the others can't change the group";
    mls_->listen();
    tellBinary(29, be16(++transition_) + cw.first);
}

void Voice::sendRubbish() {
    std::lock_guard<std::recursive_mutex> l(mu);
    tellBinary(30, be16(++transition_) + "this is no welcome");
}

void Voice::onPacket(const std::string& p, std::deque<std::string>& answers) {
    if (p.size() == 74 && be(p, 0, 2) == 1) {
        if (be(p, 2, 2) != 70 || be(p, 4, 4) != kSsrc)
            error = "wrong question for the address";
        std::string a = be16(2) + be16(70) + p.substr(4, 4) + "203.0.113.7";
        a.resize(72, '\0');
        answers.push_back(a + be16(51234));
        return;
    }
    onSound(p);
}

void Voice::onSound(const std::string& p) {
    packets++;
    if (p.size() < 12 + 16 + 4 || be(p, 0, 2) != 0x8078 || be(p, 8, 4) != kSsrc) {
        error = "not a sound packet";
        return;
    }
    long long seq = be(p, 2, 2), stamp = be(p, 4, 4), counter = be(p, p.size() - 4, 4);
    if (lastSeq_ >= 0 && seq != ((lastSeq_ + 1) & 0xFFFF))
        error = "packets out of order";
    if (lastStamp_ >= 0 && (uint32_t)(stamp - lastStamp_) % 960 != 0)
        error = "the clock jumps";
    if (counter <= lastCounter_)
        error = "a nonce was used twice";
    lastSeq_ = seq;
    lastStamp_ = stamp;
    lastCounter_ = counter;

    const EVP_AEAD* aead =
        mode == "aead_aes256_gcm_rtpsize" ? EVP_aead_aes_256_gcm() : EVP_aead_xchacha20_poly1305();
    std::string nonce = p.substr(p.size() - 4), body = p.substr(12, p.size() - 16);
    nonce.resize(EVP_AEAD_nonce_length(aead), '\0');
    Bytes plain(body.size());
    size_t n = 0;
    EVP_AEAD_CTX* ctx = EVP_AEAD_CTX_new(aead, u8(key_), key_.size(), 16);
    bool ok = EVP_AEAD_CTX_open(ctx, plain.data(), &n, plain.size(), u8(nonce), nonce.size(), u8(body),
                                body.size(), u8(p), 12);
    EVP_AEAD_CTX_free(ctx);
    if (!ok) {
        error = "the server can't read a packet";
        return;
    }
    if (n == 3 && plain[0] == 0xF8 && plain[1] == 0xFF && plain[2] == 0xFE) {
        silences++;
        return;
    }
    Bytes frame(daveDecryptorGetMaxPlaintextByteSize(mls_->ear, DAVE_MEDIA_TYPE_AUDIO, n));
    size_t size = 0;
    if (daveDecryptorDecrypt(mls_->ear, DAVE_MEDIA_TYPE_AUDIO, plain.data(), n, frame.data(), frame.size(),
                             &size) != DAVE_DECRYPTOR_RESULT_CODE_SUCCESS) {
        unreadable++;
        return;
    }
    int16_t pcm[960 * 2];
    if (opus_decode(mls_->opus, frame.data(), (int)size, pcm, 960, 0) != 960)
        error = "that is not 20 ms of sound";
    else
        heard.insert(heard.end(), pcm, pcm + 960 * 2);
}

// Sound
namespace {
struct Tone : AudioSource {
    double hz;
    long long at = 0, end;

    Tone(double h, double sec) : hz(h), end((long long)(sec * 48000)) {}

    size_t read(int16_t* out, size_t frames) override {
        size_t n = 0;
        for (; n < frames && at < end; n++, at++) {
            int16_t v = (int16_t)(12000 * std::sin(2 * 3.14159265358979 * hz * (double)at / 48000));
            out[n * 2] = out[n * 2 + 1] = v;
        }
        return n;
    }

    double length() const override { return (double)end / 48000; }
};
}  // namespace

std::unique_ptr<AudioSource> tone(double hz, double sec) {
    return std::unique_ptr<AudioSource>(new Tone(hz, sec));
}

double purity(const std::vector<int16_t>& s, double hz) {
    double re = 0, im = 0, all = 0;
    size_t n = s.size() / 2;
    for (size_t i = 0; i < n; i++) {
        double v = s[i * 2], a = 2 * 3.14159265358979 * hz * (double)i / 48000;
        re += v * std::cos(a);
        im += v * std::sin(a);
        all += v * v;
    }
    return all > 0 ? 2 * (re * re + im * im) / ((double)n * all) : 0;
}

}  // namespace fake
