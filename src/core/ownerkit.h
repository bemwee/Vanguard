// ownerkit.h - OWNER-ONLY powers (silenthill / Berry). They switch on only when a file called
// vanguard_owner.json exists next to the program (or in Vanguard's data folder):   { "private_key": "<64
// hex>", "github_token": "ghp_...", "repo": "bemwee/Vanguard" } That file is never part of a release, so
// normal users can read broadcasts but cannot send them or un-ban anyone. With it the owner can: make license
// keys, post a broadcast, ban / un-ban a machine or key, and publish an update (the app signs its own
// Vanguard.exe and uploads it to a GitHub release). Everything goes over the GitHub API - no server.
#pragma once
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>
#include "json.h"
#include "net.h"
#include "remote.h"

namespace vg {
namespace owner {

// vanguard_owner.json
extern const char* const kOwnerFile;
// vanguard_private_key.txt
extern const char* const kKeyFile;
// bemwee/Vanguard
extern const char* const kDefaultRepo;
// Vanguard.exe  (the .sig is "Vanguard.exe.sig")
extern const char* const kExeAsset;

struct OwnerConfig {
    // path = where it was read from
    std::string privateKey, githubToken, repo, path;

    bool hasGithub() const { return !githubToken.empty() && !repo.empty(); }
};

// "owner/name"
bool validRepo(const std::string& repo);
/// 64 hex digits alone, or JSON with "private_key" -> hex
bool keyFromText(const std::string& text, std::string& hex);
/// the first vanguard_owner.json found in these folders. false: not there (problem stays empty) or broken
/// (problem says why)
bool loadConfig(const std::vector<std::string>& dirs, OwnerConfig& out, std::string* problem = nullptr);
bool saveConfig(const std::string& dir, const OwnerConfig& cfg, std::string* err = nullptr);

std::vector<std::string> defaultSearchRoots(const std::string& exeDir);
/// full paths of vanguard_private_key.txt files (the content is checked: it must hold a real 64-digit key)
std::vector<std::string> findKeyFiles(const std::vector<std::string>& roots, int depth = 3);
/// owner_tools / owner-only zip files that are still zipped (the key is inside; the person has to extract
/// them)
std::vector<std::string> findOwnerZips(const std::vector<std::string>& roots, int depth = 2);

/// an error from GitHub's API
struct GhError : std::runtime_error {
    int status;
    std::string msg;

    GhError(int s, const std::string& m) : std::runtime_error(m), status(s), msg(m) {}
};

// role 0 member, 1 co-founder, 2 founder; days 0 = lifetime
struct KeySpec {
    int role = 0;
    double days = 7;
    int count = 1;
    // only for this computer ("" = any). The time then starts now, not at the first use.
    std::string machine;
};

struct ExeInfo {
    std::string version, tag;
    long long size = 0;
};

struct Published {
    std::string url, tag, version;
    long long size = 0;
};

class Kit {
public:
    Kit(Net* net, const OwnerConfig& cfg);
    OwnerConfig cfg;
    std::string api = "https://api.github.com", uploadsPrefix = "https://uploads.github.com/";
    // the key the app trusts (tests use their own pair)
    std::string publicKeyHex;
    // issued_keys.txt (empty = don't write)
    std::string issuedLog;
    long long minExeBytes = 100 * 1024, maxExeBytes = 90LL * 1024 * 1024;
    bool requireMz = true;
    std::function<void(const std::string&)> progress;

    // does the private key belong to the public key inside the app?
    bool keyMatchesApp() const;
    // hex, derived from the private key
    std::string publicKey() const;

    // License keys
    std::vector<std::string> makeKeys(const KeySpec& spec);
    // lines of the log, newest last
    std::vector<std::string> issuedKeys(size_t last = 50) const;

    // GitHub
    // {repo, login, canPush, branch, empty}
    Json checkGithub();
    Json postBroadcast(const std::string& title, const std::string& body, const std::string& kind = "info");
    // the current verified list (defaults when none yet)
    Json banlist();
    Json ban(const std::string& machine, long long keyId, const std::string& reason);
    Json unban(const std::string& machine, long long keyId);
    // throws UserError when this isn't a program that can be published
    ExeInfo inspectExe(const std::string& bytes) const;
    Json dryRun(const std::string& exePath);
    Published publish(const std::string& exePath, const std::string& notes);

private:
    Json gh(const std::string& method, const std::string& pathOrUrl, const Json* body = nullptr,
            const std::string* raw = nullptr, const std::string& contentType = "", int timeoutMs = 30000);
    // the parsed file (null when it doesn't exist yet) + its sha
    Json getFile(const std::string& name, std::string& sha);
    void putFile(const std::string& name, const Json& doc, const std::string& message);
    Json currentBanlist();

    void say(const std::string& s) const {
        if (progress)
            progress(s);
    }

    std::string friendly(const GhError& e) const;
    Net* net_;
};

}  // namespace owner
}  // namespace vg
