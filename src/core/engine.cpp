// engine.cpp - the running bot: gateway connection, cache, database, moderation, auto-mod, anti-raid, slash
// commands, buttons, presence. Threads:  gateway thread -> (cache updated right there) -> queue -> ONE worker
// thread (messages, joins, ...)
//           every slash command / button runs on its own short thread (Discord wants an answer within 3
//           seconds) one ticker thread (every 5 s: end raid mode, lift temporary bans, feed Rich Presence,
//           save the log)
#include <algorithm>
#include <cmath>
#include <chrono>
#include "bot.h"
#include "crypto.h"

namespace vg {

static Json withKV(Json base, const char* k, const Json& v) {
    base[k] = v;
    return base;
}

Engine::Engine(Net* n, Config* c, const std::string& h, const EngineOptions& o)
    : net(n),
      cfg(c),
      home(h),
      opt(o),
      api(n),
      rest(api),
      cache(),
      store(pathJoin(h, "db")),
      mod(*this),
      automod(*this),
      raid(*this),
      modules(*this),
      community(*this),
      guard(*this),
      presence(o.presenceFactory),
      music(*this) {
    startedAt = nowSec();
}

Engine::~Engine() {
    shutdown();
}

Json Engine::invoke(const std::string& name, const Json& params) {
    return botInvoke(*this, name, params.isObj() ? params : Json::object());
}

// Log + events
void Engine::log(const std::string& level, const std::string& text) {
    {
        std::lock_guard<std::mutex> l(evMu_);
        logs_.push_back({++logSeq_, hhmmss(), level, text});
        while (logs_.size() > 2000)
            logs_.pop_front();
    }
    if (onLog) {
        try {
            onLog(level, text);
        } catch (...) {
        }
    }
}

std::vector<Engine::LogLine> Engine::logLines(long long after, size_t max) const {
    std::lock_guard<std::mutex> l(evMu_);
    std::vector<LogLine> out;
    for (const auto& x : logs_)
        if (x.seq > after)
            out.push_back(x);
    if (out.size() > max)
        out.erase(out.begin(), out.end() - (long)max);
    return out;
}

void Engine::emit(const std::string& name, const Json& data) {
    std::lock_guard<std::mutex> l(evMu_);
    events_.push_back({++evSeq_, name, data});
    while (events_.size() > 3000)
        events_.pop_front();
}

std::vector<BotEvent> Engine::drainEvents(long long after, size_t max) const {
    std::lock_guard<std::mutex> l(evMu_);
    std::vector<BotEvent> out;
    for (const auto& x : events_)
        if (x.seq > after) {
            out.push_back(x);
            if (out.size() >= max)
                break;
        }
    return out;
}

Json Engine::logAction(const std::string& by, const std::string& gid, const std::string& text) {
    Json r = store.logAction(by, gid, gid.empty() ? "" : cache.guildName(gid), text);
    emit("action", withKV(r, "guild",
                          gid.empty() ? r["guild"]
                                      : Json(cache.guildName(gid).empty() ? r["guild"].asStr()
                                                                          : cache.guildName(gid))));
    return r;
}

// Token + REST-only mode
void Engine::ensureToken() {
    std::string token = cfg->secretGet("bot_token");
    if (token.empty())
        throw UserError("Paste your bot token on the Connect page first.");
    if (api.token != token) {
        api.token = token;
        cache.setMe(Json());
        std::lock_guard<std::mutex> l(fetchMu_);
        fetched_.clear();
        mgAt_ = 0;
    }
    if (cache.me().isNull()) {
        try {
            cache.setMe(rest.me());
        } catch (const ApiError&) {
            throw;
        } catch (const Cancelled&) {
            throw;
        } catch (const std::exception& e) {
            throw UserError(e.what());
        }
    }
}

void Engine::fetchMe(const std::string& gid) {
    try {
        Json me = cache.me();
        if (me.isNull())
            return;
        Json m = rest.getMember(gid, me["id"].text());
        if (m.isObj())
            cache.putMember(gid, m);
    } catch (const Cancelled&) {
        throw;
    } catch (const std::exception&) { /* the bot's own member is only needed for role checks */
    }
}

void Engine::ensureGuild(const std::string& gid, bool refresh) {
    ensureToken();
    bool online = gatewayState() == "online";
    bool have = cache.hasGuild(gid);
    double age;
    {
        std::lock_guard<std::mutex> l(fetchMu_);
        auto it = fetched_.find(gid);
        age = it == fetched_.end() ? 1e12 : nowSec() - it->second;
    }
    Json me = cache.me();
    if (have && !refresh && (online || age < 60)) {
        if (me.isObj() && cache.member(gid, me["id"].text()).isNull())
            fetchMe(gid);
        return;
    }
    Json g = api.guild(gid);
    std::vector<Json> chans = api.channels(gid), roles = api.roles(gid);
    GuildCache old;
    bool hadOld = cache.guild(gid, old);
    Json d = g;
    d["channels"] = Json::array();
    for (auto& c : chans)
        d["channels"].push(c);
    d["roles"] = Json::array();
    for (auto& r : roles)
        d["roles"].push(r);
    d["members"] = Json::array();
    if (hadOld)
        for (auto& kv : old.members)
            d["members"].push(kv.second);
    long long count = g["approximate_member_count"].asInt();
    if (!count && hadOld)
        count = old.memberCount;
    d["member_count"] = count;
    cache.apply("GUILD_CREATE", d);
    {
        std::lock_guard<std::mutex> l(fetchMu_);
        fetched_[gid] = nowSec();
    }
    if (me.isObj())
        fetchMe(gid);
}

// Gateway
long long Engine::gatewayLatency() const {
    std::lock_guard<std::mutex> l(gwMu_);
    return gateway_ ? gateway_->latencyMs() : 0;
}

std::string Engine::gatewayState() const {
    std::lock_guard<std::mutex> l(gwMu_);
    return gateway_ ? gateway_->state() : "offline";
}

bool Engine::joinVoice(const std::string& gid, const std::string& cid) {
    std::lock_guard<std::mutex> l(gwMu_);
    return gateway_ && gateway_->joinVoice(gid, cid);
}

bool Engine::gatewayWanted() const {
    std::lock_guard<std::mutex> l(gwMu_);
    return gateway_ && gateway_->wantOpen();
}

Json Engine::start() {
    if (gatewayWanted())
        return state();
    ensureToken();
    std::string token = cfg->secretGet("bot_token");
    try {
        Json app = rest.application();
        cache.setAppId(app["id"].text());
        std::lock_guard<std::mutex> l(errMu_);
        appInfo_ = app;
    } catch (const Cancelled&) {
        throw;
    } catch (const std::exception&) { /* fine: READY tells us too */
    }
    reduced = false;
    startedAt = nowSec();
    connect(token);
    return state();
}

void Engine::stopGateway() {
    std::unique_ptr<Gateway> old;
    {
        std::lock_guard<std::mutex> l(gwMu_);
        old = std::move(gateway_);
    }
    // outside the lock: its handlers call back into us
    if (old)
        old->stop();
}

void Engine::connect(const std::string& token) {
    stopGateway();
    usedToken_ = token;
    Gateway::Options o;
    o.net = net;
    o.rest = &api;
    o.token = token;
    o.intents = intents();
    o.presence = statusPayload();
    o.urlOverride = opt.gatewayUrl;
    o.backoffMs = opt.backoffMs;
    o.recvMs = opt.gatewayRecvMs;
    GatewayHandlers h;
    h.onState = [this](const std::string& s, const std::string& d) {
        if (s == "online") {
            onlineAt = nowSec();
            setError("");
        }
        // "intents" is handled by onIntents (retry with fewer intents, or a real message)
        if (!d.empty() && s == "offline" && d != "intents")
            setError(d);
        emit("state", state());
    };
    h.onLog = [this](const std::string& t) {
        log("info", "Discord connection: " + t);
    };
    h.onDispatch = [this](const std::string& t, const Json& d) {
        onGateway(t, d);
    };
    h.onFatal = [this](int, const std::string& m) {
        setError(m);
        log("error", m);
        emit("state", state());
    };
    h.onIntents = [this] {
        if (!reduced) {
            reduced = true;
            log("warn",
                "Discord didn't allow the 'Server Members' / 'Message Content' switches. Turn them ON in the Developer Portal (your app \xE2\x86\x92 Bot \xE2\x86\x92 Privileged Gateway Intents) for the full feature set. Vanguard keeps running with reduced features (no message-content checks, no member-join tracking).");
            // reconnected by the ticker (a gateway thread must not stop itself)
            restartGateway_ = true;
        } else {
            setError("Discord refused the connection (intents).");
            log("error", "Discord refused the connection (intents).");
            emit("state", state());
        }
    };
    std::unique_ptr<Gateway> gw(new Gateway(o, h));
    Gateway* raw = gw.get();
    {
        std::lock_guard<std::mutex> l(gwMu_);
        gateway_ = std::move(gw);
    }
    raw->start();
    begin();
}

void Engine::begin() {
    startThreads();
    presence.configure(getG("rich"));
    presence.setVars(presenceVars(), 0);
    presence.start();
}

std::vector<Json> Engine::restGuilds(bool force) {
    ensureToken();
    {
        std::lock_guard<std::mutex> l(fetchMu_);
        if (!force && mgAt_ > 0 && nowSec() - mgAt_ < 30)
            return mg_;
    }
    std::vector<Json> list = api.myGuilds();
    {
        std::lock_guard<std::mutex> l(fetchMu_);
        mg_ = list;
        mgAt_ = nowSec();
    }
    return list;
}

Json Engine::stop() {
    music.stopAll();
    stopGateway();
    {
        std::lock_guard<std::mutex> l(qmu_);
        q_.clear();
    }
    waitIdle(3000);
    cache.clear();
    onlineAt = 0;
    emit("state", state());
    return state();
}

void Engine::shutdown() {
    music.stopAll();
    stopGateway();
    guard.stop();
    stopThreads();
    {
        std::unique_lock<std::mutex> l(inflightMu_);
        inflightCv_.wait_for(l, std::chrono::seconds(5), [this] { return inflight_ == 0; });
    }
    presence.stop();
    community.save();
    store.flush();
}

void Engine::startThreads() {
    if (!opt.threads || threadsRun_.exchange(true))
        return;
    worker_ = std::thread([this] { workerLoop(); });
    ticker_ = std::thread([this] { tickerLoop(); });
}

void Engine::stopThreads() {
    if (!threadsRun_.exchange(false))
        return;
    qcv_.notify_all();
    if (worker_.joinable())
        worker_.join();
    if (ticker_.joinable())
        ticker_.join();
}

void Engine::workerLoop() {
    while (threadsRun_) {
        std::pair<std::string, Json> ev;
        {
            std::unique_lock<std::mutex> l(qmu_);
            qcv_.wait_for(l, std::chrono::milliseconds(200), [this] { return !q_.empty() || !threadsRun_; });
            if (q_.empty())
                continue;
            ev = std::move(q_.front());
            q_.pop_front();
            busy_ = true;
        }
        try {
            handle(ev.first, ev.second, "");
        } catch (const Cancelled&) {
        } catch (const std::exception& e) {
            log("error", "Event " + ev.first + " failed: " + e.what());
        }
        {
            std::lock_guard<std::mutex> l(qmu_);
            busy_ = false;
        }
        qcv_.notify_all();
    }
}

void Engine::tickerLoop() {
    while (threadsRun_) {
        for (int w = 0; w < opt.tickMs && threadsRun_; w += 25)
            sleepMs(25);
        if (!threadsRun_)
            break;
        try {
            tick();
        } catch (const Cancelled&) {
        } catch (const std::exception& e) {
            log("warn", std::string("Background check failed: ") + e.what());
        }
    }
}

void Engine::enqueue(const std::string& t, const Json& d) {
    std::lock_guard<std::mutex> l(qmu_);
    // a flood: drop the oldest instead of growing forever
    if (q_.size() >= 5000)
        q_.pop_front();
    q_.emplace_back(t, d);
    qcv_.notify_all();
}

void Engine::waitIdle(int maxMs) {
    long long end = nowMs() + maxMs;
    for (;;) {
        bool idle;
        {
            std::lock_guard<std::mutex> l(qmu_);
            idle = q_.empty() && !busy_;
        }
        if (idle && inflight_ == 0)
            return;
        if (nowMs() >= end)
            return;
        sleepMs(5);
    }
}

void Engine::spawnInteraction(const Json& d) {
    if (inflight_ >= 100) {
        log("warn", "Too many commands at once - ignoring one.");
        return;
    }
    inflight_++;
    try {
        std::thread([this, d] {
            try {
                dispatch("INTERACTION_CREATE", d);
            } catch (...) {
            }
            {
                std::lock_guard<std::mutex> l(inflightMu_);
                inflight_--;
                inflightCv_.notify_all();
            }
        }).detach();
    } catch (...) {
        inflight_--;
    }
}

/// from the gateway thread
void Engine::onGateway(const std::string& t, const Json& d) {
    if (!opt.threads) {
        dispatch(t, d);
        return;
    }
    if (t == "INTERACTION_CREATE") {
        spawnInteraction(d);
        return;
    }
    Json full = withOld(t, d);
    // the cache is updated in order, right here
    cache.apply(t, d);
    enqueue(t, full);
}

/// Every few seconds: end raid mode when its time is up, lift temporary bans, feed the live variables to Rich
/// Presence.
void Engine::tick() {
    if (ticking_.exchange(true))
        return;

    struct G {
        std::atomic<bool>& f;

        ~G() { f = false; }
    } unlock{ticking_};

    double on = onlineAt;
    presence.setVars(presenceVars(), on > 0 ? (double)(long long)on : 0);
    if (restartGateway_.exchange(false)) {
        std::string tk = usedToken_.empty() ? cfg->secretGet("bot_token") : usedToken_;
        if (!tk.empty())
            connect(tk);
    }
    if (!api.token.empty()) {
        raid.tick();
        automod.tick();
        modules.tick();
        community.tick();
        guard.tick();
        for (const Json& c : store.dueCases()) {
            std::string gid = c["guild_id"].text();
            long long no = c["case_no"].asInt();
            try {
                ensureGuild(gid);
                Act a;
                a.gid = gid;
                a.uid = c["user_id"].text();
                a.reason = "temporary ban from case #" + std::to_string(no) + " ended";
                a.by = "\xE2\x8F\xB1 Auto";
                a.source = "tempban";
                mod.unban(a);
            } catch (const ApiError& e) {
                if (!(e.code == 10026 || e.code == 10004 || e.status == 404)) {
                    log("warn",
                        "Couldn't lift the temporary ban of case #" + std::to_string(no) + ": " + e.what());
                    continue;
                }
            } catch (const Cancelled&) {
                throw;
            } catch (const std::exception& e) {
                log("warn",
                    "Couldn't lift the temporary ban of case #" + std::to_string(no) + ": " + e.what());
                continue;
            }
            store.setCaseActive(gid, no, false);
        }
    }
    store.flush();
}

// Events from Discord
Json Engine::withOld(const std::string& t, const Json& d) const {
    Json old;
    std::string gid = d["guild_id"].text();
    if (t == "GUILD_MEMBER_UPDATE" || t == "GUILD_MEMBER_REMOVE")
        old = cache.member(gid, d["user"]["id"].text());
    else if (t == "CHANNEL_UPDATE")
        old = cache.channel(gid, d["id"].text());
    else if (t == "GUILD_ROLE_DELETE")
        old = cache.role(gid, d["role_id"].text());
    else
        return d;
    Json x = d;
    if (t == "GUILD_ROLE_DELETE")
        x["_holders"] = cache.holders(gid, d["role_id"].text());
    x["_old"] = old;
    return x;
}

void Engine::dispatch(const std::string& t, const Json& d) {
    Json full = withOld(t, d);
    std::string gid = cache.apply(t, d);
    handle(t, full, gid);
}

void Engine::handle(const std::string& t, const Json& d, const std::string& gid) {
    try {
        if (t == "READY")
            emit("state", state());
        else if (t == "GUILD_CREATE" || t == "GUILD_DELETE") {
            if (t == "GUILD_CREATE")
                fetchMe(gid.empty() ? d["id"].text() : gid);
            emit("guilds", guildList());
            emit("state", state());
            if (t == "GUILD_CREATE") {
                registerCommands();
                learnMembers(gid.empty() ? d["id"].text() : gid);
            }
        } else if (t == "MESSAGE_CREATE")
            onMessage(d);
        else if (t == "MESSAGE_UPDATE")
            onUpdate(d);
        else if (t == "MESSAGE_DELETE") {
            store.markDeleted(d["id"].text());
            emit("message_deleted", jobj({{"ids", jarr({d["id"].text()})},
                                          {"guild_id", d["guild_id"].text()},
                                          {"channel_id", d["channel_id"].text()}}));
        } else if (t == "MESSAGE_DELETE_BULK") {
            Json ids = Json::array();
            for (const auto& i : d["ids"].arr()) {
                store.markDeleted(i.text());
                ids.push(i.text());
            }
            emit("message_deleted", jobj({{"ids", ids},
                                          {"guild_id", d["guild_id"].text()},
                                          {"channel_id", d["channel_id"].text()}}));
        } else if (t == "GUILD_MEMBER_ADD") {
            emit("member", jobj({{"kind", "join"}, {"guild_id", d["guild_id"].text()}, {"user", d["user"]}}));
            raid.onJoin(d);
        } else if (t == "GUILD_MEMBER_REMOVE") {
            emit("member",
                 jobj({{"kind", "leave"}, {"guild_id", d["guild_id"].text()}, {"user", d["user"]}}));
            raid.onLeave(d);
        } else if (t == "INTERACTION_CREATE")
            interactions::handle(*this, d);
        if (t != "INTERACTION_CREATE" && t != "MESSAGE_CREATE" && t != "MESSAGE_UPDATE") {
            guard.onEvent(t, d);
            modules.onEvent(t, d);
            community.onEvent(t, d);
            music.onEvent(t, d);
        }
    } catch (const Cancelled&) {
        throw;
    } catch (const std::exception& e) {
        log("error", "Event " + t + " failed: " + e.what());
    }
}

static bool isGifHost(const std::string& u) {
    return containsCI(u, "tenor.com") || containsCI(u, "giphy.com");
}

Json Engine::serialize(const Json& m) const {
    Json media = Json::array();
    std::set<std::string> seen;
    auto add = [&](const std::string& kind, const std::string& url) {
        media.push(jarr({kind, url}));
        seen.insert(url);
    };
    for (const Json& a : m["attachments"].arr()) {
        std::string ct = a["content_type"].asStr();
        add(startsWith(ct, "image/")   ? "IMAGE"
            : startsWith(ct, "video/") ? "VIDEO"
            : startsWith(ct, "audio/") ? "AUDIO"
                                       : "FILE",
            a["url"].asStr());
    }
    for (const Json& s : m["sticker_items"].arr())
        add("STICKER", s["name"].isStr() && !s["name"].asStr().empty() ? s["name"].asStr() : s["id"].text());
    for (const Json& e : m["embeds"].arr()) {
        std::string u = e["url"].asStr();
        if (u.empty())
            u = e["image"]["url"].asStr();
        if (u.empty())
            u = e["thumbnail"]["url"].asStr();
        if (u.empty())
            u = e["video"]["url"].asStr();
        if (!u.empty())
            add(isGifHost(u) || e["type"].asStr() == "gifv" ? "GIF" : "EMBED", u);
    }
    std::string c = m["content"].asStr();
    // https?://[^\s<>]+
    for (size_t i = 0; i < c.size();) {
        size_t at = std::string::npos;
        if (c.compare(i, 8, "https://") == 0)
            at = i + 8;
        else if (c.compare(i, 7, "http://") == 0)
            at = i + 7;
        if (at == std::string::npos) {
            i++;
            continue;
        }
        size_t j = at;
        while (j < c.size() && !isspace((unsigned char)c[j]) && c[j] != '<' && c[j] != '>')
            j++;
        if (j > at) {
            std::string u = c.substr(i, j - i);
            if (isGifHost(u) && !seen.count(u))
                add("GIF", u);
        }
        i = std::max(j, i + 1);
    }
    std::string gid = m["guild_id"].text(), cid = m["channel_id"].text();
    Json ch = cache.channel(gid, cid);
    std::string disp = m["member"]["nick"].isStr() && !m["member"]["nick"].asStr().empty()
                           ? m["member"]["nick"].asStr()
                       : m["author"]["global_name"].isStr() && !m["author"]["global_name"].asStr().empty()
                           ? m["author"]["global_name"].asStr()
                           : m["author"]["username"].asStr();
    return jobj({{"id", m["id"].text()},
                 {"guild_id", gid},
                 {"channel_id", cid},
                 {"channel", ch.isObj() ? ch["name"].asStr() : ""},
                 {"author_id", m["author"]["id"].text()},
                 {"author", m["author"]["username"].asStr()},
                 {"author_display", disp},
                 {"avatar", m["author"]["avatar"].asStr()},
                 {"is_bot", m["author"]["bot"].asBool()},
                 {"ts", m["timestamp"].isStr() ? m["timestamp"].asStr() : isoUtc()},
                 {"content", m["content"].asStr()},
                 {"media", media}});
}

void Engine::onMessage(const Json& m) {
    // old messages that a rebuild is posting again are in the archive already
    if (m["guild_id"].isNull() || !m["author"].isObj() || guard.isOurs(m))
        return;
    msgCount++;
    Json row = serialize(m);
    if (getG("archive", true).asBool(true)) {
        try {
            store.saveMessage(row);
        } catch (const std::exception& e) {
            log("warn", std::string("Couldn't save a message: ") + e.what());
        }
    }
    Json ev = row;
    ev["deleted"] = false;
    ev["edited"] = false;
    emit("message", ev);
    if (!automod.check(m)) {
        modules.onMessage(m);
        community.onMessage(m);
    }
}

void Engine::onUpdate(const Json& m) {
    if (m["guild_id"].isNull() || !m["content"].isStr() || !m["author"].isObj() || guard.isOurs(m))
        return;
    Json row = serialize(m), before = store.getMessage(row["id"].asStr());
    // Discord also sends this event when a link preview is added: that is not an edit
    bool changed = !before.isObj() || before["content"].asStr() != m["content"].asStr();
    if (before.isObj() && getG("archive", true).asBool(true)) {
        if (!changed) {
            row["edited"] = before["edited"];
            row["ts"] = before["ts"];
        }
        store.saveMessage(row);
        if (changed)
            emit("message_edited", withKV(row, "edited", true));
    }
    if (!changed || (!before.isObj() && !m["edited_timestamp"].isStr()))
        return;
    modules.onEdit(before, m);
    // an edit can hide something bad in an old message: it gets the same check
    Json full = m;
    if (!full["member"].isObj())
        full["member"] = cache.member(m["guild_id"].text(), m["author"]["id"].text());
    automod.check(full, true);
}

// Slash commands
bool Engine::registerCommands(bool force) {
    std::string app = cache.appId();
    if (app.empty())
        return false;
    Json defs = interactions::definitions();
    std::string sig = app + ":" + hexEncode(sha256(defs.dump()));
    if (!force && getG("slash_sig").asStr() == sig)
        return true;
    try {
        rest.setCommands(app, defs);
        setG("slash_sig", sig);
        log("ok", "Registered " + std::to_string(defs.size()) +
                      " slash commands with Discord (they can take a minute to show up).");
        return true;
    } catch (const Cancelled&) {
        throw;
    } catch (const std::exception& e) {
        log("warn", std::string("Couldn't register the slash commands: ") + e.what());
        return false;
    }
}

// Bot status (gateway) + Rich Presence variables
Json Engine::statusCfg() const {
    Json s = getG("status", Json::object());
    if (!s.isObj())
        s = Json::object();
    static const char* const st[] = {"online", "idle", "dnd", "invisible"};
    static const char* const ty[] = {"playing",   "listening", "watching", "competing",
                                     "streaming", "custom",    "none"};
    std::string status = "online", type = "none";
    for (const char* x : st)
        if (s["status"].asStr() == x)
            status = x;
    for (const char* x : ty)
        if (s["type"].asStr() == x)
            type = x;
    return jobj({{"status", status},
                 {"type", type},
                 {"text", clip(s["text"].asStr(), 128)},
                 {"url", s["url"].asStr()}});
}

Json Engine::statusPayload() const {
    Json s = statusCfg();
    std::string type = s["type"].asStr(), text = s["text"].asStr();
    Json act = Json::array();
    if (type != "none" && !text.empty()) {
        if (type == "custom")
            act.push(jobj({{"name", "Custom Status"}, {"type", 4}, {"state", text}}));
        else {
            long long code = type == "playing"     ? 0
                             : type == "streaming" ? 1
                             : type == "listening" ? 2
                             : type == "watching"  ? 3
                                                   : 5;
            Json a = jobj({{"name", text}, {"type", code}});
            if (type == "streaming" &&
                (startsWith(s["url"].asStr(), "http://") || startsWith(s["url"].asStr(), "https://")))
                a["url"] = s["url"].asStr();
            act.push(a);
        }
    }
    return jobj({{"since", Json()}, {"afk", false}, {"status", s["status"].asStr()}, {"activities", act}});
}

/// Discord only sends a handful of members at the start. The modules that compare before and after need
/// everybody.
void Engine::learnMembers(const std::string& gid) {
    if (!(intents() & intents::GUILD_MEMBERS) ||
        !(modules.on(gid, "rolekeep") || modules.on(gid, "eventlog") || modules.on(gid, "antinuke")))
        return;
    std::string name, owner;
    long long members = 0;
    size_t nc = 0, nr = 0;
    cache.guildBasics(gid, name, owner, members, nc, nr);
    if (members > 50000) {
        log("warn",
            name +
                " is very large: 'Keep roles' and the member part of the Event Log only cover people who were active since the bot started.");
        return;
    }
    std::lock_guard<std::mutex> l(gwMu_);
    if (gateway_)
        gateway_->requestMembers(gid);
}

void Engine::applyStatus() {
    std::lock_guard<std::mutex> l(gwMu_);
    if (gateway_)
        gateway_->setPresence(statusPayload());
}

std::vector<std::pair<std::string, std::string>> Engine::presenceVars() const {
    std::string src = cfg->str("source");
    if (startsWith(src, "guild:"))
        src = src.substr(6);
    std::vector<std::string> ids = cache.guildIds();
    std::string gid = cache.hasGuild(src) ? src : (ids.empty() ? "" : ids[0]);
    std::string name = "a server";
    long long members = 0;
    std::string owner;
    size_t nc = 0, nr = 0;
    if (!gid.empty())
        cache.guildBasics(gid, name, owner, members, nc, nr);
    Json me = cache.me();
    double on = onlineAt;
    return {{"bot", me.isObj() ? me["username"].asStr() : "Vanguard"},
            {"server", name},
            {"servers", std::to_string(ids.size())},
            {"members", std::to_string(members)},
            {"uptime", presence::fmtUptime(on > 0 ? nowSec() - on : 0)},
            {"page", page()},
            {"version", versionText.empty() ? "12" : versionText},
            {"messages", std::to_string(msgCount.load())},
            {"ping", std::to_string(gatewayLatency())}};
}

Json Engine::presenceState() const {
    return jobj({{"status", presence.status()},
                 {"detail", presence.detail()},
                 {"updates", presence.updates()},
                 {"last", presence.last()}});
}

// Views
Json Engine::guildList() const {
    Json a = Json::array();
    for (auto& g : cache.guildSummaries())
        a.push(g);
    return a;
}

Json Engine::state() const {
    Json me = cache.me();
    Json raids = Json::array();
    for (auto& g : raid.activeGuilds())
        raids.push(g);
    // Anti-Nuke is switched on there, but there is no key (any more)
    Json unguarded = Json::array();
    if (!premium())
        for (const Json& g : cache.guildSummaries())
            if (modules.cfg(g["id"].asStr(), "antinuke")["enabled"].asBool())
                unguarded.push(g["name"].asStr());
    double on = onlineAt;
    return jobj(
        {{"rev", ++rev_},
         {"running", gatewayWanted()},
         {"gateway", gatewayState()},
         {"error", error()},
         {"reduced", reduced.load()},
         {"online_since", on},
         {"ping", gatewayLatency()},
         {"bot", me.isObj() ? jobj({{"id", me["id"].text()}, {"name", me["username"].asStr()}}) : Json()},
         {"app_id", cache.appId()},
         {"guilds", guildList()},
         {"messages", msgCount.load()},
         {"raids", raids},
         {"unguarded", unguarded}});
}

}  // namespace vg
