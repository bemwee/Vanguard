#include "dave.h"
#include <algorithm>
#include <cstdlib>
#define DAVE_STATIC
#include <dave/dave.h>

namespace vg {

namespace {
enum {
    CLIENTS_CONNECT = 11,
    CLIENT_DISCONNECT = 13,
    PREPARE_TRANSITION = 21,
    EXECUTE_TRANSITION = 22,
    TRANSITION_READY = 23,
    PREPARE_EPOCH = 24,
    EXTERNAL_SENDER = 25,
    KEY_PACKAGE = 26,
    PROPOSALS = 27,
    COMMIT_WELCOME = 28,
    ANNOUNCE_COMMIT = 29,
    WELCOME = 30,
    INVALID_COMMIT_WELCOME = 31
};

const uint8_t* bytes(const std::string& s) {
    return reinterpret_cast<const uint8_t*>(s.data());
}

/// takes over a buffer the library handed out
std::string take(uint8_t* p, size_t n) {
    std::string s(reinterpret_cast<const char*>(p), p ? n : 0);
    daveFree(p);
    return s;
}

// the library is chatty, and it has nothing to say that a person could act on
void silent(DAVELoggingSeverity, const char*, int, const char*) {}
}  // namespace

struct Dave::Handles {
    DAVESessionHandle session = nullptr;
    DAVEEncryptorHandle enc = nullptr;

    ~Handles() {
        if (enc)
            daveEncryptorDestroy(enc);
        if (session)
            daveSessionDestroy(session);
    }
};

int Dave::version() {
    return daveMaxSupportedProtocolVersion();
}

Dave::Dave(const std::string& channelId, const std::string& selfId)
    : h_(new Handles), selfId_(selfId), group_(std::strtoull(channelId.c_str(), nullptr, 10)) {
    daveSetLogSinkCallback(silent);
    h_->session = daveSessionCreate(nullptr, "", nullptr, nullptr);
    h_->enc = daveEncryptorCreate();
}

Dave::~Dave() = default;

Dave::Reply Dave::keyPackage() {
    uint8_t* p = nullptr;
    size_t n = 0;
    daveSessionGetMarshalledKeyPackage(h_->session, &p, &n);
    Reply r;
    r.op = KEY_PACKAGE;
    r.data = take(p, n);
    return r;
}

Dave::Replies Dave::start(int protocolVersion) {
    version_ = protocolVersion;
    if (protocolVersion <= 0) {
        useKeys(0);
        return {};
    }
    daveSessionInit(h_->session, (uint16_t)protocolVersion, group_, selfId_.c_str());
    return {keyPackage()};
}

void Dave::useKeys(int protocolVersion) {
    std::lock_guard<std::mutex> l(encMu_);
    if (protocolVersion <= 0) {
        daveEncryptorSetPassthroughMode(h_->enc, true);
        return;
    }
    DAVEKeyRatchetHandle k = daveSessionGetKeyRatchet(h_->session, selfId_.c_str());
    if (k) {
        daveEncryptorSetKeyRatchet(h_->enc, k);
        daveKeyRatchetDestroy(k);
    }
    daveEncryptorSetPassthroughMode(h_->enc, false);
}

/// transition 0 happens at once; the others wait until everybody in the channel is ready
void Dave::prepare(int transition, int protocolVersion) {
    if (transition == 0)
        useKeys(protocolVersion);
    else
        pending_[transition] = protocolVersion;
}

void Dave::execute(int transition) {
    auto it = pending_.find(transition);
    if (it == pending_.end())
        return;
    int v = it->second;
    pending_.erase(it);
    if (v == 0)
        daveSessionReset(h_->session);
    version_ = v;
    useKeys(v);
}

static Dave::Reply ready(int transition) {
    Dave::Reply r;
    r.json = jobj({{"op", TRANSITION_READY}, {"d", jobj({{"transition_id", transition}})}});
    return r;
}

/// the group's state makes no sense to us: tell the server and join again as a new member
Dave::Replies Dave::startOver(int transition) {
    Reply bad;
    bad.json = jobj({{"op", INVALID_COMMIT_WELCOME}, {"d", jobj({{"transition_id", transition}})}});
    Replies out = {bad};
    for (Reply& r : start(std::max(1, version_)))
        out.push_back(r);
    return out;
}

Dave::Replies Dave::onJson(int op, const Json& d) {
    int transition = (int)d["transition_id"].asInt();
    switch (op) {
        case CLIENTS_CONNECT:
            for (const Json& u : d["user_ids"].arr())
                daveSessionAddRecognizedUser(h_->session, u.text().c_str());
            break;
        case CLIENT_DISCONNECT:
            daveSessionRemoveRecognizedUser(h_->session, d["user_id"].text().c_str());
            break;
        case PREPARE_TRANSITION:
            prepare(transition, (int)d["protocol_version"].asInt());
            if (transition != 0)
                return {ready(transition)};
            break;
        case EXECUTE_TRANSITION:
            execute(transition);
            break;
        case PREPARE_EPOCH:
            // epoch 1 is a new group
            if (d["epoch"].text() == "1")
                return start((int)d["protocol_version"].asInt());
            break;
        default:
            break;
    }
    return {};
}

Dave::Replies Dave::onBinary(int op, const std::string& p) {
    if (op == EXTERNAL_SENDER) {
        daveSessionSetExternalSender(h_->session, bytes(p), p.size());
        return {};
    }
    if (op == PROPOSALS) {
        uint8_t* out = nullptr;
        size_t n = 0;
        daveSessionProcessProposals(h_->session, bytes(p), p.size(), &out, &n);
        Reply r;
        r.op = COMMIT_WELCOME;
        r.data = take(out, n);
        return r.data.empty() ? Replies{} : Replies{r};
    }
    if ((op != ANNOUNCE_COMMIT && op != WELCOME) || p.size() < 2)
        return {};
    int transition = ((unsigned char)p[0] << 8) | (unsigned char)p[1];
    const std::string body = p.substr(2);
    bool joined;
    if (op == WELCOME) {
        DAVEWelcomeResultHandle w = daveSessionProcessWelcome(h_->session, bytes(body), body.size());
        joined = w != nullptr;
        if (w)
            daveWelcomeResultDestroy(w);
    } else {
        DAVECommitResultHandle c = daveSessionProcessCommit(h_->session, bytes(body), body.size());
        bool ignored = c && daveCommitResultIsIgnored(c);
        joined = c && !daveCommitResultIsFailed(c);
        if (c)
            daveCommitResultDestroy(c);
        if (ignored)
            return {};
    }
    if (!joined)
        return startOver(transition);
    prepare(transition, daveSessionGetProtocolVersion(h_->session));
    return transition ? Replies{ready(transition)} : Replies{};
}

bool Dave::encrypt(uint32_t ssrc, const std::string& opus, std::string& out) {
    std::lock_guard<std::mutex> l(encMu_);
    daveEncryptorAssignSsrcToCodec(h_->enc, ssrc, DAVE_CODEC_OPUS);
    out.resize(daveEncryptorGetMaxCiphertextByteSize(h_->enc, DAVE_MEDIA_TYPE_AUDIO, opus.size()));
    size_t n = 0;
    if (daveEncryptorEncrypt(h_->enc, DAVE_MEDIA_TYPE_AUDIO, ssrc, bytes(opus), opus.size(),
                             reinterpret_cast<uint8_t*>(&out[0]), out.size(),
                             &n) != DAVE_ENCRYPTOR_RESULT_CODE_SUCCESS)
        return false;
    out.resize(n);
    return true;
}

}  // namespace vg
