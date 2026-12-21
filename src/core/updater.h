// updater.h - find, download, check and install a new Vanguard.exe from GitHub Releases.
// The owner publishes a release tagged v<version> on the repo with two files: Vanguard.exe and
// Vanguard.exe.sig (an Ed25519 signature over the exe's bytes). Only a file signed with the owner's private
// key is ever installed - nothing a stranger uploads (or a damaged / hacked download) can pass. The matching
// public key is built into the app. Installing = rename the running exe to Vanguard.old.exe, put the new one
// in its place, start it. Settings, bots, logins and the database live in a different folder and are never
// touched. Vanguard.old.exe is kept until the next start (a way back).
#pragma once
#include <functional>
#include <string>
#include "net.h"

namespace vg {

struct UpdateInfo {
    bool available = false;
    std::string current, version, tag, notes, url, exeUrl, sigUrl, reason;
    long long size = 0;
};

class Updater {
public:
    Updater(Net* net, const std::string& currentVersion, const std::string& repo = "bemwee/Vanguard");
    std::string version, repo, api = "https://api.github.com", publicKeyHex;
    long long maxBytes = 90LL * 1024 * 1024;
    int timeoutMs = 20000;
    // tests only: stands in for the file rename
    std::function<bool(const std::string&, const std::string&)> renamer;

    std::string releasePage() const { return "https://github.com/" + repo + "/releases"; }

    // throws UserError (no internet, GitHub limits, ...)
    UpdateInfo check();
    /// downloads + checks the signature and the version inside. Returns the exe bytes, or throws and installs
    /// nothing.
    std::string download(const UpdateInfo& info,
                         const std::function<void(const std::string&)>& progress = nullptr);
    /// swaps the files. exePath = the running Vanguard.exe. Undoes everything if a step fails.
    void install(const std::string& exeBytes, const std::string& exePath, const std::string& expectVersion);
    /// at start-up: removes Vanguard.old.exe / Vanguard.new.exe left over from an update
    static void cleanup(const std::string& exePath);
    static std::string oldPath(const std::string& exePath);
    static std::string newPath(const std::string& exePath);

private:
    bool okUrl(const std::string& u) const;
    std::string bytes(const std::string& url, long long cap, bool progressBytes = false);
    Net* net_;
};

// namespace vg
}  // namespace vg
