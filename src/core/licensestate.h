// licensestate.h - the key you entered: remembered, checked again every few seconds, duration keys counted
// from first use.
//   * the key is stored (encrypted where Windows allows) in the config
//   * the moment a duration key (e.g. "7 days") was first used is kept in TWO places, so reinstalling doesn't
//   reset it:
//       <data folder>/license.json   and   %APPDATA%\Vanguard\activations.json (the file the earlier versions
//       used)
//   * founder / co-founder keys are tied to ONE computer, and so is a key that was made for one
//   * the time comes from the servers Vanguard talks to anyway, so turning the PC's clock back doesn't help
#pragma once
#include <chrono>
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
    /// machine_id, error, owner_role, premium}
    Json status(double now = -1);
    /// checks the key, remembers it, starts the clock of a duration key. Throws UserError with a friendly
    /// reason.
    Json activate(const std::string& key, double now = -1);
    // back to Free
    void deactivate();

    bool premium(double now = -1);
    /// what a server says the time is (0 = it didn't say)
    void serverTime(double t);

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
    void setActivation(uint32_t keyId, double ts, bool replace = false);
    double clock() const;
    void forget();
    Json readState() const;
    void writeState(const Json& s) const;
    Config* cfg_;
    std::string file_, legacy_, machine_;
    mutable std::mutex mu_;
    using Steady = std::chrono::steady_clock;
    // the server's time, and when it was heard. Before that: the last one of an earlier run.
    double server_ = 0, seen_ = 0;
    Steady::time_point heard_;
    // premium() is asked for every message; the answer is kept for a moment
    bool has_ = false, asked_ = false;
    Steady::time_point askedAt_;
};

}  // namespace vg
