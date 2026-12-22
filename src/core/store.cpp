#include "store.h"
#include <algorithm>
#include "modcfg.h"
#include "util.h"

namespace vg {

static std::string nowIso() {
    return isoUtc();
}

static const size_t kMaxMessages = 150000, kMaxActions = 20000;

Store::Store(const std::string& d) : dir(d) {
    makeDirs(dir);
    loadAll();
}

std::string Store::file(const char* n) const {
    return pathJoin(dir, n);
}

static Json loadJson(const std::string& path, const Json& dflt) {
    std::string text;
    if (!fileExists(path) || !readFile(path, text))
        return dflt;
    std::string err;
    Json j = Json::parse(text, &err);
    if (!err.empty() || j.type() != dflt.type()) {
        renameFile(path, path + ".bad");
        return dflt;
    }
    return j;
}

void Store::loadAll() {
    settings_ = loadJson(file("settings.json"), Json::object());
    const Json lc = loadJson(file("cases.json"), Json::array()),
               ln = loadJson(file("notes.json"), Json::array()),
               la = loadJson(file("actions.json"), Json::array());
    for (const auto& c : lc.arr())
        if (c.isObj())
            cases_.push_back(c);
    for (const auto& n : ln.arr())
        if (n.isObj())
            notes_.push_back(n);
    for (const auto& a : la.arr())
        if (a.isObj())
            actions_.push_back(a);
    for (const auto& c : cases_)
        nextCaseId_ = std::max(nextCaseId_, c["id"].asInt() + 1);
    for (const auto& n : notes_)
        nextNote_ = std::max(nextNote_, n["id"].asInt() + 1);
    for (const auto& a : actions_)
        nextAction_ = std::max(nextAction_, a["id"].asInt() + 1);
    std::string text;
    if (fileExists(file("messages.jsonl")) && readFile(file("messages.jsonl"), text)) {
        for (const auto& line : split(text, '\n')) {
            if (trim(line).empty())
                continue;
            std::string err;
            Json r = Json::parse(line, &err);
            // a half-written last line is skipped
            if (!err.empty() || !r.isObj())
                continue;
            std::string id = r["id"].text();
            if (r.has("patch")) {
                patchLines_++;
                auto it = msgs_.find(id);
                if (it != msgs_.end() && r["patch"].asStr() == "gone")
                    msgs_.erase(it);
                else if (it != msgs_.end())
                    it->second["deleted"] = true;
            } else if (!id.empty())
                msgs_[id] = r;
        }
    }
}

static void put(const std::string& path, const Json& j) {
    atomicWrite(path, j.dump());
}

void Store::saveSettings() {
    put(file("settings.json"), settings_);
}

void Store::saveCases() {
    Json a = Json::array();
    for (auto& c : cases_)
        a.push(c);
    put(file("cases.json"), a);
}

void Store::saveNotes() {
    Json a = Json::array();
    for (auto& c : notes_)
        a.push(c);
    put(file("notes.json"), a);
}

void Store::saveActions() {
    Json a = Json::array();
    for (auto& c : actions_)
        a.push(c);
    put(file("actions.json"), a);
    actionsDirty_ = false;
}

void Store::rewriteMessages() {
    std::string t;
    for (auto& kv : msgs_)
        t += kv.second.dump() + "\n";
    atomicWrite(file("messages.jsonl"), t);
    patchLines_ = 0;
}

void Store::flush() {
    std::lock_guard<std::mutex> l(mu_);
    if (actionsDirty_)
        saveActions();
}

// Settings
Json Store::getGs(const std::string& gid, const std::string& key, const Json& dflt) const {
    std::lock_guard<std::mutex> l(mu_);
    if (!settings_.has(gid) || !settings_[gid].has(key))
        return dflt;
    return settings_[gid][key];
}

void Store::setGs(const std::string& gid, const std::string& key, const Json& value) {
    std::lock_guard<std::mutex> l(mu_);
    if (!settings_[gid].isObj())
        settings_[gid] = Json::object();
    settings_[gid][key] = value;
    saveSettings();
}

/// ids also hide inside text ("<#123>") and in the names of keys, so every whole number is looked at
static std::string swapped(const std::string& s, const std::map<std::string, std::string>& ids) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        size_t j = i;
        while (j < s.size() && s[j] >= '0' && s[j] <= '9')
            j++;
        if (j == i) {
            out += s[i++];
            continue;
        }
        std::string n = s.substr(i, j - i);
        auto it = ids.find(n);
        out += it == ids.end() ? n : it->second;
        i = j;
    }
    return out;
}

static Json swapped(const Json& v, const std::map<std::string, std::string>& ids) {
    if (v.isStr())
        return swapped(v.asStr(), ids);
    if (v.isArr()) {
        Json a = Json::array();
        for (const Json& x : v.arr())
            a.push(swapped(x, ids));
        return a;
    }
    if (v.isObj()) {
        Json o = Json::object();
        for (size_t i = 0; i < v.keys().size(); i++)
            o[swapped(v.keys()[i], ids)] = swapped(v.values()[i], ids);
        return o;
    }
    return v;
}

void Store::swapIds(const std::string& gid, const std::map<std::string, std::string>& ids) {
    std::lock_guard<std::mutex> l(mu_);
    if (!settings_.has(gid))
        return;
    settings_[gid] = swapped(settings_[gid], ids);
    saveSettings();
}

// Cases
Json Store::addCase(const std::string& gid, const CaseInput& in) {
    std::lock_guard<std::mutex> l(mu_);
    long long no = 0;
    for (auto& c : cases_)
        if (c["guild_id"].asStr() == gid)
            no = std::max(no, c["case_no"].asInt());
    Json c = jobj({{"id", nextCaseId_++},
                   {"guild_id", gid},
                   {"case_no", no + 1},
                   {"user_id", in.userId},
                   {"user_name", in.userName},
                   {"action", in.action},
                   {"reason", in.reason},
                   {"moderator", in.moderator},
                   {"source", in.source},
                   {"ts", nowIso()},
                   {"expires", in.expires.empty() ? Json() : Json(in.expires)},
                   {"active", 1}});
    cases_.push_back(c);
    saveCases();
    return c;
}

std::vector<Json> Store::listCases(const std::string& gid, const CaseQuery& q) const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<Json> out;
    std::string s = lower(q.search);
    std::string sNum = s;
    if (!sNum.empty() && sNum[0] == '#')
        sNum = sNum.substr(1);
    for (auto it = cases_.rbegin(); it != cases_.rend(); ++it) {
        const Json& c = *it;
        if (c["guild_id"].asStr() != gid)
            continue;
        if (!q.userId.empty() && c["user_id"].asStr() != q.userId)
            continue;
        if (!q.action.empty() && q.action != "all" && c["action"].asStr() != q.action)
            continue;
        if (!s.empty() &&
            !(contains(lower(c["user_name"].asStr()), s) || contains(lower(c["reason"].asStr()), s) ||
              contains(lower(c["moderator"].asStr()), s) || c["user_id"].asStr() == q.search ||
              std::to_string(c["case_no"].asInt()) == sNum))
            continue;
        out.push_back(c);
    }
    std::stable_sort(out.begin(), out.end(), [](const Json& a, const Json& b) {
        return a["case_no"].asInt() > b["case_no"].asInt();
    });
    size_t lim = std::max<size_t>(1, std::min<size_t>(5000, q.limit));
    if (out.size() > lim)
        out.resize(lim);
    return out;
}

Json Store::getCase(const std::string& gid, long long no) const {
    std::lock_guard<std::mutex> l(mu_);
    for (auto& c : cases_)
        if (c["guild_id"].asStr() == gid && c["case_no"].asInt() == no)
            return c;
    return Json();
}

void Store::setCaseActive(const std::string& gid, long long no, bool active) {
    std::lock_guard<std::mutex> l(mu_);
    for (auto& c : cases_)
        if (c["guild_id"].asStr() == gid && c["case_no"].asInt() == no)
            c["active"] = active ? 1 : 0;
    saveCases();
}

void Store::setCaseReason(const std::string& gid, long long no, const std::string& reason) {
    std::lock_guard<std::mutex> l(mu_);
    for (auto& c : cases_)
        if (c["guild_id"].asStr() == gid && c["case_no"].asInt() == no)
            c["reason"] = reason;
    saveCases();
}

long long Store::countActiveWarns(const std::string& gid, const std::string& uid,
                                  const std::string& since) const {
    std::lock_guard<std::mutex> l(mu_);
    long long n = 0;
    for (auto& c : cases_)
        if (c["guild_id"].asStr() == gid && c["user_id"].asStr() == uid && c["action"].asStr() == "warn" &&
            c["active"].asInt() == 1 && (since.empty() || c["ts"].asStr() >= since))
            n++;
    return n;
}

long long Store::clearWarns(const std::string& gid, const std::string& uid) {
    std::lock_guard<std::mutex> l(mu_);
    long long n = 0;
    for (auto& c : cases_)
        if (c["guild_id"].asStr() == gid && c["user_id"].asStr() == uid && c["action"].asStr() == "warn" &&
            c["active"].asInt() == 1) {
            c["active"] = 0;
            n++;
        }
    if (n)
        saveCases();
    return n;
}

void Store::closeTempbans(const std::string& gid, const std::string& uid, long long keep) {
    std::lock_guard<std::mutex> l(mu_);
    bool ch = false;
    for (auto& c : cases_)
        if (c["guild_id"].asStr() == gid && c["user_id"].asStr() == uid && c["action"].asStr() == "tempban" &&
            c["active"].asInt() == 1 && c["case_no"].asInt() != keep) {
            c["active"] = 0;
            ch = true;
        }
    if (ch)
        saveCases();
}

std::vector<Json> Store::dueCases(const std::string& nowS) const {
    std::lock_guard<std::mutex> l(mu_);
    std::string n = nowS.empty() ? nowIso() : nowS;
    std::vector<Json> out;
    for (auto& c : cases_)
        if (c["active"].asInt() == 1 && c["action"].asStr() == "tempban" && c["expires"].isStr() &&
            c["expires"].asStr() <= n)
            out.push_back(c);
    return out;
}

Json Store::userCaseSummary(const std::string& gid, const std::string& uid) const {
    std::lock_guard<std::mutex> l(mu_);
    Json o = Json::object();
    for (auto& c : cases_)
        if (c["guild_id"].asStr() == gid && c["user_id"].asStr() == uid) {
            const std::string a = c["action"].asStr();
            o[a] = o[a].asInt() + 1;
        }
    return o;
}

size_t Store::caseCount(const std::string& gid) const {
    std::lock_guard<std::mutex> l(mu_);
    size_t n = 0;
    for (auto& c : cases_)
        if (gid.empty() || c["guild_id"].asStr() == gid)
            n++;
    return n;
}

// Notes
Json Store::addNote(const std::string& gid, const std::string& uid, const std::string& name,
                    const std::string& note, const std::string& author) {
    std::lock_guard<std::mutex> l(mu_);
    Json n = jobj({{"id", nextNote_++},
                   {"guild_id", gid},
                   {"user_id", uid},
                   {"user_name", name},
                   {"note", note},
                   {"author", author},
                   {"ts", nowIso()}});
    notes_.push_back(n);
    saveNotes();
    return n;
}

std::vector<Json> Store::listNotes(const std::string& gid, const std::string& uid) const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<Json> out;
    for (auto it = notes_.rbegin(); it != notes_.rend(); ++it)
        if ((*it)["guild_id"].asStr() == gid && (*it)["user_id"].asStr() == uid)
            out.push_back(*it);
    return out;
}

void Store::deleteNote(long long id) {
    std::lock_guard<std::mutex> l(mu_);
    notes_.erase(
        std::remove_if(notes_.begin(), notes_.end(), [&](const Json& n) { return n["id"].asInt() == id; }),
        notes_.end());
    saveNotes();
}

// Messages
void Store::saveMessage(const Json& r) {
    std::lock_guard<std::mutex> l(mu_);
    std::string id = r["id"].text();
    if (id.empty())
        return;
    Json row = jobj({{"id", id},
                     {"guild_id", r["guild_id"].text()},
                     {"channel_id", r["channel_id"].text()},
                     {"channel", r["channel"].asStr()},
                     {"author_id", r["author_id"].text()},
                     {"author", r["author"].asStr()},
                     {"author_display", r["author_display"].asStr()},
                     {"avatar", r["avatar"].asStr()},
                     {"is_bot", r["is_bot"].asBool()},
                     {"ts", r["ts"].asStr()},
                     {"content", r["content"].asStr()},
                     {"media", r["media"].isArr() ? r["media"] : Json::array()},
                     {"deleted", false},
                     {"edited", false}});
    auto it = msgs_.find(id);
    // a link preview arriving is not an edit
    if (it != msgs_.end()) {
        if (r["edited"].asBool() || it->second["content"].asStr() != row["content"].asStr())
            it->second["edited"] = true;
        it->second["content"] = row["content"];
        it->second["media"] = row["media"];
        row = it->second;
    } else
        msgs_[id] = row;
    appendFile(file("messages.jsonl"), row.dump() + "\n");
    // keep the file from growing forever: drop the oldest tenth
    if (msgs_.size() > kMaxMessages) {
        std::vector<std::pair<std::string, std::string>> order;
        for (auto& kv : msgs_)
            order.push_back({kv.second["ts"].asStr(), kv.first});
        std::sort(order.begin(), order.end());
        for (size_t i = 0; i < order.size() / 10; i++)
            msgs_.erase(order[i].second);
        rewriteMessages();
    }
}

void Store::patchLine(const Json& p) {
    appendFile(file("messages.jsonl"), p.dump() + "\n");
    patchLines_++;
}

void Store::markDeleted(const std::string& id) {
    std::lock_guard<std::mutex> l(mu_);
    auto it = msgs_.find(id);
    if (it == msgs_.end() || it->second["deleted"].asBool())
        return;
    it->second["deleted"] = true;
    patchLine(jobj({{"id", id}, {"patch", "deleted"}}));
}

void Store::moveMessages(const std::string& from, const std::string& to) {
    std::lock_guard<std::mutex> l(mu_);
    std::string lines;
    for (auto& kv : msgs_)
        if (kv.second["channel_id"].asStr() == from) {
            kv.second["channel_id"] = to;
            lines += kv.second.dump() + "\n";
        }
    if (!lines.empty())
        appendFile(file("messages.jsonl"), lines);
}

void Store::repostMessage(const std::string& id, const std::string& newId, const std::string& cid,
                          const Json& media) {
    std::lock_guard<std::mutex> l(mu_);
    auto it = msgs_.find(id);
    if (it == msgs_.end() || newId.empty() || newId == id)
        return;
    Json row = it->second;
    row["id"] = newId;
    row["channel_id"] = cid;
    row["media"] = media;
    msgs_.erase(it);
    msgs_[newId] = row;
    appendFile(file("messages.jsonl"), row.dump() + "\n");
    patchLine(jobj({{"id", id}, {"patch", "gone"}}));
}

Json Store::getMessage(const std::string& id) const {
    std::lock_guard<std::mutex> l(mu_);
    auto it = msgs_.find(id);
    return it == msgs_.end() ? Json() : it->second;
}

std::vector<Json> Store::messages(const std::string& gid, const MessageQuery& q) const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<const Json*> hit;
    std::string s = lower(q.q);
    for (auto& kv : msgs_) {
        const Json& m = kv.second;
        if (m["guild_id"].asStr() != gid)
            continue;
        if (!q.channelId.empty() && m["channel_id"].asStr() != q.channelId)
            continue;
        if (!s.empty() &&
            !(contains(lower(m["author"].asStr()), s) || contains(lower(m["author_display"].asStr()), s) ||
              contains(lower(m["content"].asStr()), s) || m["author_id"].asStr() == q.q))
            continue;
        if (q.mediaOnly && m["media"].size() == 0)
            continue;
        if (q.hideBots && m["is_bot"].asBool())
            continue;
        hit.push_back(&m);
    }
    std::sort(hit.begin(), hit.end(), [](const Json* a, const Json* b) {
        int c = (*a)["ts"].asStr().compare((*b)["ts"].asStr());
        return c != 0 ? c > 0 : (*a)["id"].asStr() > (*b)["id"].asStr();
    });
    size_t lim = std::max<size_t>(1, std::min<size_t>(5000, q.limit));
    if (hit.size() > lim)
        hit.resize(lim);
    std::vector<Json> out;
    for (auto it = hit.rbegin(); it != hit.rend(); ++it)
        out.push_back(**it);
    return out;
}

size_t Store::messageCount(const std::string& gid) const {
    std::lock_guard<std::mutex> l(mu_);
    if (gid.empty())
        return msgs_.size();
    size_t n = 0;
    for (auto& kv : msgs_)
        if (kv.second["guild_id"].asStr() == gid)
            n++;
    return n;
}

size_t Store::deleteOldMessages(int days) {
    std::lock_guard<std::mutex> l(mu_);
    std::string cut = isoUtc(nowSec() - days * 86400.0);
    size_t n = 0;
    for (auto it = msgs_.begin(); it != msgs_.end();) {
        if (it->second["ts"].asStr() < cut) {
            it = msgs_.erase(it);
            n++;
        } else
            ++it;
    }
    if (n)
        rewriteMessages();
    return n;
}

size_t Store::deleteMessagesOf(const std::string& gid) {
    std::lock_guard<std::mutex> l(mu_);
    size_t n = 0;
    for (auto it = msgs_.begin(); it != msgs_.end();) {
        if (it->second["guild_id"].asStr() == gid) {
            it = msgs_.erase(it);
            n++;
        } else
            ++it;
    }
    if (n)
        rewriteMessages();
    return n;
}

// Actions
Json Store::logAction(const std::string& who, const std::string& gid, const std::string& guild,
                      const std::string& text) {
    std::lock_guard<std::mutex> l(mu_);
    Json a = jobj({{"id", nextAction_++},
                   {"ts", nowIso()},
                   {"who", who},
                   {"guild_id", gid},
                   {"guild", guild},
                   {"text", text}});
    actions_.push_back(a);
    if (actions_.size() > kMaxActions)
        actions_.erase(actions_.begin(), actions_.begin() + (long)(actions_.size() - kMaxActions));
    actionsDirty_ = true;
    if (actions_.size() % 20 == 0)
        saveActions();
    return a;
}

std::vector<Json> Store::recentActions(size_t limit, const std::string& gid) const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<Json> out;
    for (auto it = actions_.rbegin(); it != actions_.rend() && out.size() < limit; ++it)
        if (gid.empty() || (*it)["guild_id"].asStr() == gid)
            out.push_back(*it);
    return out;
}

void Store::clearActions() {
    std::lock_guard<std::mutex> l(mu_);
    actions_.clear();
    saveActions();
}

// Housekeeping
StoreStats Store::stats() const {
    std::lock_guard<std::mutex> l(mu_);
    StoreStats s;
    s.messages = msgs_.size();
    s.cases = cases_.size();
    s.notes = notes_.size();
    s.actions = actions_.size();
    for (const char* n : {"settings.json", "cases.json", "notes.json", "actions.json", "messages.jsonl"}) {
        long long f = fileSize(file(n));
        if (f > 0)
            s.size += f;
    }
    return s;
}

void Store::vacuum() {
    std::lock_guard<std::mutex> l(mu_);
    rewriteMessages();
    saveActions();
    saveCases();
    saveNotes();
    saveSettings();
}

std::string Store::backupTo(const std::string& dest) {
    std::lock_guard<std::mutex> l(mu_);
    if (actionsDirty_)
        saveActions();
    makeDirs(dest);
    for (const char* n : {"settings.json", "cases.json", "notes.json", "actions.json", "messages.jsonl"}) {
        std::string t;
        if (fileExists(file(n)) && readFile(file(n), t))
            writeFile(pathJoin(dest, n), t);
    }
    return dest;
}

}  // namespace vg
