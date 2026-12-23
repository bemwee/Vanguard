#include "controller_impl.h"
#include <algorithm>
#include <chrono>

namespace vg {

// Small helpers
static std::string cutUtf8(const std::string& s, size_t max) {
    if (s.size() <= max)
        return s;
    size_t n = max;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80)
        n--;
    return s.substr(0, n);
}

std::string pstr(const Json& p, const char* k, size_t max) {
    const Json& v = p[k];
    return cutUtf8(v.isStr()    ? v.asStr()
                   : v.isNull() ? std::string()
                   : v.isBool() ? (v.asBool() ? "true" : "false")
                                : v.text(),
                   max);
}

bool pbool(const Json& p, const char* k, bool d) {
    const Json& v = p[k];
    return v.isBool() ? v.asBool() : v.isNumber() ? v.asNum() != 0 : d;
}

long long pint(const Json& p, const char* k, long long d, long long lo, long long hi) {
    return mod::clampNum(p[k], d, lo, hi);
}

// Impl: logging and the one-at-a-time task runner
Controller::Impl::Impl(Controller& ctl)
    : c(ctl),
      net(ctl.net_),
      cfg(*ctl.cfg_),
      home(ctl.home_),
      api(ctl.net_, ""),
      store(pathJoin(ctl.home_, "logins.json")) {
    api.cancel = &cancel;
    updater.reset(new Updater(net, ctl.opt_.version, ctl.opt_.repo));
    updater->api = ctl.opt_.githubApi;
    updater->publicKeyHex = ctl.opt_.publicKeyHex;
    accounts.reset(new Accounts(net, home, ctl.opt_.signIn));
    accounts->openUrl = ctl.plat_.openUrl;
    accounts->changed = [this] {
        rev++;
    };
    loadSeen();
    loadOwner();
}

void Controller::Impl::log(const std::string& level, const std::string& text) {
    std::string ts = hhmmss(), line;
    {
        std::lock_guard<std::mutex> l(lm);
        lines.push_back({++logSeq, ts, level, text});
        while (lines.size() > 1000)
            lines.pop_front();
    }
    rev++;
    std::string path = pathJoin(home, "restore.log");
    try {
        if (fileSize(path) > 1000000) {
            removeFile(path + ".old");
            renameFile(path, path + ".old");
        }
        appendFile(path, ts + " [" + level + "] " + text + "\n");
        // a log-file problem must never stop the work
    } catch (...) {
    }
}

void Controller::Impl::progress(long long d, long long t, const std::string& x) {
    pDone = d;
    pTotal = t;
    std::lock_guard<std::mutex> l(m);
    pText = x;
}

void Controller::Impl::join() {
    std::thread t;
    {
        std::lock_guard<std::mutex> l(m);
        if (worker.joinable())
            t = std::move(worker);
    }
    if (t.joinable())
        t.join();
}

bool Controller::Impl::runTask(const std::string& name, std::function<void()> fn, bool queue) {
    std::string stillBusy;
    {
        std::lock_guard<std::mutex> l(m);
        if (!busy.empty()) {
            // a quick load: it runs right after the current one
            if (queue && isLoader(busy)) {
                queued.push_back({name, fn});
                return true;
            }
            stillBusy = busy;
        } else {
            busy = name;
            cancel.clear();
            pDone = 0;
            pTotal = 0;
            pText.clear();
        }
    }
    if (!stillBusy.empty()) {
        log("warn", "Please wait - '" + stillBusy + "' is still running (or press Cancel).");
        return false;
    }
    rev++;
    join();
    std::lock_guard<std::mutex> l(m);
    worker = std::thread([this, name, fn] { taskMain(name, fn); });
    return true;
}

void Controller::Impl::taskMain(std::string name, std::function<void()> fn) {
    for (;;) {
        try {
            fn();
        } catch (const Cancelled&) {
            log("warn", name + ": cancelled.");
        } catch (const ApiError& e) {
            log("error", name + ": " + e.what());
        } catch (const UserError& e) {
            log("error", name + ": " + e.what());
        } catch (const std::exception& e) {
            log("error", name + ": unexpected problem - " + e.what() + "  (details in error_log.txt)");
            appendFile(pathJoin(home, "error_log.txt"), isoUtc() + " " + name + ": " + e.what() + "\n");
        }
        std::pair<std::string, std::function<void()>> next;
        {
            std::lock_guard<std::mutex> l(m);
            if (queued.empty()) {
                busy.clear();
                pDone = 0;
                pTotal = 0;
                pText.clear();
                rev++;
                return;
            }
            next = queued.front();
            queued.erase(queued.begin());
            busy = next.first;
        }
        name = next.first;
        fn = next.second;
    }
}

// Controller
static std::string legacyActivationsPath(const ControllerOptions& o) {
    if (!o.legacyActivations.empty())
        return o.legacyActivations;
    std::string a = envVar("APPDATA");
    return a.empty() ? std::string() : pathJoin(pathJoin(a, "Vanguard"), "activations.json");
}

Controller::Controller(Net* net, Config* cfg, const std::string& home, const Platform& plat,
                       const ControllerOptions& opt)
    : net_(net), cfg_(cfg), home_(home), plat_(plat), opt_(opt) {
    makeDirs(home);
    // keeps the version number inside the exe
    (void)versionMarker();
    machine_ = opt.machineId.empty() ? vg::machineId() : opt.machineId;
    lic_.reset(new LicenseState(cfg, home, machine_, legacyActivationsPath(opt)));
    lic_->publicKeyHex = opt.publicKeyHex;
    opt_.engine.premium = [this] {
        return lic_->premium();
    };
    engine_.reset(new Engine(net, cfg, home, opt_.engine));
    impl_.reset(new Impl(*this));
    if (!plat.exePath.empty())
        Updater::cleanup(plat.exePath);
    // the ban list is checked before anything else runs
    try {
        std::string t;
        if (readFile(pathJoin(home, "ban_state.json"), t)) {
            Json j = Json::parse(t);
            if (j["banned"].asBool() && j["machine"].asStr() == machine_)
                banned_ = j["message"].asStr().empty() ? "Your access to Vanguard has been revoked."
                                                       : j["message"].asStr();
        }
    } catch (...) {
    }
    if (opt.threads) {
        engine_->begin();
        impl_->poller = std::thread([this] {
            Impl& im = *impl_;
            std::unique_lock<std::mutex> l(im.pm);
            im.pcv.wait_for(l, std::chrono::milliseconds(1500), [&] { return im.stop.load(); });
            if (!im.stop && cfg_->hasSecret("bot_token")) {
                l.unlock();
                async("app.connect", Json::object(), nullptr);
                l.lock();
            }
            while (!im.stop) {
                l.unlock();
                try {
                    im.poll(false);
                } catch (...) {
                }
                l.lock();
                im.pcv.wait_for(l, std::chrono::milliseconds((long long)(opt_.pollSeconds * 1000)),
                                [&] { return im.stop.load(); });
            }
        });
    }
}

Controller::~Controller() {
    shutdown();
}

void Controller::shutdown() {
    Impl& im = *impl_;
    if (im.shut)
        return;
    im.shut = true;
    im.stop = true;
    im.pcv.notify_all();
    im.cancel.set();
    if (im.poller.joinable())
        im.poller.join();
    {
        std::lock_guard<std::mutex> l(im.jm);
        im.poolStop = true;
    }
    im.jcv.notify_all();
    for (auto& t : im.pool) {
        if (t.joinable())
            t.join();
    }
    im.pool.clear();
    im.accounts->stop();
    im.stopVerify();
    im.join();
    try {
        engine_->shutdown();
    } catch (...) {
    }
}

std::vector<Controller::LogLine> Controller::logLines(size_t max) const {
    Impl& im = *impl_;
    std::lock_guard<std::mutex> l(im.lm);
    std::vector<LogLine> out;
    size_t n = im.lines.size(), from = n > max ? n - max : 0;
    for (size_t i = from; i < n; i++)
        out.push_back(im.lines[i]);
    return out;
}

void Controller::log(const std::string& level, const std::string& text) {
    impl_->log(level, text);
}

// Calling
static const std::set<std::string>& bannedMayCall() {
    static const std::set<std::string> s = {"app.state",       "app.license",       "app.activate",
                                            "app.deactivate",  "app.news",          "app.newsRead",
                                            "app.updateCheck", "app.updateInstall", "app.restart"};
    return s;
}

Json Controller::Impl::invoke(const std::string& name, const Json& params) {
    {
        std::string b = c.bannedMessage();
        if (!b.empty() && !bannedMayCall().count(name))
            throw UserError(b);
    }

    // the next state() sees what this action changed
    struct Fresh {
        Impl& im;

        ~Fresh() {
            std::lock_guard<std::mutex> l(im.sm);
            im.stateAt = 0;
        }
    } fresh{*this};

    const ActionTable& t = table();
    auto it = t.find(name);
    if (it != t.end())
        return it->second(*this, params.isObj() ? params : Json::object());
    if (name.find('.') != std::string::npos)
        throw UserError("Unknown action.");
    return botInvoke(*c.engine_, name, params);
}

Json Controller::call(const std::string& name, const Json& params) {
    return impl_->invoke(name, params);
}

void Controller::async(const std::string& name, const Json& params, Done done) {
    Impl& im = *impl_;
    pending_++;
    {
        std::lock_guard<std::mutex> l(im.jm);
        if (im.pool.empty()) {
            for (int i = 0; i < 4; i++)
                im.pool.emplace_back([&im] {
                    for (;;) {
                        std::function<void()> job;
                        {
                            std::unique_lock<std::mutex> l2(im.jm);
                            im.jcv.wait(l2, [&] { return im.poolStop || !im.jobs.empty(); });
                            if (im.poolStop && im.jobs.empty())
                                return;
                            job = std::move(im.jobs.front());
                            im.jobs.pop_front();
                        }
                        job();
                    }
                });
        }
        im.jobs.push_back([this, &im, name, params, done] {
            Result r;
            try {
                r.data = im.invoke(name, params);
            } catch (const Cancelled&) {
                r.ok = false;
                r.error = "Cancelled.";
            } catch (const UserError& e) {
                r.ok = false;
                r.error = e.what();
            } catch (const ApiError& e) {
                r.ok = false;
                r.error = e.what();
            } catch (const std::exception& e) {
                r.ok = false;
                r.error = std::string("Something unexpected went wrong: ") + e.what() +
                          " (details in error_log.txt)";
                appendFile(pathJoin(home_, "error_log.txt"), isoUtc() + " " + name + ": " + e.what() + "\n");
            }
            std::lock_guard<std::mutex> l3(im.dm);
            im.doneQ.push_back([this, done, r] {
                if (done)
                    done(r);
                pending_--;
            });
        });
    }
    im.jcv.notify_one();
}

void Controller::pump() {
    std::vector<std::function<void()>> q;
    {
        std::lock_guard<std::mutex> l(impl_->dm);
        q.swap(impl_->doneQ);
    }
    for (auto& f : q)
        f();
}

bool Controller::settle(int maxMs) {
    long long end = nowMs() + maxMs;
    while (nowMs() < end) {
        pump();
        bool idle = pending_.load() == 0 && impl_->busyNow().empty();
        {
            std::lock_guard<std::mutex> l(impl_->dm);
            idle = idle && impl_->doneQ.empty();
        }
        if (idle)
            return true;
        sleepMs(4);
    }
    pump();
    return false;
}

std::vector<std::string> Controller::actionNames() {
    std::vector<std::string> v;
    for (const auto& kv : Impl::table())
        v.push_back(kv.first);
    for (const auto& n : botApiNames())
        v.push_back(n);
    return v;
}

const Controller::Impl::ActionTable& Controller::Impl::table() {
    static const ActionTable t = [] {
        ActionTable x;
        addApp(x);
        addRestore(x);
        addOwner(x);
        addAccount(x);
        return x;
    }();
    return t;
}

// State for the screen
Json Controller::state() {
    Impl& im = *impl_;
    double now = nowSec();
    // anything that changes what the pages show bumps rev
    {
        std::lock_guard<std::mutex> l(im.sm);
        if (now - im.stateAt < 0.15 && im.cachedState.isObj() &&
            im.cachedState["rev"].asInt() == im.rev.load())
            return im.cachedState;
    }
    // read BEFORE looking at anything: a change made while this is being built bumps rev past it, so the copy
    // is never kept as current
    long long rev0 = im.rev.load();
    Json lic = im.licenseStatus();
    std::shared_ptr<const Json> sp = im.getSnap();
    Json snapV;
    if (sp)
        snapV = jobj({{"id", (*sp)["guild"]["id"].asStr()},
                      {"name", (*sp)["guild"]["name"].asStr()},
                      {"channels", (long long)(*sp)["channels"].size()},
                      {"members", (long long)(*sp)["members"].size()},
                      {"label", im.snapLabel},
                      {"taken_at", (*sp)["taken_at"].asNum()},
                      {"members_error", (*sp)["members_error"].asStr()}});
    Json guilds = Json::array();
    size_t tcount = 0;
    bool tloaded = false;
    Json me, report;
    std::string busy, ptext;
    {
        std::lock_guard<std::mutex> l(im.m);
        for (const Json& g : im.guilds)
            guilds.push(jobj({{"id", g["id"].text()}, {"name", g["name"].asStr()}}));
        tcount = im.targetChannels.size();
        tloaded = im.targetLoaded;
        me = im.me;
        busy = im.busy;
        ptext = im.pText;
        report = im.lastReport;
    }
    long long inc = (long long)im.includedChannelIds().size(),
              totalCh = sp ? (long long)(*sp)["channels"].size() : 0;
    long long mc[3];
    im.memberCounts(mc);
    Json cfgv = jobj({{"client_id", cfg_->str("client_id")},
                      {"redirect_uri", cfg_->str("redirect_uri")},
                      {"callback_port", cfg_->num("callback_port")},
                      {"source", cfg_->str("source")},
                      {"target_guild", cfg_->str("target_guild")},
                      {"options", cfg_->get("options")},
                      {"window", cfg_->get("window")},
                      {"ui", cfg_->get("ui")},
                      {"has_bot_token", cfg_->hasSecret("bot_token")},
                      {"has_client_secret", cfg_->hasSecret("client_secret")},
                      {"last_error", cfg_->lastError},
                      {"last_saved", cfg_->lastSaved}});
    Json verify = jobj({{"running", im.verifyRunning()},
                        {"problem", im.redirectProblem()},
                        {"public", im.verifyPublic()},
                        {"logins", (long long)im.store.count()},
                        {"port", cfg_->num("callback_port")}});
    int unread = 0;
    size_t total = 0;
    {
        std::lock_guard<std::mutex> l(im.m);
        for (const Json& n : im.news.arr()) {
            total++;
            if (!im.seen.count(n["id"].text()))
                unread++;
        }
    }
    Json st = jobj(
        {{"version", opt_.version},
         {"machine_id", machine_},
         {"banned", bannedMessage()},
         {"rev", rev0},
         {"connected", me.isObj()},
         {"bot_name", me.isObj() ? me["username"].asStr() : std::string()},
         {"busy", busy},
         {"progress", jobj({{"done", im.pDone.load()}, {"total", im.pTotal.load()}, {"text", ptext}})},
         {"guilds", guilds},
         {"snap", snapV},
         {"target_loaded", tloaded},
         {"target_channels", (long long)tcount},
         {"channel_counts", jarr({inc, totalCh})},
         {"member_counts", jarr({mc[0], mc[1], mc[2]})},
         {"cfg", cfgv},
         {"verify", verify},
         {"engine", engine_->state()},
         {"license", lic},
         {"news", jobj({{"count", (long long)total}, {"unread", unread}, {"reachable", im.newsReachable}})},
         {"update", im.updateView()},
         {"owner", im.ownerState()},
         {"account", im.accountView()},
         {"report", report},
         {"pending", pending_.load()}});
    {
        std::lock_guard<std::mutex> l(im.sm);
        im.cachedState = st;
        im.stateAt = now;
    }
    return st;
}

}  // namespace vg
