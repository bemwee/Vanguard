// restore.h - snapshots, copying roles/channels, pulling verified members. Every long job reports progress,
// can be cancelled, and returns a plain report.
#pragma once
#include <functional>
#include <map>
#include <set>
#include "discord.h"
#include "oauth.h"

namespace vg {

using ProgressFn = std::function<void(long long done, long long total, const std::string& text)>;
// info / ok / warn / error
using LogFn = std::function<void(const std::string& level, const std::string& text)>;

// added already would_add no_login login_expired bot banned blocked full failed
extern const char* const kResultNames[];
extern const size_t kResultCount;
std::string channelTypeName(long long type);

// Snapshots
Json takeSnapshot(Api& api, const std::string& gid, const ProgressFn& progress = nullptr,
                  const LogFn& log = nullptr);
std::string snapshotDir(const std::string& base);
// returns the file path
std::string saveSnapshot(const std::string& base, const Json& snap);
// throws UserError
Json loadSnapshot(const std::string& file);

struct SnapInfo {
    std::string path, file, name, id;
    double when = 0;
    size_t members = 0, channels = 0;
};

// newest first, damaged files skipped
std::vector<SnapInfo> listSnapshots(const std::string& base);

// Copying
struct RoleReport {
    std::vector<std::string> created;
    std::vector<std::pair<std::string, std::string>> failed;
    long long skipped = 0;
    bool cancelled = false;
};

RoleReport copyRoles(Api& api, const Json& snap, const std::string& targetGid,
                     const ProgressFn& progress = nullptr, const LogFn& log = nullptr, bool dryRun = false);

struct ChannelReport {
    std::vector<std::string> created, existing;
    std::vector<std::pair<std::string, std::string>> failed;
    bool cancelled = false;
    size_t total = 0;
};

ChannelReport copyChannels(Api& api, const Json& snap, const std::string& targetGid,
                           const std::set<std::string>& includeIds, const ProgressFn& progress = nullptr,
                           const LogFn& log = nullptr, bool dryRun = false);

// Pulling members
struct PullOptions {
    bool copyRoles = true, copyNicknames = true;
    double delaySeconds = 1.1;
};

struct MemberResult {
    std::string id, name, result, detail;
};

struct PullReport {
    std::map<std::string, int> counts;
    std::vector<MemberResult> results;
    std::string aborted;
    bool cancelled = false;
    size_t total = 0;

    int count(const std::string& k) const {
        auto it = counts.find(k);
        return it == counts.end() ? 0 : it->second;
    }
};

PullReport pullMembers(Api& api, TokenStore& store, const std::string& clientId,
                       const std::string& clientSecret, const Json& snap, const std::string& targetGid,
                       const std::vector<std::string>& memberIds, const PullOptions& opt,
                       const ProgressFn& progress = nullptr, const LogFn& log = nullptr, bool dryRun = false);

// Csv reports
std::string reportsDir(const std::string& base);
std::string writeReportCsv(const std::string& base, const std::vector<MemberResult>& results,
                           const std::string& prefix = "pull");
/// members who have NOT verified yet. ids = optional filter. Returns {file, count}
std::pair<std::string, int> exportUnverifiedCsv(const std::string& base, const Json& snap,
                                                const TokenStore& store,
                                                const std::set<std::string>* ids = nullptr);

// namespace vg
}  // namespace vg
