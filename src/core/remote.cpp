#include "remote.h"
#include <algorithm>
#include <cstdio>
#include "crypto.h"
#include "license.h"
#include "util.h"

namespace vg {
namespace remote {

// Python-compatible JSON text
static void putU(std::string& out, unsigned cu) {
    char b[8];
    std::snprintf(b, sizeof b, "\\u%04x", cu);
    out += b;
}

static void canonString(std::string& out, const std::string& s) {
    out += '"';
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x80) {
            i++;
            switch (c) {
                case '"':
                    out += "\\\"";
                    break;
                case '\\':
                    out += "\\\\";
                    break;
                case '\n':
                    out += "\\n";
                    break;
                case '\r':
                    out += "\\r";
                    break;
                case '\t':
                    out += "\\t";
                    break;
                case '\b':
                    out += "\\b";
                    break;
                case '\f':
                    out += "\\f";
                    break;
                default:
                    // Python's ensure_ascii escapes everything outside space..~
                    if (c < 0x20 || c == 0x7f)
                        putU(out, c);
                    else
                        out += (char)c;
            }
            continue;
        }
        unsigned cp = 0xFFFD;
        size_t n = 1;
        if ((c & 0xE0) == 0xC0 && i + 1 < s.size() && ((unsigned char)s[i + 1] & 0xC0) == 0x80) {
            cp = ((c & 0x1Fu) << 6) | ((unsigned char)s[i + 1] & 0x3Fu);
            n = 2;
            if (cp < 0x80)
                cp = 0xFFFD;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < s.size() && ((unsigned char)s[i + 1] & 0xC0) == 0x80 &&
                   ((unsigned char)s[i + 2] & 0xC0) == 0x80) {
            cp = ((c & 0x0Fu) << 12) | (((unsigned char)s[i + 1] & 0x3Fu) << 6) |
                 ((unsigned char)s[i + 2] & 0x3Fu);
            n = 3;
            if (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))
                cp = 0xFFFD;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < s.size() && ((unsigned char)s[i + 1] & 0xC0) == 0x80 &&
                   ((unsigned char)s[i + 2] & 0xC0) == 0x80 && ((unsigned char)s[i + 3] & 0xC0) == 0x80) {
            cp = ((c & 0x07u) << 18) | (((unsigned char)s[i + 1] & 0x3Fu) << 12) |
                 (((unsigned char)s[i + 2] & 0x3Fu) << 6) | ((unsigned char)s[i + 3] & 0x3Fu);
            n = 4;
            if (cp < 0x10000 || cp > 0x10FFFF)
                cp = 0xFFFD;
        }
        i += n;
        if (cp >= 0x10000) {
            unsigned v = cp - 0x10000;
            putU(out, 0xD800 + (v >> 10));
            putU(out, 0xDC00 + (v & 0x3FF));
        } else
            putU(out, cp);
    }
    out += '"';
}

static void canon(std::string& out, const Json& v) {
    switch (v.type()) {
        case Json::Null:
            out += "null";
            break;
        case Json::Bool:
            out += v.asBool() ? "true" : "false";
            break;
        case Json::Int:
        case Json::Num:
            out += v.dump();
            break;
        case Json::Str:
            canonString(out, v.asStr());
            break;
        case Json::Arr:
            out += '[';
            for (size_t i = 0; i < v.size(); i++) {
                if (i)
                    out += ',';
                canon(out, v.at(i));
            }
            out += ']';
            break;
        case Json::Obj: {
            std::vector<std::string> keys = v.keys();
            std::sort(keys.begin(), keys.end());
            out += '{';
            for (size_t i = 0; i < keys.size(); i++) {
                if (i)
                    out += ',';
                canonString(out, keys[i]);
                out += ':';
                canon(out, v[keys[i]]);
            }
            out += '}';
            break;
        }
    }
}

std::string canonicalJson(const Json& v) {
    std::string s;
    canon(s, v);
    return s;
}

Json signPayload(const std::string& privateKeyHex, const Json& payload) {
    std::string seed;
    if (!license::isHex64(trim(privateKeyHex)) || !hexDecode(trim(privateKeyHex), seed))
        throw UserError("The signing key must be 64 letters/digits (0-9, a-f).");
    Json doc = Json::object();
    doc["payload"] = payload;
    doc["sig"] = base64Encode(ed25519Sign(canonicalJson(payload), seed));
    return doc;
}

Json verifyDoc(const Json& doc, const std::string& publicKeyHex) {
    if (!doc.isObj() || !doc.has("payload") || !doc["sig"].isStr())
        return Json();
    std::string sig, pub;
    if (!base64Decode(doc["sig"].asStr(), sig) || sig.size() != 64 || !hexDecode(publicKeyHex, pub) ||
        pub.size() != 32)
        return Json();
    return ed25519Verify(canonicalJson(doc["payload"]), sig, pub) ? doc["payload"] : Json();
}

std::vector<Json> normalizeNews(const Json& payload) {
    std::vector<Json> out;
    const Json& list = payload["messages"];
    size_t i = 0;
    for (const Json& m : list.arr()) {
        size_t idx = i++;
        if (!m.isObj())
            continue;
        Json id = m.has("id") ? m["id"] : (m.has("time") ? m["time"] : Json((long long)idx));
        out.push_back(jobj({{"id", id},
                            {"title", m["title"].text()},
                            {"body", m["body"].text()},
                            {"kind", m["kind"].isStr() ? m["kind"].asStr() : std::string("info")},
                            {"time", m["time"].isNumber() ? m["time"].asInt() : 0LL}}));
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const Json& a, const Json& b) { return a["time"].asInt() > b["time"].asInt(); });
    return out;
}

// Fetching
Remote::Remote(Net* net, const std::string& r, const std::string& pub)
    : repo(r), publicKeyHex(pub.empty() ? license::kPublicKeyHex : pub), net_(net) {}

Json Remote::fetch(const std::string& name) {
    if (repo.empty())
        return Json();
    HttpRequest req;
    req.url = rawBase + "/" + repo + "/" + branch + "/" + name + "?t=" + std::to_string((long long)nowSec());
    req.headers = {{"User-Agent", "Vanguard"}, {"Cache-Control", "no-cache"}};
    req.timeoutMs = timeoutMs;
    HttpResponse r = net_->http(req);
    if (r.status == 0) {
        reachable = false;
        return Json();
    }
    reachable = true;
    serverTime = httpDate(r.header("date"));
    // 404 = nothing published yet
    if (r.status != 200)
        return Json();
    std::string err;
    Json doc = Json::parse(r.body, &err);
    return err.empty() ? doc : Json();
}

std::vector<Json> Remote::news() {
    Json payload = verifyDoc(fetch("news.json"), publicKeyHex);
    return payload.isNull() ? std::vector<Json>() : normalizeNews(payload);
}

Json Remote::banlist() {
    return verifyDoc(fetch("banlist.json"), publicKeyHex);
}

std::string Remote::checkBanned(const std::string& machineId, long long keyId) {
    Json bl = banlist();
    if (!bl.isObj())
        return "";
    bool hit = false;
    for (const Json& m : bl["machines"].arr()) {
        if (m.isStr() && m.asStr() == machineId && !machineId.empty())
            hit = true;
    }
    if (keyId >= 0) {
        for (const Json& k : bl["keys"].arr()) {
            if (k.isInt() && k.asInt() == keyId)
                hit = true;
        }
    }
    if (!hit)
        return "";
    return bl["message"].isStr() && !bl["message"].asStr().empty()
               ? bl["message"].asStr()
               : "Your access to Vanguard has been revoked.";
}

}  // namespace remote
}  // namespace vg
