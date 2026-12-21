#include "licensestate.h"
#include <algorithm>
#include "util.h"

namespace vg {

LicenseState::LicenseState(Config* cfg, const std::string& dir, const std::string& machineId,
                           const std::string& legacy)
    : cfg_(cfg), file_(pathJoin(dir, "license.json")), legacy_(legacy), machine_(machineId) {}

Json LicenseState::readState() const {
    std::string t;
    Json j;
    if (readFile(file_, t)) {
        std::string e;
        j = Json::parse(t, &e);
        if (!e.empty())
            j = Json();
    }
    if (!j.isObj())
        j = Json::object();
    if (!j["activations"].isObj())
        j["activations"] = Json::object();
    if (!j["owner_locks"].isObj())
        j["owner_locks"] = Json::object();
    return j;
}

void LicenseState::writeState(const Json& s) const {
    makeDirs(dirName(file_));
    atomicWrite(file_, s.dump(2));
}

double LicenseState::activation(uint32_t keyId) const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<double> vals;
    std::string id = std::to_string(keyId);
    Json s = readState();
    if (s["activations"][id].isNumber())
        vals.push_back(s["activations"][id].asNum());
    std::string t;
    if (!legacy_.empty() && readFile(legacy_, t)) {
        Json j = Json::parse(t);
        if (j.isObj() && j[id].isNumber())
            vals.push_back(j[id].asNum());
    }
    return vals.empty() ? 0 : *std::min_element(vals.begin(), vals.end());
}

void LicenseState::setActivation(uint32_t keyId, double ts) {
    std::string id = std::to_string(keyId);
    {
        std::lock_guard<std::mutex> l(mu_);
        Json s = readState();
        if (!s["activations"][id].isNumber()) {
            s["activations"][id] = (long long)ts;
            writeState(s);
        }
    }
    if (!legacy_.empty()) {
        std::lock_guard<std::mutex> l(mu_);
        std::string t;
        Json j;
        if (readFile(legacy_, t))
            j = Json::parse(t);
        if (!j.isObj())
            j = Json::object();
        if (!j[id].isNumber()) {
            j[id] = (long long)ts;
            makeDirs(dirName(legacy_));
            atomicWrite(legacy_, j.dump());
        }
    }
}

license::KeyInfo LicenseState::check(const std::string& key, double now, bool activate) {
    license::KeyInfo info = license::peek(key, publicKeyHex);
    double act = -1;
    if (info.duration) {
        double a = activation(info.keyId);
        if (a <= 0) {
            act = now;
            if (activate)
                setActivation(info.keyId, now);
        } else
            act = a;
    }
    info = license::verify(key, now, act, publicKeyHex);
    // owner keys work on one computer only
    if (info.role == "founder" || info.role == "cofounder") {
        std::string id = std::to_string(info.keyId);
        std::lock_guard<std::mutex> l(mu_);
        Json s = readState();
        if (s["owner_locks"][id].isStr() && s["owner_locks"][id].asStr() != machine_)
            throw UserError("This owner key is already in use on another computer.");
        if (activate && !s["owner_locks"][id].isStr()) {
            s["owner_locks"][id] = machine_;
            writeState(s);
        }
    }
    return info;
}

static std::string badgeOf(const license::KeyInfo& i, bool active) {
    if (!active)
        return "FREE";
    if (i.role == "founder")
        return "MAIN FOUNDER";
    if (i.role == "cofounder")
        return "CO-FOUNDER";
    return "PREMIUM";
}

Json LicenseState::status(double now) {
    if (now < 0)
        now = nowSec();
    Json out = jobj({{"active", false},
                     {"tier", "Free"},
                     {"role", "member"},
                     {"title", ""},
                     {"badge", "FREE"},
                     {"expires", 0},
                     {"left", ""},
                     {"lifetime", false},
                     {"key_id", Json()},
                     {"machine_id", machine_},
                     {"error", lastNote},
                     {"owner_role", false}});
    std::string key = cfg_->secretGet("license_key");
    if (key.empty())
        return out;
    try {
        license::KeyInfo i = check(key, now, true);
        lastNote.clear();
        out["active"] = true;
        out["tier"] = i.tier;
        out["role"] = i.role;
        out["title"] = i.title;
        out["badge"] = badgeOf(i, true);
        out["expires"] = i.expires;
        out["left"] = license::timeLeft(i.expires, now);
        out["lifetime"] = i.lifetime;
        out["key_id"] = (long long)i.keyId;
        out["error"] = "";
        out["owner_role"] = i.role == "founder" || i.role == "cofounder";
    } catch (const UserError& e) {
        lastNote = e.what();
        out["error"] = lastNote;
    }
    return out;
}

Json LicenseState::activate(const std::string& keyIn, double now) {
    if (now < 0)
        now = nowSec();
    std::string key = trim(keyIn);
    if (key.empty())
        throw UserError("Paste your key first.");
    // throws with the reason
    check(key, now, true);
    cfg_->secretSet("license_key", key);
    lastNote.clear();
    return status(now);
}

void LicenseState::deactivate() {
    cfg_->secretSet("license_key", "");
    lastNote.clear();
}

// namespace vg
}  // namespace vg
