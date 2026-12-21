// store.h - the bot's database: cases, notes, saved messages, per-server settings, action log. Plain JSON files in one folder (no database needed).
#pragma once
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "json.h"

namespace vg {

struct CaseQuery { std::string userId, action, search; size_t limit = 500; };
struct MessageQuery { std::string channelId, q; bool mediaOnly = false, hideBots = false; size_t limit = 500; };
struct CaseInput { std::string userId, userName, action, reason, moderator, source = "panel", expires; };
struct StoreStats { size_t messages = 0, cases = 0, notes = 0, actions = 0; long long size = 0; };

class Store {
public:
    explicit Store(const std::string& dir);
    std::string dir;

    // ---- per-server settings (JSON values); gid "0" = global
    Json getGs(const std::string& gid, const std::string& key, const Json& dflt = Json()) const;
    void setGs(const std::string& gid, const std::string& key, const Json& value);
    // ---- cases
    Json addCase(const std::string& gid, const CaseInput& in);
    std::vector<Json> listCases(const std::string& gid, const CaseQuery& q = CaseQuery()) const;   // newest first
    Json getCase(const std::string& gid, long long no) const;                                       // null if none
    void setCaseActive(const std::string& gid, long long no, bool active);
    void setCaseReason(const std::string& gid, long long no, const std::string& reason);
    long long countActiveWarns(const std::string& gid, const std::string& uid, const std::string& sinceIso = "") const;
    long long clearWarns(const std::string& gid, const std::string& uid);
    void closeTempbans(const std::string& gid, const std::string& uid, long long keepCase = -1);
    std::vector<Json> dueCases(const std::string& nowIso = "") const;
    Json userCaseSummary(const std::string& gid, const std::string& uid) const;                    // {action: count}
    size_t caseCount(const std::string& gid) const;
    // ---- notes
    Json addNote(const std::string& gid, const std::string& uid, const std::string& name, const std::string& note, const std::string& author);
    std::vector<Json> listNotes(const std::string& gid, const std::string& uid) const;              // newest first
    void deleteNote(long long id);
    // ---- saved messages
    void saveMessage(const Json& row);
    void markDeleted(const std::string& id);
    Json getMessage(const std::string& id) const;
    std::vector<Json> messages(const std::string& gid, const MessageQuery& q = MessageQuery()) const;   // oldest first (the newest `limit`)
    size_t messageCount(const std::string& gid = "") const;
    size_t deleteOldMessages(int days);
    size_t deleteMessagesOf(const std::string& gid);
    // ---- action log
    Json logAction(const std::string& who, const std::string& gid, const std::string& guild, const std::string& text);
    std::vector<Json> recentActions(size_t limit = 300, const std::string& gid = "") const;          // newest first
    void clearActions();
    // ---- housekeeping
    StoreStats stats() const;
    void vacuum();                                           // rewrite the message file without its patch lines
    std::string backupTo(const std::string& destDir);        // copies every file, returns the folder
    void flush();                                            // write anything pending (the action log is written in batches)

private:
    std::string file(const char* n) const;
    void loadAll();
    void saveSettings(); void saveCases(); void saveNotes(); void saveActions(); void rewriteMessages();
    void patchLine(const Json& patch);
    mutable std::mutex mu_;
    Json settings_ = Json::object();                          // gid -> {key: value}
    std::vector<Json> cases_, notes_, actions_;
    std::map<std::string, Json> msgs_;                        // id -> row
    long long nextNote_ = 1, nextAction_ = 1, nextCaseId_ = 1;
    bool actionsDirty_ = false;
    size_t patchLines_ = 0;
};

}  // namespace vg
