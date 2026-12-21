// modcfg.h - the plain helper functions of the moderation tools (durations, templates, per-server settings, raid maths, purge filters). No network.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include <utility>
#include "json.h"

namespace vg {
namespace mod {

extern const long long kMaxTimeout, kMaxDuration;                 // seconds
const Json& defaultCfg();
/// Saved settings on top of the defaults; wrong types / out-of-range numbers fall back to safe values.
Json getCfg(const Json& raw);
long long clampNum(const Json& v, long long d, long long lo, long long hi);
std::string idStr(const Json& v);                                  // a clean id or ""
/// '10m' '2h' '3d' '1w' '90' (default unit) -> seconds, or 0 if unreadable
long long parseDuration(const std::string& text, char unit = 'm');
std::string fmtDuration(long long sec);                            // "2h 5m" ; "—" when <= 0
std::string expiresIso(long long secFromNow);
std::string render(const std::string& tmpl, const std::vector<std::pair<std::string, std::string>>& values);
std::string parseId(const std::string& text);                      // <@123>, 123, or a long number inside text; "" if none
double createdAt(const std::string& id);                           // seconds since 1970 from a snowflake
double accountAgeDays(const std::string& id, double now = -1);
bool raidTriggered(const std::vector<double>& times, double now, long long joins, long long seconds);
/// the step that fires when the count EXACTLY reaches it ({} when none)
bool escalationStep(const Json& steps, long long count, Json& out);
extern const char* const kPurgeModes[]; extern const size_t kPurgeModeCount;
bool isPurgeMode(const std::string& mode);
/// decides if a (raw JSON) message gets deleted. A mode with missing detail deletes nothing.
std::function<bool(const Json&)> purgeCheck(const std::string& mode, const std::string& userId, const std::string& text);
long long actionColor(const std::string& action);
std::string cleanReason(const std::string& by, const std::string& reason);
std::string shortText(const std::string& t, size_t n = 1000);
std::string csvCell(const std::string& v);                         // formula-safe + quoted

}  // namespace mod
}  // namespace vg
