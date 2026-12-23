#include "ownerkit.h"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <cctype>
#include "crypto.h"
#include "license.h"
#include "machineid.h"
#include "util.h"
#include "version.h"

namespace fs = std::filesystem;

namespace vg {
namespace owner {

const char* const kOwnerFile = "vanguard_owner.json";
const char* const kKeyFile = "vanguard_private_key.txt";
const char* const kDefaultRepo = "bemwee/Vanguard";
const char* const kExeAsset = "Vanguard.exe";

bool validRepo(const std::string& r) {
    size_t slash = r.find('/');
    if (slash == std::string::npos || slash == 0 || slash + 1 >= r.size() ||
        r.find('/', slash + 1) != std::string::npos)
        return false;
    for (char c : r) {
        if (!(isalnum((unsigned char)c) || c == '.' || c == '-' || c == '_' || c == '/'))
            return false;
    }
    return true;
}

bool keyFromText(const std::string& text, std::string& hex) {
    std::string t = trim(text);
    // a BOM from Notepad
    if (!t.empty() && t[0] == '\xEF') {
        if (t.compare(0, 3, "\xEF\xBB\xBF") == 0)
            t = trim(t.substr(3));
    }
    if (license::isHex64(t)) {
        hex = t;
        return true;
    }
    if (!t.empty() && t[0] == '{') {
        Json j = Json::parse(t);
        if (j.isObj() && j["private_key"].isStr() && license::isHex64(trim(j["private_key"].asStr()))) {
            hex = trim(j["private_key"].asStr());
            return true;
        }
    }
    return false;
}

bool loadConfig(const std::vector<std::string>& dirs, OwnerConfig& out, std::string* problem) {
    if (problem)
        problem->clear();
    for (const std::string& d : dirs) {
        if (d.empty())
            continue;
        std::string path = pathJoin(d, kOwnerFile), text;
        if (!readFile(path, text))
            continue;
        std::string err;
        Json j = Json::parse(text, &err);
        if (!err.empty() || !j.isObj()) {
            if (problem)
                *problem = "The file " + path +
                           " is damaged (it isn't valid JSON). Delete it and set up the owner panel again.";
            return false;
        }
        std::string key;
        if (!j["private_key"].isStr() || !keyFromText(j["private_key"].asStr(), key)) {
            if (problem)
                *problem = "The signing key inside " + path + " should be 64 letters/digits (0-9, a-f).";
            return false;
        }
        OwnerConfig c;
        c.privateKey = key;
        c.githubToken = trim(j["github_token"].asStr());
        c.repo = trim(j["repo"].asStr());
        c.path = path;
        if (c.repo.empty())
            c.repo = kDefaultRepo;
        if (!validRepo(c.repo)) {
            if (problem)
                *problem = "The repo in " + path + " should look like  bemwee/Vanguard";
            return false;
        }
        out = c;
        return true;
    }
    return false;
}

bool saveConfig(const std::string& dir, const OwnerConfig& cfg, std::string* err) {
    if (!license::isHex64(trim(cfg.privateKey))) {
        if (err)
            *err = "The signing key must be 64 letters/digits.";
        return false;
    }
    if (!cfg.repo.empty() && !validRepo(trim(cfg.repo))) {
        if (err)
            *err = "The repo should look like  bemwee/Vanguard";
        return false;
    }
    makeDirs(dir);
    Json j = jobj({{"private_key", trim(cfg.privateKey)},
                   {"github_token", trim(cfg.githubToken)},
                   {"repo", cfg.repo.empty() ? std::string(kDefaultRepo) : trim(cfg.repo)}});
    if (!atomicWrite(pathJoin(dir, kOwnerFile), j.dump(2))) {
        if (err)
            *err = "Couldn't write " + pathJoin(dir, kOwnerFile) + " (is the folder writable?).";
        return false;
    }
    return true;
}

// Finding the key file
std::vector<std::string> defaultSearchRoots(const std::string& exeDir) {
    std::vector<std::string> roots;
    std::string home = envVar("USERPROFILE");
    if (home.empty())
        home = envVar("HOME");
    if (!exeDir.empty()) {
        roots.push_back(exeDir);
        roots.push_back(dirName(exeDir));
    }
    if (!home.empty()) {
        for (const char* n : {"Desktop", "Downloads", "Documents", "OneDrive/Desktop", "OneDrive/Downloads",
                              "OneDrive/Documents"})
            roots.push_back(pathJoin(home, n));
    }
    std::vector<std::string> out;
    for (const auto& r : roots) {
        std::error_code ec;
        if (r.empty() || !fs::is_directory(r, ec))
            continue;
        std::string canon = fs::weakly_canonical(r, ec).string();
        if (ec)
            canon = r;
        if (std::find(out.begin(), out.end(), canon) == out.end())
            out.push_back(canon);
    }
    return out;
}

static bool skipDir(const std::string& n) {
    static const char* const skip[] = {"node_modules", ".git",    "AppData",       "update-backup",
                                       "$RECYCLE.BIN", "Windows", "Program Files", "Program Files (x86)"};
    for (const char* s : skip) {
        if (n == s)
            return true;
    }
    return false;
}

static void walk(const fs::path& dir, int depth, const std::function<void(const fs::path&)>& onFile,
                 size_t& budget) {
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (budget == 0)
            return;
        budget--;
        std::error_code e2;
        const fs::path& p = it->path();
        if (it->is_symlink(e2))
            continue;
        if (it->is_regular_file(e2))
            onFile(p);
        else if (it->is_directory(e2) && depth > 0 && !skipDir(p.filename().string()))
            walk(p, depth - 1, onFile, budget);
    }
}

std::vector<std::string> findKeyFiles(const std::vector<std::string>& roots, int depth) {
    // never wander through a whole disk
    std::vector<std::string> out;
    size_t budget = 20000;
    for (const auto& r : roots) {
        walk(
            r, depth,
            [&](const fs::path& p) {
                if (p.filename().string() != kKeyFile)
                    return;
                std::string text, hex;
                if (readFile(p.string(), text) && text.size() < 4096 && keyFromText(text, hex) &&
                    std::find(out.begin(), out.end(), p.string()) == out.end())
                    out.push_back(p.string());
            },
            budget);
    }
    return out;
}

std::vector<std::string> findOwnerZips(const std::vector<std::string>& roots, int depth) {
    std::vector<std::string> out;
    size_t budget = 20000;
    for (const auto& r : roots) {
        walk(
            r, depth,
            [&](const fs::path& p) {
                std::string n = lower(p.filename().string());
                if (n.size() > 4 && n.compare(n.size() - 4, 4, ".zip") == 0 &&
                    (n.compare(0, 11, "owner_tools") == 0 || n.compare(0, 18, "vanguard-owner-onl") == 0) &&
                    std::find(out.begin(), out.end(), p.string()) == out.end())
                    out.push_back(p.string());
            },
            budget);
    }
    return out;
}

// The kit
Kit::Kit(Net* net, const OwnerConfig& c) : cfg(c), publicKeyHex(license::kPublicKeyHex), net_(net) {}

std::string Kit::publicKey() const {
    return license::publicKeyOf(cfg.privateKey);
}

bool Kit::keyMatchesApp() const {
    try {
        return publicKey() == publicKeyHex;
    } catch (const UserError&) {
        return false;
    }
}

static void checkMachineId(const std::string& id) {
    if (!validMachineId(id))
        throw UserError("A machine ID looks like VM-3F9A2C71B0D4 (VM- and 12 letters/digits).");
}

std::vector<std::string> Kit::makeKeys(const KeySpec& spec) {
    if (spec.role < 0 || spec.role > 2)
        throw UserError("Pick member, co-founder or founder.");
    if (spec.count < 1 || spec.count > 100)
        throw UserError("Make between 1 and 100 keys at a time.");
    if (spec.days < 0 || spec.days > 3650)
        throw UserError("Days must be between 0 (lifetime) and 3650.");
    const std::string machine = upper(trim(spec.machine));
    if (!machine.empty())
        checkMachineId(machine);
    if (!keyMatchesApp())
        throw UserError(
            "That signing key does not match the public key built into the app, so the keys it makes would be refused. Wrong vanguard_private_key.txt?");
    static const char* const roleName[] = {"member", "cofounder", "founder"};
    long long duration = (long long)(spec.days * 86400.0 + 0.5);
    std::string until = duration == 0
                            ? "lifetime"
                            : (spec.days == (long long)spec.days ? std::to_string((long long)spec.days)
                                                                 : std::to_string(spec.days).substr(0, 6)) +
                                  (machine.empty() ? " days after activation" : " days from now");
    if (!machine.empty())
        until += ", only " + machine;
    std::vector<std::string> keys;
    for (int i = 0; i < spec.count; i++) {
        std::string rb = randomBytes(4);
        uint32_t kid = 0;
        for (char c : rb)
            kid = (kid << 8) | (unsigned char)c;
        std::string key = machine.empty() ? license::makeKey(cfg.privateKey, 1, spec.role, 0, kid, duration)
                                          : license::makeKey(cfg.privateKey, 1, spec.role,
                                                             duration ? (long long)nowSec() + duration : 0,
                                                             kid, 0, machine);
        keys.push_back(key);
        if (!issuedLog.empty()) {
            char role[16];
            std::snprintf(role, sizeof role, "%-9s", roleName[spec.role]);
            char when[40];
            std::snprintf(when, sizeof when, "%-26s", until.c_str());
            appendFile(issuedLog, isoUtc() + "  " + role + "  " + when + "  " + key + "\n");
        }
    }
    return keys;
}

std::vector<std::string> Kit::issuedKeys(size_t last) const {
    std::string text;
    std::vector<std::string> lines;
    if (issuedLog.empty() || !readFile(issuedLog, text))
        return lines;
    for (const auto& l : split(text, '\n')) {
        if (!trim(l).empty())
            lines.push_back(trim(l));
    }
    if (lines.size() > last)
        lines.erase(lines.begin(), lines.end() - (long)last);
    return lines;
}

// GitHub
std::string Kit::friendly(const GhError& e) const {
    if (e.status == 401)
        return "GitHub did not accept the token (401). It may be wrong or expired - make a new one.";
    if (e.status == 403 || e.status == 429) {
        if (containsCI(e.msg, "rate limit"))
            return "GitHub is limiting requests right now. Try again in a few minutes.";
        return "GitHub says this token isn't allowed to do that (403). Make a token with the \"repo\" box ticked.";
    }
    if (e.status == 404)
        return "Can't see the repo " + cfg.repo +
               ". Is the name right, and does the token have access to it?";
    return "GitHub said " + std::to_string(e.status) + ": " + clip(e.msg, 200);
}

Json Kit::gh(const std::string& method, const std::string& pathOrUrl, const Json* body,
             const std::string* raw, const std::string& contentType, int timeoutMs) {
    if (cfg.githubToken.empty())
        throw UserError(
            "No GitHub token yet. Add one in the owner setup (it is saved only on this computer).");
    HttpRequest req;
    req.method = method;
    req.timeoutMs = timeoutMs;
    req.url = pathOrUrl.compare(0, 4, "http") == 0 ? pathOrUrl : api + "/repos/" + cfg.repo + pathOrUrl;
    req.headers = {{"Authorization", "Bearer " + cfg.githubToken},
                   {"Accept", "application/vnd.github+json"},
                   {"User-Agent", "Vanguard-Owner"},
                   {"X-GitHub-Api-Version", "2022-11-28"}};
    if (raw) {
        req.body = *raw;
        req.headers.push_back(
            {"Content-Type", contentType.empty() ? "application/octet-stream" : contentType});
    } else if (body) {
        req.body = body->dump();
        req.headers.push_back({"Content-Type", "application/json"});
    }
    HttpResponse r = net_->http(req);
    if (r.status == 0)
        throw UserError("Couldn't reach GitHub - check your internet connection.");
    Json data;
    if (!r.body.empty()) {
        std::string err;
        Json j = Json::parse(r.body, &err);
        if (err.empty())
            data = j;
    }
    if (r.status >= 400) {
        std::string m = data["message"].isStr() ? data["message"].asStr() : clip(r.body, 200);
        throw GhError(r.status, m);
    }
    return data;
}

Json Kit::checkGithub() {
    try {
        Json meta = gh("GET", "");
        if (meta["permissions"].isObj() && meta["permissions"]["push"].isBool() &&
            !meta["permissions"]["push"].asBool())
            throw UserError(
                "The token can read " + cfg.repo +
                " but not write to it. It needs permission to change the repo's contents (tick \"repo\" for a classic token).");
        bool empty = false;
        try {
            gh("GET", "/commits?per_page=1");
        } catch (const GhError& e) {
            if (e.status == 409)
                empty = true;
            else
                throw;
        }
        return jobj({{"repo", cfg.repo},
                     {"canPush", true},
                     {"branch",
                      meta["default_branch"].isStr() ? meta["default_branch"].asStr() : std::string("main")},
                     {"empty", empty},
                     {"private", meta["private"].asBool()}});
    } catch (const GhError& e) {
        throw UserError(friendly(e));
    }
}

Json Kit::getFile(const std::string& name, std::string& sha) {
    sha.clear();
    try {
        Json info = gh("GET", "/contents/" + name);
        sha = info["sha"].asStr();
        std::string enc;
        for (char c : info["content"].asStr()) {
            if (c != '\n' && c != '\r')
                enc += c;
        }
        std::string text;
        if (enc.empty() || !base64Decode(enc, text))
            return Json();
        std::string err;
        Json j = Json::parse(text, &err);
        return err.empty() ? j : Json();
    } catch (const GhError& e) {
        if (e.status == 404)
            return Json();
        throw;
    }
}

void Kit::putFile(const std::string& name, const Json& doc, const std::string& message) {
    for (int attempt = 0; attempt < 2; attempt++) {
        std::string sha;
        getFile(name, sha);
        Json body = jobj({{"message", message}, {"content", base64Encode(doc.dump(2))}});
        if (!sha.empty())
            body["sha"] = sha;
        try {
            gh("PUT", "/contents/" + name, &body);
            return;
        }
        // someone changed it in between: look again
        catch (const GhError& e) {
            if ((e.status == 409 || e.status == 422) && attempt == 0)
                continue;
            throw;
        }
    }
}

Json Kit::postBroadcast(const std::string& titleIn, const std::string& bodyIn, const std::string& kindIn) {
    std::string title = trim(titleIn), body = trim(bodyIn), kind = kindIn;
    if (title.empty())
        throw UserError("Give the message a title.");
    if (body.empty())
        throw UserError("Write the message first.");
    if (kind != "info" && kind != "update" && kind != "warn" && kind != "alert")
        kind = "info";
    title = clip(title, 120);
    body = clip(body, 2000);
    if (!keyMatchesApp())
        throw UserError(
            "That signing key does not match the public key built into the app, so nobody would accept this message. Wrong vanguard_private_key.txt?");
    try {
        std::string sha;
        Json current = getFile("news.json", sha);
        std::vector<Json> existing;
        Json payload = remote::verifyDoc(current, publicKey());
        if (payload.isObj())
            existing = remote::normalizeNews(payload);
        long long id = (long long)nowSec();
        for (const Json& m : existing) {
            if (m["id"].isInt() && m["id"].asInt() >= id)
                id = m["id"].asInt() + 1;
        }
        Json msg = jobj(
            {{"id", id}, {"title", title}, {"body", body}, {"kind", kind}, {"time", (long long)nowSec()}});
        Json list = Json::array();
        list.push(msg);
        for (const Json& m : existing) {
            if (list.size() < 40)
                list.push(m);
        }
        Json doc = remote::signPayload(cfg.privateKey, jobj({{"messages", list}}));
        putFile("news.json", doc, "Broadcast: " + clip(title, 50));
        return msg;
    } catch (const GhError& e) {
        throw UserError(friendly(e));
    }
}

Json Kit::currentBanlist() {
    std::string sha;
    Json doc = getFile("banlist.json", sha);
    Json p = remote::verifyDoc(doc, publicKey());
    Json bl = jobj({{"machines", Json::array()},
                    {"keys", Json::array()},
                    {"message", "Your access to Vanguard has been revoked."}});
    if (p.isObj()) {
        if (p["machines"].isArr())
            bl["machines"] = p["machines"];
        if (p["keys"].isArr())
            bl["keys"] = p["keys"];
        if (p["message"].isStr() && !p["message"].asStr().empty())
            bl["message"] = p["message"];
    }
    return bl;
}

Json Kit::banlist() {
    try {
        return currentBanlist();
    } catch (const GhError& e) {
        throw UserError(friendly(e));
    }
}

static void checkTarget(const std::string& machine, long long keyId) {
    bool any = false;
    if (!machine.empty()) {
        checkMachineId(machine);
        any = true;
    }
    if (keyId >= 0) {
        if (keyId > 4294967295LL)
            throw UserError("A key number is a whole number below 4294967296.");
        any = true;
    }
    if (!any)
        throw UserError("Type a machine ID (VM-...) or a key number.");
}

Json Kit::ban(const std::string& machineIn, long long keyId, const std::string& reason) {
    std::string machine = trim(machineIn);
    for (char& c : machine)
        c = (char)toupper((unsigned char)c);
    checkTarget(machine, keyId);
    if (!keyMatchesApp())
        throw UserError(
            "That signing key does not match the public key built into the app, so nobody would accept this list. Wrong vanguard_private_key.txt?");
    try {
        Json bl = currentBanlist();
        if (!machine.empty()) {
            bool have = false;
            for (const Json& m : bl["machines"].arr()) {
                if (m.asStr() == machine)
                    have = true;
            }
            if (!have)
                bl["machines"].push(machine);
        }
        if (keyId >= 0) {
            bool have = false;
            for (const Json& k : bl["keys"].arr()) {
                if (k.isInt() && k.asInt() == keyId)
                    have = true;
            }
            if (!have)
                bl["keys"].push(keyId);
        }
        if (!trim(reason).empty())
            bl["message"] = clip(trim(reason), 300);
        putFile("banlist.json", remote::signPayload(cfg.privateKey, bl),
                "Ban " + (machine.empty() ? std::to_string(keyId) : machine));
        return bl;
    } catch (const GhError& e) {
        throw UserError(friendly(e));
    }
}

Json Kit::unban(const std::string& machineIn, long long keyId) {
    std::string machine = trim(machineIn);
    for (char& c : machine)
        c = (char)toupper((unsigned char)c);
    checkTarget(machine, keyId);
    if (!keyMatchesApp())
        throw UserError(
            "That signing key does not match the public key built into the app, so nobody would accept this list. Wrong vanguard_private_key.txt?");
    try {
        Json bl = currentBanlist();
        Json machines = Json::array(), keys = Json::array();
        for (const Json& m : bl["machines"].arr()) {
            if (m.asStr() != machine)
                machines.push(m);
        }
        for (const Json& k : bl["keys"].arr()) {
            if (!(k.isInt() && k.asInt() == keyId))
                keys.push(k);
        }
        bl["machines"] = machines;
        bl["keys"] = keys;
        putFile("banlist.json", remote::signPayload(cfg.privateKey, bl),
                "Unban " + (machine.empty() ? std::to_string(keyId) : machine));
        return bl;
    } catch (const GhError& e) {
        throw UserError(friendly(e));
    }
}

// Publishing
ExeInfo Kit::inspectExe(const std::string& bytes) const {
    if ((long long)bytes.size() < minExeBytes)
        throw UserError("That file is far too small to be Vanguard.exe.");
    if ((long long)bytes.size() > maxExeBytes)
        throw UserError("That file is bigger than 90 MB - that is not Vanguard.exe.");
    if (requireMz && bytes.compare(0, 2, "MZ") != 0)
        throw UserError("That isn't a Windows program (.exe).");
    std::string v = findVersionMarker(bytes);
    if (v.empty())
        throw UserError(
            "That file doesn't carry a Vanguard version number, so it isn't a Vanguard build (or two different versions are inside it).");
    std::string key = trim(cfg.privateKey);
    if (!key.empty() &&
        (bytes.find(lower(key)) != std::string::npos || bytes.find(upper(key)) != std::string::npos))
        throw UserError("Refusing to publish this file - it contains the private signing key!");
    ExeInfo i;
    i.version = v;
    i.tag = "v" + v;
    i.size = (long long)bytes.size();
    return i;
}

Json Kit::dryRun(const std::string& exePath) {
    std::string bytes;
    if (!readFile(exePath, bytes))
        throw UserError("Couldn't read " + exePath + ". Is the path right?");
    ExeInfo i = inspectExe(bytes);
    if (!keyMatchesApp())
        throw UserError(
            "That signing key does not match the public key built into the app, so nobody could install this update. Wrong vanguard_private_key.txt?");
    std::string sig = ed25519Sign(bytes, [&] {
        std::string s;
        hexDecode(trim(cfg.privateKey), s);
        return s;
    }());
    bool ok = license::verifyFile(bytes, sig, publicKeyHex);
    return jobj({{"ok", ok},
                 {"version", i.version},
                 {"tag", i.tag},
                 {"size", i.size},
                 {"url", "https://github.com/" + cfg.repo + "/releases/tag/" + i.tag}});
}

Published Kit::publish(const std::string& exePath, const std::string& notes) {
    std::string bytes;
    if (!readFile(exePath, bytes))
        throw UserError("Couldn't read " + exePath + ". Is the path right?");
    ExeInfo info = inspectExe(bytes);
    if (!keyMatchesApp())
        throw UserError(
            "That signing key does not match the public key built into the app, so nobody could install this update. Wrong vanguard_private_key.txt?");
    std::string seed;
    hexDecode(trim(cfg.privateKey), seed);
    std::string sig = ed25519Sign(bytes, seed);
    if (!license::verifyFile(bytes, sig, publicKeyHex))
        throw UserError("Internal check failed: the new signature does not verify.");
    say("Built " + info.tag + ": " + std::to_string(info.size / 1024) + " KB, signed.");
    try {
        say("Checking your GitHub token...");
        Json chk = checkGithub();
        if (chk["empty"].asBool()) {
            say("The repo is empty - adding a first file so releases work...");
            Json b = jobj({{"message", "Initial commit"},
                           {"content", base64Encode("# Vanguard\n\nDiscord bot control panel.\n")}});
            gh("PUT", "/contents/README.md", &b);
        }
        // a lower or equal version could never be installed by anyone: say so before uploading anything
        try {
            Json latest = gh("GET", "/releases/latest");
            std::string lt = latest["tag_name"].asStr();
            if (!lt.empty() && compareVersions(info.version, lt) < 0)
                throw UserError("The newest release on GitHub is already " + lt +
                                ", which is higher than this file (" + info.tag +
                                "). Build a newer one (a higher version number) and try again.");
        } catch (const GhError& e) {
            if (e.status != 404)
                throw;
        }
        Json relBody = jobj({{"tag_name", info.tag},
                             {"name", "Vanguard " + info.version},
                             {"body", notes.empty() ? "Vanguard " + info.version : notes},
                             {"draft", false},
                             {"prerelease", false}});
        Json rel;
        try {
            rel = gh("POST", "/releases", &relBody);
        } catch (const GhError& e) {
            if (e.status == 422)
                throw UserError(
                    "A release tagged " + info.tag +
                    " already exists. The app only installs NEWER versions, so build one with a higher version number and publish that.");
            throw;
        }
        try {
            std::string up = rel["upload_url"].asStr();
            size_t br = up.find('{');
            if (br != std::string::npos)
                up = up.substr(0, br);
            if (up.empty() || up.compare(0, uploadsPrefix.size(), uploadsPrefix) != 0)
                throw UserError("GitHub did not give a trusted upload address.");
            say("Uploading the program...");
            gh("POST", up + "?name=" + urlEncode(kExeAsset), nullptr, &bytes, "application/octet-stream",
               600000);
            say("Uploading the signature...");
            gh("POST", up + "?name=" + urlEncode(std::string(kExeAsset) + ".sig"), nullptr, &sig,
               "application/octet-stream", 120000);
        } catch (const std::exception& e) {
            // don't leave a half-made release behind
            try {
                if (rel["id"].isNumber())
                    gh("DELETE", "/releases/" + std::to_string(rel["id"].asInt()));
                gh("DELETE", "/git/refs/tags/" + info.tag);
            } catch (const std::exception&) {
            }
            const GhError* ge = dynamic_cast<const GhError*>(&e);
            std::string why = ge ? friendly(*ge) : std::string(e.what());
            throw UserError("Upload failed, so I removed the half-made release. " + why);
        }
        Published p;
        p.tag = info.tag;
        p.version = info.version;
        p.size = info.size;
        p.url = rel["html_url"].isStr() ? rel["html_url"].asStr()
                                        : "https://github.com/" + cfg.repo + "/releases/tag/" + info.tag;
        return p;
    } catch (const GhError& e) {
        throw UserError(friendly(e));
    }
}

}  // namespace owner
}  // namespace vg
