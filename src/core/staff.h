// staff.h - Staff Levels: your own staff roles, each with a level. The level decides which commands the bot
// takes from someone, so a new helper can't ban half the server.
#pragma once
#include <string>
#include "json.h"

namespace vg {

class Engine;

namespace staff {
enum { NOBODY = 0, HELPER = 1, MODERATOR = 2, SENIOR = 3, ADMIN = 4 };

/// the level a command needs; NOBODY = everyone may use it
int needed(const std::string& command);
int levelOf(const std::string& name);
const char* nameOf(int level);

/// the owner and Discord administrators are always ADMIN; everybody else gets the highest of their staff
/// roles
int level(Engine& e, const std::string& gid, const Json& member);
/// may the person behind this command, button or form use `command`? With Staff Levels off, their Discord
/// permission `perm` decides.
bool mayUse(Engine& e, const Json& it, const std::string& command, const std::string& perm);
/// staff roles that can still do more by hand in Discord than their level allows: [{role, can}]
Json leaks(Engine& e, const std::string& gid);
}  // namespace staff
}  // namespace vg
