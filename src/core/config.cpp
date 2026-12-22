#include "config.h"
#include <algorithm>
#include <cmath>
#include "util.h"

namespace vg {

// Secrets
static SecretBackend g_backend;
static std::mutex g_backendMu;

void setSecretBackend(const SecretBackend& b) {
    std::lock_guard<std::mutex> l(g_backendMu);
    g_backend = b;
}

std::string secretProtect(const std::string& text) {
    SecretBackend b;
    {
        std::lock_guard<std::mutex> l(g_backendMu);
        b = g_backend;
    }
    if (b.protect && b.unprotect && !text.empty()) {
        std::string enc, back;
        // proved readable
        if (b.protect(text, enc) && b.unprotect(enc, back) && back == text)
            return "dpapi:" + base64Encode(enc);
    }
    return "plain:" + base64Encode(text);
}

std::string secretUnprotect(const std::string& stored) {
    if (stored.empty())
        return "";
    std::string bin;
    if (startsWith(stored, "dpapi:")) {
        SecretBackend b;
        {
            std::lock_guard<std::mutex> l(g_backendMu);
            b = g_backend;
        }
        std::string plain;
        if (!b.unprotect || !base64Decode(stored.substr(6), bin) || !b.unprotect(bin, plain))
            return "";
        return plain;
    }
    if (startsWith(stored, "plain:")) {
        if (!base64Decode(stored.substr(6), bin))
            return "";
        return bin;
    }
    // an old un-prefixed value
    return stored;
}

std::string dataDir() {
    std::string e = envVar("VANGUARD_RESTORE_HOME");
    if (!e.empty())
        return e;
#ifdef _WIN32
    std::string a = envVar("APPDATA");
    if (a.empty())
        a = envVar("USERPROFILE");
    return pathJoin(a, "VanguardRestore");
#else
    return pathJoin(pathJoin(envVar("HOME"), ".config"), "vanguard-restore");
#endif
}

// Defaults
static Json buildDefaults() {
    return Json::parse(R"({
      "version": 1,
      "secrets": {"bot_token": "", "client_secret": "", "license_key": ""},
      "client_id": "",
      "redirect_uri": "http://localhost:8765/callback",
      "callback_port": 8765,
      "oauth_state": "",
      "source": "",
      "target_guild": "",
      "channels_excluded": {},
      "members_excluded": {},
      "options": {"copy_roles": true, "copy_nicknames": true, "skip_bots": true, "only_verified": true, "dry_run": false,
                  "confirm_before_run": true, "auto_snapshot": true, "delay_seconds": 1.1, "check_updates": true,
                  "hide_private": false, "ask_signin": true},
      "window": {"fullscreen": false, "width": 1180, "height": 760, "scale": 1.0},
      "ui": {"last_tab": "dashboard", "channel_filter": "", "member_filter": "", "guild": "", "theme": "crimson", "shape": "classic", "font": "roboto",
             "sounds": false, "folded": "", "motion": true, "density": "comfortable", "wallpaper": "aurora"}
    })");
}

const Json& configDefaults() {
    static const Json d = buildDefaults();
    return d;
}

static bool isIntPath(const std::string& p) {
    return p == "version" || p == "callback_port" || p == "window.width" || p == "window.height";
}

// default's shape wins: keep only keys that exist in it, with the same type. An empty default object stays
// open-ended.
static Json mergeInto(const Json& def, const Json& loaded, const std::string& p) {
    if (def.isObj()) {
        if (!loaded.isObj())
            return def;
        if (def.size() == 0)
            return loaded;
        Json out = Json::object();
        for (size_t i = 0; i < def.keys().size(); i++) {
            const std::string& k = def.keys()[i];
            std::string sub = p.empty() ? k : p + "." + k;
            out[k] = loaded.has(k) ? mergeInto(def.values()[i], loaded[k], sub) : def.values()[i];
        }
        return out;
    }
    if (def.isBool())
        return loaded.isBool() ? loaded : def;
    if (def.isNumber()) {
        if (!loaded.isNumber())
            return def;
        if (isIntPath(p) && !(loaded.isInt() || loaded.asNum() == std::floor(loaded.asNum())))
            return def;
        return def.isInt() && !isIntPath(p) ? loaded : (isIntPath(p) ? Json(loaded.asInt()) : loaded);
    }
    if (def.isStr())
        return loaded.isStr() ? loaded : def;
    return def;
}

static bool fits(const Json& def, const Json& v, const std::string& p) {
    if (def.isBool())
        return v.isBool();
    if (def.isNumber())
        return v.isNumber() && (!isIntPath(p) || v.isInt() || v.asNum() == std::floor(v.asNum())) &&
               std::isfinite(v.asNum());
    if (def.isStr())
        return v.isStr();
    return false;
}

static void clampAll(Json& c) {
    Json& w = c["window"];
    w["width"] = Json((long long)std::max(640LL, std::min(w["width"].asInt(), 7680LL)));
    w["height"] = Json((long long)std::max(420LL, std::min(w["height"].asInt(), 4320LL)));
    w["scale"] = Json(std::max(0.7, std::min(w["scale"].asNum(), 2.5)));
    Json& o = c["options"];
    o["delay_seconds"] = Json(std::max(0.3, std::min(o["delay_seconds"].asNum(), 30.0)));
    long long port = c["callback_port"].asInt();
    if (!(port >= 1024 && port <= 65535))
        c["callback_port"] = Json(8765);
    for (const char* key : {"channels_excluded", "members_excluded"}) {
        Json& d = c[key];
        for (size_t i = 0; i < d.keys().size(); i++) {
            Json& v = d[d.keys()[i]];
            Json fixed = Json::array();
            if (v.isArr())
                for (const auto& x : v.arr())
                    fixed.push(x.text());
            v = fixed;
        }
    }
}

// Config
Config::Config(const std::string& file) {
    if (!file.empty()) {
        path = file;
        dir = dirName(file);
    } else {
        dir = dataDir();
        path = pathJoin(dir, "config.json");
    }
    data_ = configDefaults();
    load();
}

void Config::load() {
    std::string text;
    if (!fileExists(path) || !readFile(path, text))
        return;
    std::string err;
    Json loaded = Json::parse(text, &err);
    if (!loaded.isObj()) {
        recovered = true;
        renameFile(path, path + ".bad");
        data_ = configDefaults();
        return;
    }
    data_ = mergeInto(configDefaults(), loaded, "");
    clampAll(data_);
}

bool Config::save() {
    std::string text = data_.dump(2);
    bool ok = atomicWrite(path, text);
    if (ok) {
        lastSaved = nowSec();
        lastError.clear();
    } else
        lastError = "could not write " + path;
    return ok;
}

Json Config::get(const std::string& dotted) const {
    std::lock_guard<std::mutex> l(mu_);
    const Json* cur = &data_;
    for (const auto& part : split(dotted, '.')) {
        if (!cur->isObj() || !cur->has(part))
            return Json();
        cur = &(*cur)[part];
    }
    return *cur;
}

Json Config::snapshot() const {
    std::lock_guard<std::mutex> l(mu_);
    return data_;
}

bool Config::set(const std::string& dotted, const Json& value, bool doSave) {
    std::lock_guard<std::mutex> l(mu_);
    auto parts = split(dotted, '.');
    Json* cur = &data_;
    for (size_t i = 0; i + 1 < parts.size(); i++) {
        if (!cur->has(parts[i]) || !(*cur)[parts[i]].isObj())
            return false;
        cur = &(*cur)[parts[i]];
    }
    const Json* def = &configDefaults();
    for (const auto& part : parts)
        def = def->isObj() ? &(*def)[part] : nullptr;
    Json v = value;
    if (def && !def->isNull() && !def->isObj() && !fits(*def, v, dotted)) {
        v = mergeInto(*def, v, dotted);
    }
    (*cur)[parts.back()] = v;
    clampAll(data_);
    return doSave ? save() : true;
}

std::string Config::secretGet(const std::string& name) const {
    std::lock_guard<std::mutex> l(mu_);
    return secretUnprotect(data_["secrets"][name].asStr());
}

bool Config::secretSet(const std::string& name, const std::string& value, bool doSave) {
    if (name != "bot_token" && name != "client_secret" && name != "license_key")
        return false;
    std::lock_guard<std::mutex> l(mu_);
    data_["secrets"][name] = secretProtect(trim(value));
    return doSave ? save() : true;
}

std::set<std::string> Config::excluded(const std::string& section, const std::string& key) const {
    std::lock_guard<std::mutex> l(mu_);
    std::set<std::string> out;
    for (const auto& x : data_[section][key].arr())
        out.insert(x.text());
    return out;
}

bool Config::setExcluded(const std::string& section, const std::string& key, const std::set<std::string>& ids,
                         bool doSave) {
    std::lock_guard<std::mutex> l(mu_);
    Json a = Json::array();
    for (const auto& i : ids)
        a.push(i);
    data_[section][key] = a;
    return doSave ? save() : true;
}

bool Config::toggleExcluded(const std::string& section, const std::string& key, const std::string& id,
                            bool included) {
    auto ex = excluded(section, key);
    if (included)
        ex.erase(id);
    else
        ex.insert(id);
    return setExcluded(section, key, ex, true);
}

bool Config::reset() {
    std::lock_guard<std::mutex> l(mu_);
    Json fresh = configDefaults();
    for (const char* k : {"secrets", "client_id", "source", "target_guild", "channels_excluded",
                          "members_excluded", "oauth_state"})
        fresh[k] = data_[k];
    data_ = fresh;
    return save();
}

}  // namespace vg
