// config.h - every setting, saved the moment you change it. Same file + folder as the earlier Python /
// JavaScript versions.
#pragma once
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <vector>
#include "json.h"

namespace vg {

/// Platform hooks for secrets. Windows installs DPAPI here; the default keeps plain (base64) text.
struct SecretBackend {
    // true = ok
    std::function<bool(const std::string& plain, std::string& cipher)> protect;
    std::function<bool(const std::string& cipher, std::string& plain)> unprotect;
};

void setSecretBackend(const SecretBackend& b);
// "dpapi:..." or "plain:..." (checks it can read back what it wrote)
std::string secretProtect(const std::string& text);
// "" when unreadable
std::string secretUnprotect(const std::string& stored);

// %APPDATA%\VanguardRestore (or $VANGUARD_RESTORE_HOME)
std::string dataDir();

class Config {
public:
    explicit Config(const std::string& file = "");
    std::string dir, path;
    // the file was damaged and replaced
    bool recovered = false;
    double lastSaved = 0;
    std::string lastError;

    // null when missing
    Json get(const std::string& dotted) const;

    std::string str(const std::string& dotted, const std::string& d = "") const {
        Json v = get(dotted);
        return v.isStr() ? v.asStr() : d;
    }

    bool flag(const std::string& dotted, bool d = false) const {
        Json v = get(dotted);
        return v.isBool() ? v.asBool() : d;
    }

    double num(const std::string& dotted, double d = 0) const {
        Json v = get(dotted);
        return v.isNumber() ? v.asNum() : d;
    }

    /// type-checked against the defaults; saves right away. false = rejected or could not save
    bool set(const std::string& dotted, const Json& value, bool save = true);
    bool save();

    std::string secretGet(const std::string& name) const;
    bool secretSet(const std::string& name, const std::string& value, bool save = true);

    bool hasSecret(const std::string& name) const { return !secretGet(name).empty(); }

    std::set<std::string> excluded(const std::string& section, const std::string& key) const;
    bool setExcluded(const std::string& section, const std::string& key, const std::set<std::string>& ids,
                     bool save = true);
    bool toggleExcluded(const std::string& section, const std::string& key, const std::string& id,
                        bool included);
    // settings back to defaults, keeps logins/servers
    bool reset();
    // a copy of everything
    Json snapshot() const;

private:
    void load();
    mutable std::mutex mu_;
    Json data_;
};

const Json& configDefaults();

// namespace vg
}  // namespace vg
