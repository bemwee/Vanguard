// licensestate.h - the key you entered: remembered, checked again every few seconds, duration keys counted
// from first use.
//   * the key is stored (encrypted where Windows allows) in the config
//   * the moment a duration key (e.g. "7 days") was first used is kept in TWO places, so reinstalling doesn't
//   reset it:
//       <data folder>/license.json   and   %APPDATA%\Vanguard\activations.json (the file the earlier versions
//       used)
//   * founder / co-founder keys are tied to ONE computer
#pragma once
#include <mutex>
#include <string>
#include "config.h"
#include "json.h"
#include "license.h"

namespace vg {

class LicenseState {
public:
    LicenseState(Config* cfg, const std::string& dir, const std::string& machineId,
                 const std::string& legacyActivationsFile = "");
    /// the current state as JSON: {active, tier, role, title, badge, expires, left, lifetime, key_id,
    /// machine_id, error, owner_role}
    Json status(double now = -1);
    /// checks the key, remembers it, starts the clock of a duration key. Throws UserError with a friendly
    /// reason.
    Json activate(const std::string& key, double now = -1);
    // back to Free
    void deactivate();

    bool premium(double now = -1) { return status(now)["active"].asBool(); }

    bool ownerRole(double now = -1) {
        Json s = status(now);
        return s["owner_role"].asBool();
    }

    // 0 = not used yet
    double activation(uint32_t keyId) const;

    const std::string& machineId() const { return machine_; }

    // the key the app trusts (tests use their own pair)
    std::string publicKeyHex = license::kPublicKeyHex;
    // why the stored key stopped working ("This key has expired.")
    std::string lastNote;

private:
    license::KeyInfo check(const std::string& key, double now, bool activate);
    void setActivation(uint32_t keyId, double ts);
    Json readState() const;
    void writeState(const Json& s) const;
    Config* cfg_;
    std::string file_, legacy_, machine_;
    mutable std::mutex mu_;
};

// namespace vg
}  // namespace vg
