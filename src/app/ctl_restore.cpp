// ctl_restore.cpp - the restore tools: read a server, tick channels and members, copy channels, pull verified
// members, the verify page.
#include "controller_impl.h"
#include <algorithm>

namespace vg {
using Impl = Controller::Impl;

static const char* statusText(const std::string& s) {
    if (s == "verified")
        return "Verified";
    if (s == "not_verified")
        return "Not verified";
    if (s == "expired")
        return "Must re-verify";
    if (s == "bot")
        return "Bot";
    return "Login only";
}

static std::string fmtWhen(double t) {
    // 20260131_235959
    std::string s = stampOf(t);
    if (s.size() < 13)
        return "";
    return s.substr(0, 4) + "-" + s.substr(4, 2) + "-" + s.substr(6, 2) + " " + s.substr(9, 2) + ":" +
           s.substr(11, 2);
}

std::string Impl::snapKey() {
    auto sp = getSnap();
    return sp ? (*sp)["guild"]["id"].text() : std::string();
}

// Connecting + reading servers
void Impl::connectTask() {
    std::string token = cfg.secretGet("bot_token");
    if (token.empty()) {
        log("error", "Paste your bot token on the Connect page first.");
        return;
    }
    api.token = token;
    {
        std::lock_guard<std::mutex> l(m);
        me = Json();
    }
    Json who = api.me();
    Json application = api.application();
    std::vector<Json> gl = api.myGuilds();
    {
        std::lock_guard<std::mutex> l(m);
        me = who;
        app = application;
        guilds = gl;
    }
    if (cfg.str("client_id").empty() && application["id"].isStr())
        cfg.set("client_id", application["id"].asStr());
    log("ok", "Connected as " + who["username"].asStr() + " - the bot is in " + std::to_string(gl.size()) +
                  " server(s).");
    rev++;
    loadSource();
    loadTarget();
}

void Impl::loadSource() {
    std::string key = cfg.str("source");
    if (key.empty())
        return;
    std::shared_ptr<const Json> got;
    std::string label;
    if (startsWith(key, "snap:")) {
        Json s = loadSnapshot(pathJoin(snapshotDir(home), baseName(key.substr(5))));
        if (cfg.str("source") != key)
            return;
        got = std::make_shared<const Json>(s);
        label = "saved copy";
        log("ok", "Loaded saved copy of '" + s["guild"]["name"].asStr() +
                      "': " + std::to_string(s["channels"].size()) + " channels, " +
                      std::to_string(s["members"].size()) + " members.");
    } else if (startsWith(key, "guild:")) {
        if (!connected()) {
            log("warn", "Connect first (Connect page) to read a live server.");
            return;
        }
        Json s = takeSnapshot(
            api, key.substr(6), [this](long long d, long long t, const std::string& x) { progress(d, t, x); },
            [this](const std::string& l, const std::string& t) { log(l, t); });
        // the person picked something else meanwhile
        if (cfg.str("source") != key)
            return;
        got = std::make_shared<const Json>(s);
        label = "live";
        log("ok", "Read '" + s["guild"]["name"].asStr() + "': " + std::to_string(s["channels"].size()) +
                      " channels, " + std::to_string(s["members"].size()) + " members.");
        if (cfg.flag("options.auto_snapshot"))
            log("info", "Saved a copy so you can still restore if this server is lost: " +
                            baseName(saveSnapshot(home, s)));
    } else {
        log("error", "Unknown source.");
        return;
    }
    {
        std::lock_guard<std::mutex> l(m);
        snapP = got;
        snapLabel = label;
    }
    rev++;
}

void Impl::loadTarget() {
    std::string gid = cfg.str("target_guild");
    if (gid.empty() || !connected())
        return;
    std::vector<Json> ch = api.channels(gid);
    if (cfg.str("target_guild") != gid)
        return;
    {
        std::lock_guard<std::mutex> l(m);
        targetChannels = ch;
        targetLoaded = true;
    }
    rev++;
}

Json Impl::sourceOptions() {
    Json out = Json::array();
    {
        std::lock_guard<std::mutex> l(m);
        for (const Json& g : guilds)
            out.push(jobj({{"key", "guild:" + g["id"].text()},
                           {"label", "Server: " + (g["name"].asStr().empty() ? std::string("?")
                                                                             : g["name"].asStr())}}));
    }
    for (const SnapInfo& s : listSnapshots(home))
        out.push(jobj({{"key", "snap:" + s.file},
                       {"label", "Saved copy: " + s.name + " (" + fmtWhen(s.when) + ", " +
                                     std::to_string(s.members) + " members)"}}));
    return out;
}

// Channels
Json Impl::channelsView(const std::string& filter) {
    auto sp = getSnap();
    Json rows = Json::array();
    if (!sp)
        return rows;
    std::vector<Json> target;
    bool tloaded;
    {
        std::lock_guard<std::mutex> l(m);
        target = targetChannels;
        tloaded = targetLoaded;
    }
    std::set<std::string> excl = cfg.excluded("channels_excluded", snapKey());
    std::map<std::string, std::string> names;
    for (const Json& c : (*sp)["channels"].arr())
        names[c["id"].text()] = c["name"].asStr();
    std::map<std::string, std::string> tNames;
    for (const Json& c : target)
        tNames[c["id"].text()] = c["name"].asStr();
    std::set<std::string> have, tgtCat;
    for (const Json& c : target) {
        if (c["type"].asInt() == 4) {
            tgtCat.insert(lower(c["name"].asStr()));
            continue;
        }
        auto it = tNames.find(c["parent_id"].text());
        have.insert(lower(c["name"].asStr()) + "|" + lower(it == tNames.end() ? std::string() : it->second));
    }
    std::vector<Json> cats;
    std::map<std::string, std::vector<Json>> kids;
    std::vector<Json> loose;
    for (const Json& c : (*sp)["channels"].arr()) {
        if (c["type"].asInt() == 4) {
            cats.push_back(c);
            continue;
        }
        std::string pid = c["parent_id"].text();
        if (!pid.empty() && names.count(pid))
            kids[pid].push_back(c);
        else
            loose.push_back(c);
    }
    auto byPos = [](const Json& a, const Json& b) {
        return a["position"].asInt() < b["position"].asInt();
    };
    std::stable_sort(cats.begin(), cats.end(), byPos);
    std::stable_sort(loose.begin(), loose.end(), byPos);
    for (auto& kv : kids)
        std::stable_sort(kv.second.begin(), kv.second.end(), byPos);
    std::string needle = lower(trim(filter));
    auto row = [&](const Json& c, int depth) {
        bool isCat = c["type"].asInt() == 4;
        std::string nm = c["name"].asStr();
        std::string pname = names.count(c["parent_id"].text()) ? names[c["parent_id"].text()] : std::string();
        bool present = isCat ? tgtCat.count(lower(nm)) > 0 : have.count(lower(nm) + "|" + lower(pname)) > 0;
        return jobj({{"id", c["id"].text()},
                     {"name", nm},
                     {"type", c["type"].asInt()},
                     {"type_name", channelTypeName(c["type"].asInt())},
                     {"is_cat", isCat},
                     {"parent_id", c["parent_id"].text()},
                     {"depth", depth},
                     {"included", excl.count(c["id"].text()) == 0},
                     {"in_target", tloaded ? Json(present) : Json()}});
    };
    auto hit = [&](const Json& c) {
        return needle.empty() || lower(c["name"].asStr()).find(needle) != std::string::npos;
    };
    for (const Json& c : loose)
        if (hit(c))
            rows.push(row(c, 0));
    for (const Json& cat : cats) {
        std::vector<Json> shown;
        for (const Json& c : kids[cat["id"].text()])
            if (needle.empty() || hit(c) || hit(cat))
                shown.push_back(c);
        if (!needle.empty() && shown.empty() && !hit(cat))
            continue;
        rows.push(row(cat, 0));
        for (const Json& c : shown)
            rows.push(row(c, 1));
    }
    return rows;
}

std::vector<std::string> Impl::includedChannelIds() {
    std::vector<std::string> out;
    auto sp = getSnap();
    if (!sp)
        return out;
    std::set<std::string> excl = cfg.excluded("channels_excluded", snapKey());
    for (const Json& c : (*sp)["channels"].arr())
        if (!excl.count(c["id"].text()))
            out.push_back(c["id"].text());
    return out;
}

// Members
std::string Impl::memberStatus(const Json& m) {
    if (m["bot"].asBool())
        return "bot";
    Login l;
    if (!store.get(m["id"].text(), l))
        return "not_verified";
    return l.invalid ? "expired" : "verified";
}

Json Impl::allMembers() {
    Json out = Json::array();
    std::set<std::string> have;
    auto sp = getSnap();
    if (sp)
        for (const Json& m : (*sp)["members"].arr()) {
            have.insert(m["id"].text());
            out.push(m);
        }
    for (const std::string& uid :
         // people who verified but are not in the list: a missing list never blocks anyone
         store.ids()) {
        if (have.count(uid))
            continue;
        Login l;
        store.get(uid, l);
        out.push(jobj({{"id", uid},
                       {"username", l.username.empty() ? uid : l.username},
                       {"global_name", Json()},
                       {"nick", Json()},
                       {"roles", Json::array()},
                       {"bot", false},
                       {"joined_at", Json()},
                       {"login_only", true}}));
    }
    return out;
}

Json Impl::membersView(const std::string& text, const std::string& status, size_t limit) {
    std::string key = snapKey();
    if (key.empty())
        key = "logins";
    std::set<std::string> excl = cfg.excluded("members_excluded", key);
    std::string needle = lower(trim(text));
    Json rows = Json::array();
    long long matching = 0;
    Json all = allMembers();
    for (const Json& m : all.arr()) {
        std::string st = memberStatus(m);
        if (status != "all" && !status.empty() && st != status)
            continue;
        std::string name = m["nick"].isStr() && !m["nick"].asStr().empty() ? m["nick"].asStr()
                           : m["global_name"].isStr() && !m["global_name"].asStr().empty()
                               ? m["global_name"].asStr()
                           : !m["username"].asStr().empty() ? m["username"].asStr()
                                                            : m["id"].text();
        if (!needle.empty() &&
            lower(name + " " + m["username"].asStr() + " " + m["id"].text()).find(needle) ==
                std::string::npos)
            continue;
        matching++;
        if (rows.size() < limit)
            rows.push(jobj({{"id", m["id"].text()},
                            {"name", name},
                            {"username", m["username"].asStr()},
                            {"status", st},
                            {"status_text", statusText(st)},
                            {"included", excl.count(m["id"].text()) == 0},
                            {"bot", st == "bot"},
                            {"extra", m["login_only"].asBool()}}));
    }
    return jobj({{"rows", rows}, {"matching", matching}, {"total", (long long)all.size()}});
}

void Impl::memberCounts(long long out[3]) {
    static std::mutex mu;
    std::lock_guard<std::mutex> l(mu);
    long long r = rev.load();
    if (mcRev != r) {
        std::string key = snapKey();
        if (key.empty())
            key = "logins";
        std::set<std::string> excl = cfg.excluded("members_excluded", key);
        long long tv = 0, v = 0, total = 0;
        Json all = allMembers();
        for (const Json& m : all.arr()) {
            total++;
            if (memberStatus(m) == "verified") {
                v++;
                if (!excl.count(m["id"].text()))
                    tv++;
            }
        }
        mcVals[0] = tv;
        mcVals[1] = v;
        mcVals[2] = total;
        mcRev = r;
    }
    out[0] = mcVals[0];
    out[1] = mcVals[1];
    out[2] = mcVals[2];
}

std::vector<std::string> Impl::selectedMemberIds() {
    Json v = membersView("", "all", (size_t)-1);
    bool onlyVerified = cfg.flag("options.only_verified"), skipBots = cfg.flag("options.skip_bots");
    std::vector<std::string> out;
    for (const Json& r : v["rows"].arr())
        if (r["included"].asBool() && !(r["bot"].asBool() && skipBots) &&
            !(onlyVerified && r["status"].asStr() != "verified"))
            out.push_back(r["id"].asStr());
    return out;
}

std::string Impl::preflight(const std::string& what) {
    if (!connected())
        return "Connect your bot first (Connect page).";
    auto sp = getSnap();
    if (!sp)
        return "Pick the inactive (old) server or a saved copy as the Source at the top.";
    std::string tgt = cfg.str("target_guild");
    if (tgt.empty())
        return "Pick the active (new) server as the Target at the top.";
    if ((*sp)["guild"]["id"].text() == tgt)
        return "The source and the target are the same server - pick two different ones.";
    if (what == "channels" && includedChannelIds().empty())
        return "No channels are ticked.";
    if (what == "members") {
        if (cfg.secretGet("client_secret").empty() || cfg.str("client_id").empty())
            return "Fill in the Client ID and Client Secret (Connect page) - they are needed to refresh member logins.";
        if (selectedMemberIds().empty())
            return cfg.flag("options.only_verified") ? "No members are ready: nobody ticked has verified yet."
                                                     : "No members are ticked.";
    }
    return "";
}

// Reports
static Json pairs(const std::vector<std::pair<std::string, std::string>>& v) {
    Json a = Json::array();
    for (const auto& p : v)
        a.push(jarr({p.first, p.second}));
    return a;
}

static Json strs(const std::vector<std::string>& v) {
    Json a = Json::array();
    for (const auto& s : v)
        a.push(s);
    return a;
}

// The verify page (a tiny listener on this computer; Discord needs an address to send the "I approve" to)
struct Url {
    std::string scheme, host, path;
    long long port = 0;
    bool ok = false;
};

static Url parseUrl(const std::string& u) {
    Url r;
    size_t p = u.find("://");
    if (p == std::string::npos)
        return r;
    r.scheme = lower(u.substr(0, p));
    std::string rest = u.substr(p + 3);
    size_t slash = rest.find_first_of("/?#");
    std::string auth = slash == std::string::npos ? rest : rest.substr(0, slash);
    r.path = slash == std::string::npos ? "" : rest.substr(slash);
    size_t q = r.path.find_first_of("?#");
    if (q != std::string::npos)
        r.path = r.path.substr(0, q);
    size_t colon = auth.rfind(':'), bracket = auth.find(']');
    // "[::1]" has colons but no port
    bool noPort = colon == std::string::npos || (bracket != std::string::npos && colon < bracket);
    r.host = lower(noPort ? auth : auth.substr(0, colon));
    std::string ps = noPort ? std::string() : auth.substr(colon + 1);
    if (!ps.empty()) {
        if (!allDigits(ps) || ps.size() > 5)
            return r;
        r.port = std::stoll(ps);
    } else
        r.port = r.scheme == "https" ? 443 : 80;
    r.ok = !r.host.empty() && (r.scheme == "http" || r.scheme == "https");
    return r;
}

std::string Impl::redirectProblem() {
    static const char* const kShape =
        "Redirect address must look like http://localhost:8765/callback (it has to end in /callback).";
    Url u = parseUrl(cfg.str("redirect_uri"));
    std::string path = u.path;
    while (!path.empty() && path.back() == '/')
        path.pop_back();
    if (!u.ok || path != "/callback")
        return kShape;
    if ((u.host == "localhost" || u.host == "127.0.0.1") && u.port != (long long)cfg.num("callback_port"))
        return "The redirect address uses port " + std::to_string(u.port) +
               " but the verify page listens on port " + std::to_string((long long)cfg.num("callback_port")) +
               ".";
    return "";
}

bool Impl::verifyPublic() {
    Url u = parseUrl(cfg.str("redirect_uri"));
    return !(u.host == "localhost" || u.host == "127.0.0.1" || u.host == "[::1]" || u.host == "::1" ||
             u.host.empty());
}

std::string Impl::verifyLink() {
    std::string cid = cfg.str("client_id");
    if (cid.empty())
        return "";
    if (cfg.str("oauth_state").empty())
        cfg.set("oauth_state", randomHex(18));
    return authorizeUrl(cid, cfg.str("redirect_uri"), cfg.str("oauth_state"));
}

bool Impl::startVerify() {
    if (verifyRunning())
        return true;
    std::string cid = cfg.str("client_id"), csec = cfg.secretGet("client_secret");
    if (cid.empty() || csec.empty()) {
        log("error", "Fill in the Client ID and Client Secret first (Connect page).");
        return false;
    }
    std::string why = redirectProblem();
    if (!why.empty()) {
        log("error", why);
        return false;
    }
    if (cfg.str("oauth_state").empty())
        cfg.set("oauth_state", randomHex(18));
    std::string uri = cfg.str("redirect_uri");
    // its own, so pressing Cancel on a job can't break verifying
    verifyApi.reset(new Api(net, cfg.secretGet("bot_token")));
    Api* va = verifyApi.get();
    CallbackServer::OnCode onCode = [this, va, cid, csec, uri](const std::string& code) {
        return verifyCode(*va, store, cid, csec, uri, code);
    };
    CallbackServer::OnEvent onEvent = [this](const std::string& kind, const std::string& text) {
        log(kind == "verified" ? "ok" : "error", text);
    };
    server.reset(new CallbackServer((int)cfg.num("callback_port"), cfg.str("oauth_state"), onCode, onEvent));
    std::string err;
    if (!server->start(err)) {
        server.reset();
        log("error", "Couldn't start the verify page on port " +
                         std::to_string((long long)cfg.num("callback_port")) + " (" + err +
                         "). Something else is using it - change 'Port' on the Connect page.");
        return false;
    }
    log("ok", "Verify page is running on port " + std::to_string(server->port()) + ".");
    return true;
}

void Impl::stopVerify() {
    if (server) {
        server->stop();
        server.reset();
        log("info", "Verify page stopped.");
    }
}

// The actions
void Impl::addRestore(ActionTable& t) {
    t["app.connect"] = [](Impl& im, const Json&) {
        return jobj({{"started", im.runTask("Connect", [&im] { im.connectTask(); })}});
    };
    t["app.refreshGuilds"] = [](Impl& im, const Json&) {
        return jobj({{"started", im.runTask("Refresh servers", [&im] {
                          std::vector<Json> g = im.api.myGuilds();
                          {
                              std::lock_guard<std::mutex> l(im.m);
                              im.guilds = g;
                          }
                          im.rev++;
                      })}});
    };
    t["app.sourceOptions"] = [](Impl& im, const Json&) {
        return im.sourceOptions();
    };
    t["app.setSource"] = [](Impl& im, const Json& p) {
        std::string b = im.busyNow();
        if (!b.empty() && !isLoader(b)) {
            im.log("warn", "Wait for '" + b + "' to finish (or press Cancel) before changing servers.");
            return jobj({{"ok", false}});
        }
        std::string key = pstr(p, "key", 300);
        im.cfg.set("source", key);
        {
            std::lock_guard<std::mutex> l(im.m);
            im.snapP.reset();
            im.snapLabel.clear();
        }
        im.rev++;
        if (!key.empty())
            im.runTask("Load source", [&im] { im.loadSource(); }, true);
        return jobj({{"ok", true}});
    };
    t["app.setTarget"] = [](Impl& im, const Json& p) {
        std::string b = im.busyNow();
        if (!b.empty() && !isLoader(b)) {
            im.log("warn", "Wait for '" + b + "' to finish (or press Cancel) before changing servers.");
            return jobj({{"ok", false}});
        }
        std::string gid = pstr(p, "gid", 40);
        im.cfg.set("target_guild", gid);
        {
            std::lock_guard<std::mutex> l(im.m);
            im.targetChannels.clear();
            im.targetLoaded = false;
        }
        im.rev++;
        if (!gid.empty())
            im.runTask("Load active server", [&im] { im.loadTarget(); }, true);
        return jobj({{"ok", true}});
    };
    t["app.reloadSource"] = [](Impl& im, const Json&) {
        return jobj({{"started", im.runTask("Load source", [&im] { im.loadSource(); })}});
    };
    t["app.channels"] = [](Impl& im, const Json& p) {
        return im.channelsView(pstr(p, "filter", 100));
    };
    t["app.setChannel"] = [](Impl& im, const Json& p) {
        auto sp = im.getSnap();
        Json changed = Json::array();
        if (!sp)
            return changed;
        std::string cid = pstr(p, "id", 40);
        bool on = pbool(p, "on", true);
        std::vector<std::string> ids;
        bool found = false;
        for (const Json& c : (*sp)["channels"].arr())
            if (c["id"].text() == cid) {
                found = true;
                ids.push_back(cid);
                if (c["type"].asInt() == 4)
                    for (const Json& k : (*sp)["channels"].arr())
                        if (k["parent_id"].text() == cid)
                            ids.push_back(k["id"].text());
            }
        if (!found)
            return changed;
        std::set<std::string> ex = im.cfg.excluded("channels_excluded", im.snapKey());
        for (const auto& id : ids) {
            if (on)
                ex.erase(id);
            else
                ex.insert(id);
            changed.push(id);
        }
        im.cfg.setExcluded("channels_excluded", im.snapKey(), ex);
        im.rev++;
        return changed;
    };
    t["app.setChannels"] = [](Impl& im, const Json& p) {
        auto sp = im.getSnap();
        if (!sp)
            return jobj({{"count", 0}});
        bool on = pbool(p, "on", true);
        std::vector<std::string> ids;
        if (p["ids"].isArr())
            for (const Json& x : p["ids"].arr())
                ids.push_back(x.text());
        else
            for (const Json& c : (*sp)["channels"].arr())
                ids.push_back(c["id"].text());
        std::set<std::string> ex = im.cfg.excluded("channels_excluded", im.snapKey());
        for (const auto& id : ids) {
            if (on)
                ex.erase(id);
            else
                ex.insert(id);
        }
        im.cfg.setExcluded("channels_excluded", im.snapKey(), ex);
        im.rev++;
        return jobj({{"count", (long long)ids.size()}});
    };
    t["app.members"] = [](Impl& im, const Json& p) {
        return im.membersView(pstr(p, "text", 100),
                              pstr(p, "status", 20).empty() ? "all" : pstr(p, "status", 20),
                              (size_t)pint(p, "limit", 500, 1, 100000));
    };
    t["app.setMember"] = [](Impl& im, const Json& p) {
        std::string key = im.snapKey();
        if (key.empty())
            key = "logins";
        bool r = im.cfg.toggleExcluded("members_excluded", key, pstr(p, "id", 40), pbool(p, "on", true));
        im.rev++;
        return jobj({{"ok", r}});
    };
    t["app.setMembers"] = [](Impl& im, const Json& p) {
        Json v = im.membersView(pstr(p, "text", 100),
                                pstr(p, "status", 20).empty() ? "all" : pstr(p, "status", 20), (size_t)-1);
        bool on = pbool(p, "on", true);
        std::string key = im.snapKey();
        if (key.empty())
            key = "logins";
        std::set<std::string> ex = im.cfg.excluded("members_excluded", key);
        for (const Json& r : v["rows"].arr()) {
            if (on)
                ex.erase(r["id"].asStr());
            else
                ex.insert(r["id"].asStr());
        }
        im.cfg.setExcluded("members_excluded", key, ex);
        im.rev++;
        return jobj({{"count", (long long)v["rows"].size()}});
    };
    t["app.preflight"] = [](Impl& im, const Json& p) {
        return jobj({{"why", im.preflight(pstr(p, "what", 20))}});
    };
    t["app.describe"] = [](Impl& im, const Json& p) {
        std::string what = pstr(p, "what", 20), tname = "the active server";
        auto sp = im.getSnap();
        {
            std::lock_guard<std::mutex> l(im.m);
            for (const Json& g : im.guilds)
                if (g["id"].text() == im.cfg.str("target_guild"))
                    tname = g["name"].asStr();
        }
        if (!sp)
            throw UserError("Pick a source first.");
        if (what == "channels") {
            long long n = (long long)im.includedChannelIds().size();
            return jobj({{"text", "Create " + std::to_string(n) + " ticked channel(s) from '" +
                                      (*sp)["guild"]["name"].asStr() + "' in '" + tname +
                                      "'.\nChannels that already exist there are skipped."},
                         {"count", n}});
        }
        long long n = (long long)im.selectedMemberIds().size();
        std::vector<std::string> ex;
        if (im.cfg.flag("options.copy_roles"))
            ex.push_back("roles");
        if (im.cfg.flag("options.copy_nicknames"))
            ex.push_back("nicknames");
        long long mins = std::max(1LL, (long long)(n * (im.cfg.num("options.delay_seconds") + 0.4) / 60));
        return jobj({{"text", "Add " + std::to_string(n) + " verified member(s) to '" + tname + "'" +
                                  (ex.empty() ? "" : " (with their " + vg::join(ex, " and ") + ")") +
                                  ".\nTakes about " + std::to_string(mins) +
                                  " minute(s). You can press Cancel any time."},
                     {"count", n}});
    };
    t["app.copyChannels"] = [](Impl& im, const Json& p) {
        std::string why = im.preflight("channels");
        if (!why.empty()) {
            im.log("warn", why);
            return jobj({{"started", false}, {"why", why}});
        }
        bool dry = p["dry"].isBool() ? p["dry"].asBool() : im.cfg.flag("options.dry_run");
        bool st = im.runTask("Copy channels", [&im, dry] {
            auto sp = im.getSnap();
            std::string tgt = im.cfg.str("target_guild");
            if (!sp)
                return;
            if (im.cfg.flag("options.auto_snapshot") && im.snapLabel == "live")
                im.log("ok", "Saved a copy: " + baseName(saveSnapshot(im.home, *sp)));
            im.log("info",
                   std::string(dry ? "DRY RUN - nothing will be created. " : "") + "Copying channels...");
            std::vector<std::string> inc = im.includedChannelIds();
            std::set<std::string> idset(inc.begin(), inc.end());
            ChannelReport rep = copyChannels(
                im.api, *sp, tgt, idset,
                [&im](long long d, long long t, const std::string& x) { im.progress(d, t, x); },
                [&im](const std::string& l, const std::string& x) { im.log(l, x); }, dry);
            Json r = jobj({{"kind", "channels"},
                           {"dry", dry},
                           {"created", strs(rep.created)},
                           {"existing", strs(rep.existing)},
                           {"failed", pairs(rep.failed)},
                           {"cancelled", rep.cancelled},
                           {"total", (long long)rep.total}});
            {
                std::lock_guard<std::mutex> l(im.m);
                im.lastReport = r;
            }
            im.log("ok", "Channels: " + std::to_string(rep.created.size()) + (dry ? " would be" : "") +
                             " created, " + std::to_string(rep.existing.size()) + " already there, " +
                             std::to_string(rep.failed.size()) + " failed." +
                             (rep.cancelled ? " (stopped early)" : ""));
            if (!dry) {
                std::vector<Json> ch = im.api.channels(tgt);
                {
                    std::lock_guard<std::mutex> l(im.m);
                    im.targetChannels = ch;
                    im.targetLoaded = true;
                }
            }
            im.rev++;
        });
        return jobj({{"started", st}});
    };
    t["app.pullMembers"] = [](Impl& im, const Json& p) {
        std::string why = im.preflight("members");
        if (!why.empty()) {
            im.log("warn", why);
            return jobj({{"started", false}, {"why", why}});
        }
        bool dry = p["dry"].isBool() ? p["dry"].asBool() : im.cfg.flag("options.dry_run");
        bool st = im.runTask("Pull members", [&im, dry] {
            auto sp = im.getSnap();
            std::string tgt = im.cfg.str("target_guild");
            if (!sp)
                return;
            std::vector<std::string> ids = im.selectedMemberIds();
            PullOptions po;
            po.copyRoles = im.cfg.flag("options.copy_roles");
            po.copyNicknames = im.cfg.flag("options.copy_nicknames");
            po.delaySeconds = im.cfg.num("options.delay_seconds");
            im.log("info", std::string(dry ? "DRY RUN - nobody will be added. " : "") + "Pulling " +
                               std::to_string(ids.size()) + " member(s)...");
            auto lg = [&im](const std::string& l, const std::string& x) {
                im.log(l, x);
            };
            if (po.copyRoles && !dry && (*sp)["roles"].size() > 0) {
                RoleReport rr = copyRoles(im.api, *sp, tgt, nullptr, lg);
                if (!rr.created.empty())
                    im.log("info", "Created " + std::to_string(rr.created.size()) +
                                       " missing role(s) in the active server.");
            }
            PullReport rep = pullMembers(
                im.api, im.store, im.cfg.str("client_id"), im.cfg.secretGet("client_secret"), *sp, tgt, ids,
                po, [&im](long long d, long long t, const std::string& x) { im.progress(d, t, x); }, lg, dry);
            Json counts = Json::object();
            for (const auto& kv : rep.counts)
                counts[kv.first] = (long long)kv.second;
            Json results = Json::array();
            for (const MemberResult& r : rep.results) {
                if (results.size() < 1000)
                    results.push(
                        jobj({{"id", r.id}, {"name", r.name}, {"result", r.result}, {"detail", r.detail}}));
            }
            std::string csv;
            try {
                csv = writeReportCsv(im.home, rep.results, dry ? "dryrun" : "pull");
            } catch (const std::exception& e) {
                im.log("warn", std::string("Couldn't write the report file: ") + e.what());
            }
            Json r = jobj({{"kind", "members"},
                           {"dry", dry},
                           {"counts", counts},
                           {"results", results},
                           {"aborted", rep.aborted},
                           {"cancelled", rep.cancelled},
                           {"total", (long long)rep.total},
                           {"csv", csv}});
            {
                std::lock_guard<std::mutex> l(im.m);
                im.lastReport = r;
            }
            im.log("ok", "Done: " + std::to_string(rep.count("added")) + " added, " +
                             std::to_string(rep.count("already")) + " already in, " +
                             std::to_string(rep.count("would_add")) + " would be added, " +
                             std::to_string(rep.count("login_expired") + rep.count("no_login")) +
                             " need to verify, " + std::to_string(rep.count("banned")) + " banned, " +
                             std::to_string(rep.count("failed")) + " failed." +
                             (rep.cancelled ? " (stopped early)" : ""));
            if (!rep.aborted.empty())
                im.log("error", "Stopped: " + rep.aborted);
            im.rev++;
        });
        return jobj({{"started", st}});
    };
    t["app.cancel"] = [](Impl& im, const Json&) {
        if (!im.busyNow().empty()) {
            im.cancel.set();
            im.log("warn", "Cancelling...");
            return jobj({{"ok", true}});
        }
        return jobj({{"ok", false}});
    };
    t["app.exportUnverified"] = [](Impl& im, const Json&) {
        auto sp = im.getSnap();
        if (!sp)
            throw UserError("Pick a source first.");
        std::pair<std::string, int> r = exportUnverifiedCsv(im.home, *sp, im.store);
        im.log("ok",
               "Saved a list of " + std::to_string(r.second) + " member(s) who haven't verified: " + r.first);
        return jobj({{"file", r.first}, {"count", r.second}});
    };
    t["app.saveSnapshot"] = [](Impl& im, const Json&) {
        auto sp = im.getSnap();
        if (!sp)
            throw UserError("Pick a source server first.");
        std::string path = saveSnapshot(im.home, *sp);
        im.log("ok", "Saved a copy: " + baseName(path));
        im.rev++;
        return jobj({{"path", path}});
    };
    t["app.snapshots"] = [](Impl& im, const Json&) {
        Json out = Json::array();
        for (const SnapInfo& s : listSnapshots(im.home))
            out.push(jobj({{"file", s.file},
                           {"path", s.path},
                           {"name", s.name},
                           {"id", s.id},
                           {"when", s.when},
                           {"when_text", fmtWhen(s.when)},
                           {"members", (long long)s.members},
                           {"channels", (long long)s.channels}}));
        return out;
    };
    t["app.snapshotDelete"] = [](Impl& im, const Json& p) {
        std::string f = baseName(pstr(p, "file", 300));
        if (f.empty() || f.find("..") != std::string::npos)
            throw UserError("Pick a saved copy first.");
        bool ok = removeFile(pathJoin(snapshotDir(im.home), f));
        im.rev++;
        return jobj({{"ok", ok}});
    };
    t["app.verifyLink"] = [](Impl& im, const Json&) {
        std::string link = im.verifyLink();
        return jobj({{"link", link},
                     {"problem", im.redirectProblem()},
                     {"public", im.verifyPublic()},
                     {"running", im.verifyRunning()},
                     {"needs", link.empty() ? "Fill in the Client ID first (Connect page)." : ""}});
    };
    t["app.startVerify"] = [](Impl& im, const Json&) {
        bool ok = im.startVerify();
        im.rev++;
        return jobj({{"running", ok}});
    };
    t["app.stopVerify"] = [](Impl& im, const Json&) {
        im.stopVerify();
        im.rev++;
        return jobj({{"running", false}});
    };
    t["app.importLogins"] = [](Impl& im, const Json& p) {
        std::string f = pstr(p, "path", 600);
        if (f.empty())
            throw UserError("Pick the file first.");
        int n = 0;
        try {
            n = im.store.importFile(f);
        } catch (const std::exception& e) {
            im.log("error", std::string("Couldn't import that file: ") + e.what());
            throw UserError(std::string("Couldn't import that file: ") + e.what());
        }
        if (n == 0) {
            im.log("warn", "No logins were found in " + baseName(f) + ".");
            throw UserError(
                "I didn't find any logins in that file. It should be a logins.json saved by Vanguard, or a CSV with the columns user_id, access_token, refresh_token.");
        }
        im.log("ok", "Imported " + std::to_string(n) + " login(s).");
        im.rev++;
        return jobj({{"count", n}});
    };
    t["app.logs"] = [](Impl& im, const Json& p) {
        Json out = Json::array();
        for (const LogLine& l : im.c.logLines((size_t)pint(p, "max", 300, 1, 1000)))
            out.push(jobj({{"seq", l.seq}, {"ts", l.ts}, {"level", l.level}, {"text", l.text}}));
        return out;
    };
    t["app.clearLogs"] = [](Impl& im, const Json&) {
        std::lock_guard<std::mutex> l(im.lm);
        im.lines.clear();
        im.rev++;
        return jobj({{"ok", true}});
    };
}

// namespace vg
}  // namespace vg
