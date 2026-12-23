#include "license.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cctype>
#include "crypto.h"

namespace vg {
namespace license {

const char* const kPublicKeyHex = "70c31891495df2143cc26f1fe5e7b15596fb45014442e2aba200dbe3c1955e95";
static const char kPrefix[] = "VNGD";
// >BBBII = 1+1+1+4+4
static const size_t kPayload = 11, kTag = 8;

static const char* const kAlpha = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

static std::string b32encode(const std::string& raw) {
    std::string out;
    uint32_t buf = 0;
    int bits = 0;
    for (unsigned char c : raw) {
        buf = (buf << 8) | c;
        bits += 8;
        while (bits >= 5) {
            out += kAlpha[(buf >> (bits - 5)) & 31];
            bits -= 5;
        }
    }
    if (bits > 0)
        out += kAlpha[(buf << (5 - bits)) & 31];
    return out;
}

static bool b32decode(const std::string& text, std::string& out) {
    out.clear();
    uint32_t buf = 0;
    int bits = 0;
    for (char ch : text) {
        int v = -1;
        if (ch >= 'A' && ch <= 'Z')
            v = ch - 'A';
        else if (ch >= '2' && ch <= '7')
            v = ch - '2' + 26;
        if (v < 0)
            return false;
        buf = (buf << 5) | (uint32_t)v;
        bits += 5;
        if (bits >= 8) {
            out += (char)((buf >> (bits - 8)) & 0xFF);
            bits -= 8;
        }
    }
    // leftover bits are padding
    return true;
}

std::string formatKey(const std::string& raw) {
    std::string b = b32encode(raw), out = kPrefix;
    for (size_t i = 0; i < b.size(); i += 6)
        out += "-" + b.substr(i, 6);
    return out;
}

std::string decodeKey(const std::string& key) {
    std::string k;
    for (unsigned char c : key) {
        if (!isspace(c))
            k += (char)toupper(c);
    }
    if (k.compare(0, 5, std::string(kPrefix) + "-") != 0)
        throw UserError("That doesn't look like a Vanguard key (it should start with VNGD-).");
    std::string b;
    for (size_t i = 5; i < k.size(); i++) {
        if (k[i] != '-')
            b += k[i];
    }
    std::string raw;
    if (!b32decode(b, raw))
        throw UserError("The key has a typo in it.");
    return raw;
}

bool isHex64(const std::string& s) {
    if (s.size() != 64)
        return false;
    for (unsigned char c : s) {
        if (!isxdigit(c))
            return false;
    }
    return true;
}

static std::string seedOf(const std::string& hex) {
    std::string t = trim(hex), seed;
    if (!isHex64(t) || !hexDecode(t, seed))
        throw UserError("The signing key must be 64 letters/digits (0-9, a-f).");
    return seed;
}

std::string publicKeyOf(const std::string& privateKeyHex) {
    return hexEncode(ed25519PublicKey(seedOf(privateKeyHex)));
}

static void putBE32(std::string& s, uint32_t v) {
    for (int i = 3; i >= 0; i--)
        s += (char)((v >> (8 * i)) & 0xFF);
}

static uint32_t getBE32(const std::string& s, size_t at) {
    uint32_t v = 0;
    for (int i = 0; i < 4; i++)
        v = (v << 8) | (unsigned char)s[at + (size_t)i];
    return v;
}

KeyInfo peek(const std::string& key, const std::string& publicKeyHex) {
    return verify(key, 0, -1, publicKeyHex);
}

KeyInfo verify(const std::string& key, double now, double activatedAt, const std::string& publicKeyHex) {
    std::string raw = decodeKey(key);
    const bool bound = raw.size() == kPayload + kTag + 64;
    if (raw.size() != kPayload + 64 && !bound)
        throw UserError("The key is incomplete \xE2\x80\x94 copy the whole thing.");
    std::string payload = raw.substr(0, raw.size() - 64), sig = raw.substr(raw.size() - 64), pub;
    if (!hexDecode(publicKeyHex, pub) || pub.size() != 32 || !ed25519Verify(payload, sig, pub))
        throw UserError("This key is not valid.");
    int ver = (unsigned char)payload[0], tier = (unsigned char)payload[1], role = (unsigned char)payload[2];
    if (bound != (ver == 3))
        throw UserError("This key is not valid.");
    uint32_t exp = getBE32(payload, 3), kid = getBE32(payload, 7);
    if (now < 0)
        now = nowSec();
    KeyInfo info;
    info.tier = tier == 1 ? "Premium" : "Free";
    info.role = role == 2 ? "founder" : role == 1 ? "cofounder" : "member";
    info.expires = exp;
    info.keyId = kid;
    info.lifetime = exp == 0;
    if (bound)
        info.machine = payload.substr(kPayload);
    info.title = roleTitle(info.role);
    long long expires = exp;
    // a duration key counts from its first activation
    if (ver == 2 && exp) {
        double start = activatedAt >= 0 ? activatedAt : now;
        info.duration = exp;
        expires = (long long)(start + (double)exp);
        info.expires = expires;
    }
    if (expires && now > 0 && now > (double)expires)
        throw UserError("This key has expired.");
    return info;
}

std::string machineTag(const std::string& machineId) {
    return sha256("vanguard-key:" + upper(trim(machineId))).substr(0, kTag);
}

std::string makeKey(const std::string& privateKeyHex, int tier, int role, long long expires, uint32_t keyId,
                    long long duration, const std::string& machineId) {
    std::string seed = seedOf(privateKeyHex), payload;
    if (tier < 0 || tier > 255 || role < 0 || role > 2)
        throw UserError("That key type isn't known.");
    if (duration < 0 || expires < 0 || duration > 4294967295LL || expires > 4294967295LL)
        throw UserError("That time is too long for a key.");
    const bool bound = !machineId.empty();
    if (bound && duration)
        throw UserError("A key for one computer needs an end date, not a length.");
    payload += (char)(bound ? 3 : duration ? 2 : 1);
    payload += (char)tier;
    payload += (char)role;
    putBE32(payload, (uint32_t)(duration ? duration : expires));
    putBE32(payload, keyId);
    if (bound)
        payload += machineTag(machineId);
    return formatKey(payload + ed25519Sign(payload, seed));
}

std::string timeLeft(long long expires, double now) {
    if (!expires)
        return "Lifetime";
    if (now < 0)
        now = nowSec();
    long long s = (long long)std::max(0.0, std::floor((double)expires - now));
    long long d = s / 86400;
    s %= 86400;
    long long h = s / 3600;
    s %= 3600;
    long long m = s / 60;
    s %= 60;
    char buf[64];
    std::snprintf(buf, sizeof buf, "%02lldh %02lldm %02llds", h, m, s);
    return (d ? std::to_string(d) + "d " : std::string()) + buf;
}

std::string roleTitle(const std::string& role) {
    if (role == "founder")
        return "silenthill \xE2\x80\x94 Main Founder";
    if (role == "cofounder")
        return "Berry \xE2\x80\x94 Co-Founder";
    return "";
}

bool verifyFile(const std::string& data, const std::string& sig, const std::string& publicKeyHex) {
    std::string pub;
    if (sig.size() != 64 || !hexDecode(publicKeyHex, pub) || pub.size() != 32)
        return false;
    return ed25519Verify(data, sig, pub);
}

}  // namespace license
}  // namespace vg
