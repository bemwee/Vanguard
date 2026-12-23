// ctl_app.cpp - settings, the licence, news, bans and updates (the parts of the app that are not the restore
// tools).
#include "controller_impl.h"
#include <algorithm>

namespace vg {
using Impl = Controller::Impl;

// how often the background check looks for a new version
static const double kUpdateEvery = 6 * 3600.0;

// Licence
Json Impl::licenseStatus(bool fresh) {
    double now = nowSec();
    {
        std::lock_guard<std::mutex> l(m);
        if (!fresh && licCache.isObj() && now - licAt < 1.5)
            return licCache;
    }
    Json s = c.lic_->status();
    {
        std::lock_guard<std::mutex> l(m);
        licCache = s;
        licAt = now;
    }
    return s;
}

// News
void Impl::loadSeen() {
    std::string t;
    std::set<std::string> s;
    if (readFile(pathJoin(home, "news_seen.json"), t)) {
        try {
            Json j = Json::parse(t);
            for (const Json& x : j.arr()) {
                if (x.isStr())
                    s.insert(x.asStr());
            }
        } catch (...) {
        }
    }
    std::lock_guard<std::mutex> l(m);
    seen = s;
}

void Impl::saveSeen() {
    Json a = Json::array();
    {
        std::lock_guard<std::mutex> l(m);
        for (const auto& id : seen)
            a.push(id);
    }
    atomicWrite(pathJoin(home, "news_seen.json"), a.dump());
}

// Bans (a signed list on GitHub; the app refuses to run for a machine or key that is on it)
void Impl::checkBan(bool lg) {
    remote::Remote r(net, c.opt_.repo, c.opt_.publicKeyHex);
    r.rawBase = c.opt_.rawBase;
    // key ids to look for: the key in use now + any that caused a ban before (so removing the key doesn't
    // undo a ban)
    std::vector<long long> mine;
    std::string key = cfg.secretGet("license_key");
    if (!key.empty()) {
        try {
            mine.push_back((long long)license::peek(key, c.opt_.publicKeyHex).keyId);
        } catch (...) {
        }
    }
    std::string statePath = pathJoin(home, "ban_state.json");
    {
        std::string t;
        if (readFile(statePath, t)) {
            try {
                Json j = Json::parse(t);
                if (j["machine"].asStr() == c.machine_)
                    for (const Json& k : j["key_ids"].arr())
                        if (k.isInt())
                            mine.push_back(k.asInt());
            } catch (...) {
            }
        }
    }
    Json bl = r.banlist();
    c.lic_->serverTime(r.serverTime);
    // can't tell: whatever was known stays
    if (!r.reachable)
        return;
    bool hit = false;
    Json hitKeys = Json::array();
    if (bl.isObj()) {
        for (const Json& mm : bl["machines"].arr())
            if (mm.isStr() && !c.machine_.empty() && mm.asStr() == c.machine_)
                hit = true;
        for (long long id : mine)
            for (const Json& k : bl["keys"].arr())
                if (k.isInt() && k.asInt() == id) {
                    hit = true;
                    hitKeys.push(id);
                }
    }
    std::string msg = hit ? (bl["message"].isStr() && !bl["message"].asStr().empty()
                                 ? bl["message"].asStr()
                                 : std::string("Your access to Vanguard has been revoked."))
                          : std::string();
    std::string was = c.bannedMessage();
    {
        std::lock_guard<std::mutex> l(c.mu_);
        c.banned_ = msg;
    }
    if (!hit) {
        if (!was.empty()) {
            removeFile(statePath);
            if (lg)
                log("ok", "Your access to Vanguard was restored.");
        } else if (fileExists(statePath))
            removeFile(statePath);
        rev++;
        return;
    }
    atomicWrite(
        statePath,
        jobj({{"banned", true}, {"machine", c.machine_}, {"message", msg}, {"key_ids", hitKeys}}).dump());
    if (was.empty()) {
        if (lg)
            log("error", "Your access to Vanguard has been revoked: " + msg);
        // no bot keeps running for a revoked copy
        try {
            c.engine_->stop();
        } catch (...) {
        }
        stopVerify();
    }
    rev++;
}

// Updates
Json Impl::updateView() {
    std::lock_guard<std::mutex> l(m);
    return jobj({{"available", upd.available},
                 {"current", c.opt_.version},
                 {"version", upd.version},
                 {"notes", upd.notes},
                 {"url", upd.url},
                 {"size", upd.size},
                 {"reason", upd.reason},
                 {"checking", updChecking},
                 {"installing", updInstalling},
                 {"error", updError},
                 {"progress", updProgress},
                 {"installed", updInstalled},
                 {"last_check", lastUpdateCheck},
                 {"page", updater->releasePage()}});
}

Json Impl::checkUpdate(bool manual) {
    {
        std::lock_guard<std::mutex> l(m);
        if (updChecking || updInstalling) {
            if (manual)
                throw UserError(updInstalling ? "An update is being installed right now."
                                              : "Already checking - one moment.");
            return Json();
        }
        updChecking = true;
        updError.clear();
    }
    UpdateInfo info;
    std::string err;
    try {
        info = updater->check();
    } catch (const std::exception& e) {
        err = e.what();
    }
    {
        std::lock_guard<std::mutex> l(m);
        updChecking = false;
        if (err.empty()) {
            upd = info;
            lastUpdateCheck = nowSec();
        }
        // a failed background check tries again in 15 minutes
        else {
            updError = err;
            lastUpdateCheck = nowSec() - kUpdateEvery + 900;
        }
    }
    rev++;
    if (!err.empty() && manual)
        throw UserError(err);
    return updateView();
}

Json Impl::installUpdate() {
    UpdateInfo info;
    {
        std::lock_guard<std::mutex> l(m);
        if (updInstalling)
            throw UserError("The update is already being installed.");
        if (!upd.available)
            throw UserError("There is no update to install. Press 'Check for updates' first.");
        if (c.plat_.exePath.empty())
            throw UserError(
                "I can't tell where Vanguard.exe is, so I can't replace it. Download the new version from the releases page instead.");
        info = upd;
        updInstalling = true;
        updError.clear();
        updProgress = "Starting...";
    }
    rev++;
    std::string err;
    try {
        std::string bytes = updater->download(info, [this](const std::string& s) {
            {
                std::lock_guard<std::mutex> l(m);
                updProgress = s;
            }
            rev++;
        });
        {
            std::lock_guard<std::mutex> l(m);
            updProgress = "Installing...";
        }
        updater->install(bytes, c.plat_.exePath, info.version);
    } catch (const std::exception& e) {
        err = e.what();
    }
    {
        std::lock_guard<std::mutex> l(m);
        updInstalling = false;
        updProgress.clear();
        if (err.empty())
            updInstalled = info.version;
        else
            updError = err;
    }
    rev++;
    if (!err.empty()) {
        log("error", "Update failed: " + err);
        throw UserError(err);
    }
    log("ok", "Vanguard " + info.version + " is installed. Restart to use it.");
    return updateView();
}

// The background poll: ban list, news, new version
void Impl::poll(bool forceUpdate) {
    std::unique_lock<std::mutex> pl(pollMu, std::try_to_lock);
    if (!pl.owns_lock() || stop)
        return;
    try {
        checkBan(true);
    } catch (...) {
    }
    try {
        remote::Remote r(net, c.opt_.repo, c.opt_.publicKeyHex);
        r.rawBase = c.opt_.rawBase;
        std::vector<Json> items = r.news();
        std::lock_guard<std::mutex> l(m);
        newsReachable = r.reachable;
        if (r.reachable) {
            Json a = Json::array();
            for (const Json& i : items)
                a.push(i);
            news = a;
        }
    } catch (...) {
    }
    lastPoll = nowSec();
    rev++;
    bool due;
    {
        std::lock_guard<std::mutex> l(m);
        due = forceUpdate || (nowSec() - lastUpdateCheck > kUpdateEvery);
    }
    if (due && !stop && (forceUpdate || cfg.flag("options.check_updates", true))) {
        try {
            checkUpdate(false);
        } catch (...) {
        }
    }
}

void Controller::pollNow(bool forceUpdateCheck) {
    impl_->poll(forceUpdateCheck);
}

// The actions
static bool settable(const std::string& k) {
    if (k.find("..") != std::string::npos || k.size() > 60)
        return false;
    if (startsWith(k, "options.") || startsWith(k, "window.") || startsWith(k, "ui."))
        return true;
    return k == "client_id" || k == "redirect_uri" || k == "callback_port";
}

void Impl::addApp(ActionTable& t) {
    t["app.state"] = [](Impl& im, const Json&) {
        return im.c.state();
    };
    t["app.license"] = [](Impl& im, const Json&) {
        return im.licenseStatus(true);
    };
    t["app.activate"] = [](Impl& im, const Json& p) {
        std::string key = pstr(p, "key", 600);
        if (trim(key).empty())
            throw UserError("Paste your key first (it starts with VNGD-).");
        Json s = im.c.lic_->activate(trim(key));
        im.licenseStatus(true);
        im.log("ok",
               "Key accepted: " + s["title"].asStr() + (s["lifetime"].asBool() ? " (lifetime)" : "") + ".");
        // a key that was revoked is refused straight away
        try {
            im.checkBan(true);
        } catch (...) {
        }
        im.rev++;
        return im.licenseStatus(true);
    };
    t["app.deactivate"] = [](Impl& im, const Json&) {
        im.c.lic_->deactivate();
        im.log("info", "Key removed - back to the free plan.");
        im.rev++;
        return im.licenseStatus(true);
    };

    t["app.news"] = [](Impl& im, const Json& p) {
        if (pbool(p, "refresh", false)) {
            try {
                im.poll(false);
            } catch (...) {
            }
        }
        Json items = Json::array();
        int unread = 0;
        bool reach;
        {
            std::lock_guard<std::mutex> l(im.m);
            reach = im.newsReachable;
            for (const Json& n : im.news.arr()) {
                Json x = n;
                bool read = im.seen.count(n["id"].text()) > 0;
                x["read"] = read;
                if (!read)
                    unread++;
                items.push(x);
            }
        }
        return jobj({{"items", items}, {"unread", unread}, {"reachable", reach}});
    };
    t["app.newsRead"] = [](Impl& im, const Json& p) {
        {
            std::lock_guard<std::mutex> l(im.m);
            if (pbool(p, "all", false)) {
                for (const Json& n : im.news.arr())
                    im.seen.insert(n["id"].text());
            } else {
                std::string id = pstr(p, "id", 100);
                if (!id.empty())
                    im.seen.insert(id);
            }
            while (im.seen.size() > 400)
                im.seen.erase(im.seen.begin());
        }
        im.saveSeen();
        im.rev++;
        return jobj({{"ok", true}});
    };

    t["app.updateCheck"] = [](Impl& im, const Json&) {
        return im.checkUpdate(true);
    };
    t["app.updateInstall"] = [](Impl& im, const Json&) {
        return im.installUpdate();
    };
    t["app.restart"] = [](Impl& im, const Json&) {
        const Platform& pf = im.c.plat_;
        if (!pf.restart || pf.exePath.empty())
            throw UserError("I can't restart by myself here - close Vanguard and open it again.");
        if (!pf.restart(pf.exePath))
            throw UserError("Couldn't start Vanguard again - close it and open it yourself.");
        return jobj({{"ok", true}});
    };
    t["app.openUrl"] = [](Impl& im, const Json& p) {
        std::string u = trim(pstr(p, "url", 2000));
        if (!(startsWith(u, "https://") || startsWith(u, "http://")))
            throw UserError("I only open web addresses (http or https).");
        if (!im.c.plat_.openUrl || !im.c.plat_.openUrl(u))
            throw UserError("I couldn't open your browser - copy the link instead.");
        return jobj({{"ok", true}});
    };
    // only inside Vanguard's own data folder
    t["app.openPath"] = [](Impl& im, const Json& p) {
        std::string path = pstr(p, "path", 1000);
        if (path.empty())
            path = im.home;
        if (path.find("..") != std::string::npos || !startsWith(path, im.home))
            throw UserError("That's outside Vanguard's folder, so I won't open it.");
        if (!im.c.plat_.openPath || !im.c.plat_.openPath(path))
            throw UserError("I couldn't open that here.");
        return jobj({{"ok", true}});
    };

    t["app.setCfg"] = [](Impl& im, const Json& p) {
        std::string key = pstr(p, "key", 80);
        Json v = p["value"];
        if (!settable(key))
            throw UserError("That setting can't be changed from here.");
        if (key == "callback_port") {
            if (!v.isNumber() || v.asNum() < 1024 || v.asNum() > 65535 ||
                v.asNum() != (double)(long long)v.asNum())
                throw UserError("The port must be a number between 1024 and 65535 (8765 is the usual one).");
        }
        // the value has to be the same kind of thing as the setting (on/off, number, text) - the config would
        // quietly swap a wrong one for the default
        {
            const Json* def = &configDefaults();
            for (const std::string& part : split(key, '.'))
                def = def->isObj() ? &(*def)[part] : nullptr;
            if (!def || def->isNull() || def->isObj())
                throw UserError("That setting can't be changed from here.");
            bool same = (def->isBool() && v.isBool()) || (def->isNumber() && v.isNumber()) ||
                        (def->isStr() && v.isStr()) || (def->isArr() && v.isArr());
            if (!same)
                throw UserError("That value isn't allowed for this setting" +
                                std::string(def->isBool()     ? " (it is on or off)."
                                            : def->isNumber() ? " (it is a number)."
                                                              : "."));
        }
        if (v.isStr()) {
            std::string s = trim(v.asStr());
            if (key == "client_id" && !s.empty() && (!allDigits(s) || s.size() > 25))
                throw UserError(
                    "The Client ID is a number. Copy it from the Discord Developer Portal > your app > General Information.");
            v = s.size() > 2000 ? s.substr(0, 2000) : s;
        }
        bool needsStop =
            (key == "client_id" || key == "redirect_uri" || key == "callback_port") && im.verifyRunning();
        if (!im.cfg.set(key, v))
            throw UserError("That value isn't allowed" +
                            (im.cfg.lastError.empty() ? std::string(".") : " (" + im.cfg.lastError + ")."));
        if (needsStop) {
            im.stopVerify();
            im.log("info", "The verify page was stopped because you changed its settings - start it again.");
        }
        im.rev++;
        return jobj({{"ok", true}});
    };
    t["app.setSecret"] = [](Impl& im, const Json& p) {
        std::string name = pstr(p, "name", 40);
        if (name != "bot_token" && name != "client_secret")
            throw UserError("Unknown secret.");
        std::string v = trim(pstr(p, "value", 400));
        if (v.size() >= 2 &&
            ((v.front() == '"' && v.back() == '"') || (v.front() == '\'' && v.back() == '\'')))
            v = trim(v.substr(1, v.size() - 2));
        if (name == "bot_token" && startsWith(lower(v), "bot "))
            v = trim(v.substr(4));
        for (char ch : v)
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n')
                throw UserError(
                    "That has a space in it - copy it again, it's one long piece of text with no spaces.");
        if (name == "bot_token" && !v.empty() && (v.size() < 50 || std::count(v.begin(), v.end(), '.') != 2))
            im.log(
                "warn",
                "That doesn't look like a bot token (they look like AAAA.BBBB.CCCC and are about 70 characters). I saved it anyway - press Connect to test it.");
        if (!im.cfg.secretSet(name, v))
            throw UserError("I couldn't save that" +
                            (im.cfg.lastError.empty() ? std::string(".") : " (" + im.cfg.lastError + ")."));
        if (name == "bot_token") {
            {
                std::lock_guard<std::mutex> l(im.m);
                im.me = Json();
                im.app = Json();
                im.guilds.clear();
                im.targetChannels.clear();
                im.targetLoaded = false;
            }
            im.log(
                "ok",
                v.empty()
                    ? "Bot token removed."
                    : "Bot token saved. Press Connect on the Connect page (if the bot was running, press Stop then Start).");
        } else {
            im.log("ok", v.empty() ? "Client Secret removed." : "Client Secret saved.");
            if (im.verifyRunning()) {
                im.stopVerify();
                im.log("info", "The verify page was stopped - start it again.");
            }
        }
        im.rev++;
        return jobj({{"ok", true}, {"has", !v.empty()}});
    };
    t["app.resetSettings"] = [](Impl& im, const Json&) {
        im.stopVerify();
        if (!im.cfg.reset())
            throw UserError("I couldn't reset the settings" +
                            (im.cfg.lastError.empty() ? std::string(".") : " (" + im.cfg.lastError + ")."));
        {
            std::lock_guard<std::mutex> l(im.m);
            if (im.cfg.str("source").empty()) {
                im.snapP.reset();
                im.snapLabel.clear();
            }
            if (im.cfg.str("target_guild").empty()) {
                im.targetChannels.clear();
                im.targetLoaded = false;
            }
        }
        im.log("info", "Settings are back to the defaults (your servers, logins and keys were kept).");
        im.rev++;
        return jobj({{"ok", true}});
    };
}

}  // namespace vg
