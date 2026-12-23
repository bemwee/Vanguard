// remote.h - Vanguard's "cloud" without a server. Everything rides on the GitHub repo:
//   news.json     owner broadcasts ("mail"): shown in the app
//   banlist.json  machines / keys the owner revoked: the app refuses to run for them
// Both files are SIGNED with the owner's private key ({"payload":{...},"sig":"<base64>"}), so nobody can
// forge a broadcast or un-ban themselves by editing a copy. A missing file just means "nothing yet".
#pragma once
#include <string>
#include <vector>
#include "json.h"
#include "net.h"

namespace vg {
namespace remote {

/// exactly what Python's json.dumps(x, sort_keys=True, separators=(",", ":")) writes - this is what gets
/// signed
std::string canonicalJson(const Json& v);
// {"payload":..., "sig":...}
Json signPayload(const std::string& privateKeyHex, const Json& payload);
/// the payload when the signature is the owner's, otherwise null
Json verifyDoc(const Json& doc, const std::string& publicKeyHex);

/// a message as the app shows it: every field present, newest first
std::vector<Json> normalizeNews(const Json& payload);

class Remote {
public:
    Remote(Net* net, const std::string& repo, const std::string& publicKeyHex = "");
    std::string repo, branch = "main", rawBase = "https://raw.githubusercontent.com", publicKeyHex;
    int timeoutMs = 12000;
    // false when the last fetch could not reach GitHub at all
    bool reachable = true;
    // when the server answered, by its own clock (0 = unknown)
    double serverTime = 0;
    // verified messages [{id,title,body,kind,time}], newest first
    std::vector<Json> news();
    // verified {"machines":[...],"keys":[...],"message":"..."} or null
    Json banlist();
    /// the message to show when this machine / key is revoked, or "" when all is fine
    std::string checkBanned(const std::string& machineId, long long keyId = -1);

private:
    Json fetch(const std::string& name);
    Net* net_;
};

}  // namespace remote
}  // namespace vg
