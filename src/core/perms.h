// perms.h - Discord permission bits and "what can this member do in this channel".
#pragma once
#include <cstdint>
#include <string>
#include "json.h"

namespace vg {
namespace P {
constexpr uint64_t KICK_MEMBERS = 1ULL << 1, BAN_MEMBERS = 1ULL << 2, ADMINISTRATOR = 1ULL << 3,
                   MANAGE_CHANNELS = 1ULL << 4, MANAGE_GUILD = 1ULL << 5, VIEW_AUDIT_LOG = 1ULL << 7,
                   VIEW_CHANNEL = 1ULL << 10, SEND_MESSAGES = 1ULL << 11, MANAGE_MESSAGES = 1ULL << 13,
                   EMBED_LINKS = 1ULL << 14, ATTACH_FILES = 1ULL << 15, READ_MESSAGE_HISTORY = 1ULL << 16,
                   MENTION_EVERYONE = 1ULL << 17, CONNECT = 1ULL << 20, SPEAK = 1ULL << 21,
                   MUTE_MEMBERS = 1ULL << 22, DEAFEN_MEMBERS = 1ULL << 23, MOVE_MEMBERS = 1ULL << 24,
                   MANAGE_NICKNAMES = 1ULL << 27, MANAGE_ROLES = 1ULL << 28, MANAGE_WEBHOOKS = 1ULL << 29,
                   MODERATE_MEMBERS = 1ULL << 40;
}

constexpr uint64_t kAllPerms = (1ULL << 53) - 1;
// "1234" or a number -> bits (0 when unreadable)
uint64_t permBits(const Json& v);

inline bool hasPerm(uint64_t bits, uint64_t p) {
    return (bits & P::ADMINISTRATOR) != 0 || (bits & p) == p;
}

inline bool hasPerm(const Json& bits, uint64_t p) {
    return hasPerm(permBits(bits), p);
}
}  // namespace vg
