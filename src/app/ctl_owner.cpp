// ctl_owner.cpp - the owner panel's actions: set-up, license keys, broadcasts, bans, publishing an update.
// Nothing here ever returns the private key or the GitHub token; the screen only learns "set up / not set up"
// and the public key.
#include "controller_impl.h"
#include <algorithm>

namespace vg {
using Impl = Controller::Impl;

void Impl::ownerSay(const std::string& s) {
    std::lock_guard<std::mutex> l(m);
    ownerLog.push_back(hhmmss() + "  " + s);
    while (ownerLog.size() > 120)
        ownerLog.erase(ownerLog.begin());
    rev++;
}

void Impl::loadOwner() {
    owner::OwnerConfig oc;
    std::string problem;
    std::vector<std::string> dirs;
    if (!c.plat_.exeDir.empty())
        dirs.push_back(c.plat_.exeDir);
    dirs.push_back(home);
    bool ok = owner::loadConfig(dirs, oc, &problem), keyOk = false;
    std::string pub;
    if (ok) {
        try {
            owner::Kit k(net, oc);
            k.publicKeyHex = c.opt_.publicKeyHex;
            keyOk = k.keyMatchesApp();
            pub = k.publicKey();
        } catch (...) {
        }
        if (!keyOk)
            problem =
                "The signing key in " + oc.path +
                " does not belong to this copy of Vanguard, so nothing it signs would be accepted. Pick the right vanguard_private_key.txt.";
    }
    std::lock_guard<std::mutex> l(m);
    ownerCfg = ok ? oc : owner::OwnerConfig();
    ownerLoaded = ok;
    ownerProblem = problem;
    ownerKeyOk = keyOk;
    ownerPub = pub;
}

std::unique_ptr<owner::Kit> Impl::kit() {
    owner::OwnerConfig oc;
    bool ok;
    {
        std::lock_guard<std::mutex> l(m);
        oc = ownerCfg;
        ok = ownerLoaded;
    }
    if (!ok)
        throw UserError("The owner tools aren't set up yet - open the Owner page and follow the steps.");
    std::unique_ptr<owner::Kit> k(new owner::Kit(net, oc));
    k->publicKeyHex = c.opt_.publicKeyHex;
    k->issuedLog = pathJoin(home, "issued_keys.txt");
    k->progress = [this](const std::string& s) {
        ownerSay(s);
    };
    return k;
}

bool Impl::ownerVisible() {
    {
        std::lock_guard<std::mutex> l(m);
        if (ownerLoaded)
            return true;
    }
    return licenseStatus()["owner_role"].asBool();
}

Json Impl::ownerState() {
    bool vis = ownerVisible();
    std::lock_guard<std::mutex> l(m);
    Json lines = Json::array();
    size_t from = ownerLog.size() > 40 ? ownerLog.size() - 40 : 0;
    for (size_t i = from; i < ownerLog.size(); i++)
        lines.push(ownerLog[i]);
    return jobj({{"visible", vis},
                 {"loaded", ownerLoaded},
                 {"problem", ownerProblem},
                 {"key_ok", ownerKeyOk},
                 {"public_key", ownerPub},
                 {"repo", ownerLoaded ? ownerCfg.repo : c.opt_.repo},
                 {"has_github", ownerCfg.hasGithub()},
                 {"config_path", ownerCfg.path},
                 {"busy", ownerBusy.load()},
                 {"log", lines},
                 {"default_repo", c.opt_.repo},
                 {"exe_path", c.plat_.exePath}});
}

namespace {
// one slow owner action (publish) at a time
struct Busy {
    std::atomic<bool>& f;
    bool got;

    explicit Busy(std::atomic<bool>& x) : f(x), got(!x.exchange(true)) {}

    ~Busy() {
        if (got)
            f = false;
    }
};

std::string ownExe(Impl& im, const Json& p) {
    std::string path = pstr(p, "path", 1000);
    if (path.empty())
        path = im.c.platform().exePath;
    if (path.empty())
        throw UserError("Pick the Vanguard.exe you want to publish.");
    return path;
}

Json strsJ(const std::vector<std::string>& v) {
    Json a = Json::array();
    for (const auto& s : v)
        a.push(s);
    return a;
}
}  // namespace

void Impl::addOwner(ActionTable& t) {
    t["owner.state"] = [](Impl& im, const Json&) {
        return im.ownerState();
    };

    t["owner.find"] = [](Impl& im, const Json&) {
        std::vector<std::string> roots = owner::defaultSearchRoots(im.c.platform().exeDir);
        return jobj(
            {{"keys", strsJ(owner::findKeyFiles(roots))}, {"zips", strsJ(owner::findOwnerZips(roots))}});
    };
    // "Show me the zip" -> Explorer, so the person can press Extract All
    t["owner.openFolder"] = [](Impl& im, const Json& p) {
        std::string path = pstr(p, "path", 1000);
        if (path.empty() || path.find("..") != std::string::npos || !fileExists(path))
            throw UserError("I can't find that file any more - press Search again.");
        std::string low = lower(baseName(path));
        if (!(low.size() > 4 && low.compare(low.size() - 4, 4, ".zip") == 0) &&
            baseName(path) != owner::kKeyFile)
            throw UserError("That isn't one of the owner files.");
        std::string dir = dirName(path);
        if (!im.c.platform().openPath || !im.c.platform().openPath(dir))
            throw UserError("I couldn't open that folder here.");
        return jobj({{"ok", true}, {"folder", dir}});
    };

    t["owner.save"] = [](Impl& im, const Json& p) {
        owner::OwnerConfig oc;
        {
            std::lock_guard<std::mutex> l(im.m);
            oc = im.ownerCfg;
        }
        std::string keyPath = pstr(p, "keyPath", 1000), keyText = pstr(p, "key", 3000),
                    token = trim(pstr(p, "token", 400)), repo = trim(pstr(p, "repo", 100)), hex;
        if (!keyPath.empty()) {
            std::string txt;
            if (!readFile(keyPath, txt))
                throw UserError("I couldn't open that file. Pick vanguard_private_key.txt again.");
            if (txt.size() > 20000 || !owner::keyFromText(txt, hex))
                throw UserError(
                    "That file doesn't hold a Vanguard signing key (it should be 64 letters/digits). Is it the right file?");
        } else if (!keyText.empty()) {
            if (!owner::keyFromText(keyText, hex))
                throw UserError("That isn't a Vanguard signing key (64 letters/digits, 0-9 and a-f).");
        } else if (!oc.privateKey.empty())
            hex = oc.privateKey;
        else
            throw UserError("Pick your vanguard_private_key.txt file first.");
        for (char ch : token)
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n')
                throw UserError("The GitHub token has a space in it - copy it again.");
        oc.privateKey = hex;
        if (!token.empty())
            oc.githubToken = token;
        if (!repo.empty())
            oc.repo = repo;
        if (oc.repo.empty())
            oc.repo = im.c.opt_.repo;
        if (!owner::validRepo(oc.repo))
            throw UserError("The repository should look like  bemwee/Vanguard");
        {
            owner::Kit k(im.net, oc);
            k.publicKeyHex = im.c.opt_.publicKeyHex;
            if (!k.keyMatchesApp())
                throw UserError(
                    "That key doesn't belong to this copy of Vanguard, so nothing it signs would be accepted. Try the vanguard_private_key.txt from your newest owner_tools folder.");
        }
        // an old file next to the exe wins over a new one in the data folder, so update the one that is
        // already there
        std::string dir = im.home;
        std::string exeDir = im.c.platform().exeDir;
        if (!exeDir.empty() && fileExists(pathJoin(exeDir, owner::kOwnerFile)))
            dir = exeDir;
        std::string err;
        if (!owner::saveConfig(dir, oc, &err)) {
            if (dir == im.home)
                throw UserError("I couldn't save the owner settings: " + err);
            if (!owner::saveConfig(im.home, oc, &err))
                throw UserError("I couldn't save the owner settings: " + err);
            im.log(
                "warn",
                "The old owner file next to the program couldn't be updated; saved a new one in Vanguard's data folder instead.");
        }
        im.loadOwner();
        im.ownerSay(
            "Owner tools are set up" +
            std::string(oc.hasGithub() ? "." : " (add a GitHub token to be able to publish and broadcast)."));
        im.log("ok", "Owner tools are set up.");
        im.rev++;
        return im.ownerState();
    };
    t["owner.remove"] = [](Impl& im, const Json&) {
        int guard = 0;
        for (;;) {
            std::string path;
            {
                std::lock_guard<std::mutex> l(im.m);
                path = im.ownerCfg.path;
            }
            if (path.empty() || guard++ > 3)
                break;
            if (baseName(path) != owner::kOwnerFile || !removeFile(path))
                throw UserError("I couldn't delete " + path + " - delete that file yourself.");
            im.loadOwner();
        }
        if (guard == 0)
            throw UserError("The owner tools aren't set up here.");
        im.ownerSay("Owner tools removed from this computer.");
        im.log("info", "Owner tools removed from this computer.");
        im.rev++;
        return im.ownerState();
    };

    t["owner.checkGithub"] = [](Impl& im, const Json&) {
        Json r = im.kit()->checkGithub();
        im.ownerSay(
            "GitHub accepted the token: you can publish to " + r["repo"].asStr() +
            (r["empty"].asBool() ? " (the repo is still empty - the first update will fill it)." : "."));
        return r;
    };
    t["owner.keys"] = [](Impl& im, const Json& p) {
        owner::KeySpec sp;
        sp.role = (int)pint(p, "role", 0, -1, 9);
        sp.count = (int)pint(p, "count", 1, -1, 100000);
        sp.days = p["days"].isNumber() ? p["days"].asNum() : 7;
        sp.machine = pstr(p, "machine", 60);
        std::vector<std::string> keys = im.kit()->makeKeys(sp);
        im.ownerSay("Made " + std::to_string(keys.size()) + " key(s). They're saved in issued_keys.txt.");
        return jobj({{"keys", strsJ(keys)}});
    };
    t["owner.issued"] = [](Impl& im, const Json& p) {
        return jobj({{"lines", strsJ(im.kit()->issuedKeys((size_t)pint(p, "max", 50, 1, 500)))}});
    };
    t["owner.broadcast"] = [](Impl& im, const Json& p) {
        Json r = im.kit()->postBroadcast(pstr(p, "title", 200), pstr(p, "body", 4000),
                                         pstr(p, "kind", 20).empty() ? "info" : pstr(p, "kind", 20));
        im.ownerSay("Broadcast sent.");
        // the owner sees it in their own inbox right away
        try {
            im.poll(false);
        } catch (...) {
        }
        return r;
    };
    t["owner.banlist"] = [](Impl& im, const Json&) {
        return im.kit()->banlist();
    };
    t["owner.ban"] = [](Impl& im, const Json& p) {
        Json r = im.kit()->ban(pstr(p, "machine", 60), pint(p, "key_id", -1, -1, 4294967295LL),
                               pstr(p, "reason", 300));
        im.ownerSay("Banned.");
        return r;
    };
    t["owner.unban"] = [](Impl& im, const Json& p) {
        Json r = im.kit()->unban(pstr(p, "machine", 60), pint(p, "key_id", -1, -1, 4294967295LL));
        im.ownerSay("Un-banned.");
        return r;
    };
    t["owner.dryRun"] = [](Impl& im, const Json& p) {
        return im.kit()->dryRun(ownExe(im, p));
    };
    t["owner.publish"] = [](Impl& im, const Json& p) {
        Busy b(im.ownerBusy);
        if (!b.got)
            throw UserError("An update is already being published - wait for it to finish.");
        std::string path = ownExe(im, p);
        std::unique_ptr<owner::Kit> k = im.kit();
        im.ownerSay("Publishing " + baseName(path) + " ...");
        owner::Published r;
        try {
            r = k->publish(path, pstr(p, "notes", 6000));
        } catch (const std::exception& e) {
            im.ownerSay(std::string("Publish failed: ") + e.what());
            im.log("error", std::string("Publish failed: ") + e.what());
            throw;
        }
        im.ownerSay("Published " + r.tag + " (" + std::to_string(r.size / 1024) + " KB).");
        im.log("ok", "Published " + r.tag + ": " + r.url);
        return jobj({{"url", r.url}, {"tag", r.tag}, {"version", r.version}, {"size", r.size}});
    };
}

}  // namespace vg
