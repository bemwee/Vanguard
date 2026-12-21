// crypto.h - SHA-256, SHA-512 and Ed25519 (signatures), written from scratch. Compatible with Node's crypto Ed25519.
#pragma once
#include <string>

namespace vg {

std::string sha256(const std::string& data);                 // 32 raw bytes
std::string sha512(const std::string& data);                 // 64 raw bytes
std::string hmacSha256(const std::string& key, const std::string& data);

/// Ed25519. Seeds, public keys and signatures are raw bytes (32 / 32 / 64).
std::string ed25519PublicKey(const std::string& seed32);
std::string ed25519Sign(const std::string& message, const std::string& seed32);
bool ed25519Verify(const std::string& message, const std::string& sig64, const std::string& pub32);

}  // namespace vg
