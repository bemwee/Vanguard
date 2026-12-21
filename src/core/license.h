// license.h - Vanguard keys (same format as the earlier versions: a key made for v10 still works).
// A key is: version, tier, role, expires, key id + a 64-byte Ed25519 signature, written in base32 as VNGD-XXXXXX-XXXXXX-...
//   version 1: "expires" is a fixed date (0 = lifetime)      version 2: "expires" is a DURATION that starts at first activation
// The app holds only the PUBLIC key, so it can check a key is real but cannot make one.
#pragma once
#include <cstdint>
#include <string>
#include "util.h"

namespace vg {
namespace license {

extern const char* const kPublicKeyHex;

struct KeyInfo {
    std::string tier = "Free", role = "member", title;         // role: member | cofounder | founder
    long long expires = 0, duration = 0;                        // unix seconds / seconds
    uint32_t keyId = 0; bool lifetime = false;
};

std::string formatKey(const std::string& raw);                  // raw bytes -> "VNGD-AAAAAA-..."
std::string decodeKey(const std::string& key);                  // -> raw bytes (throws UserError: typo / not a key)
/// now: -1 = the current time, 0 = don't check the expiry (peek). activatedAt: when a duration key was first used (-1 = now).
KeyInfo verify(const std::string& key, double now = -1, double activatedAt = -1, const std::string& publicKeyHex = kPublicKeyHex);
KeyInfo peek(const std::string& key, const std::string& publicKeyHex = kPublicKeyHex);   // signature checked, expiry not
std::string makeKey(const std::string& privateKeyHex, int tier = 1, int role = 0, long long expires = 0, uint32_t keyId = 0, long long duration = 0);
std::string timeLeft(long long expires, double now = -1);       // "Lifetime" / "6d 03h 12m 09s"
std::string roleTitle(const std::string& role);                 // "silenthill — Main Founder" ...
bool isHex64(const std::string& s);                             // a 32-byte key written as 64 hex digits
std::string publicKeyOf(const std::string& privateKeyHex);      // hex
bool verifyFile(const std::string& data, const std::string& sig, const std::string& publicKeyHex = kPublicKeyHex);

}  // namespace license
}  // namespace vg
