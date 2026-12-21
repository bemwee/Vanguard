// fake_github.h - an in-memory GitHub for tests: the repo API (contents, releases, uploads),
// raw.githubusercontent.com and release downloads.
#pragma once
#include <map>
#include <mutex>
#include <set>
#include "../src/core/json.h"
#include "../src/core/net.h"
#include "../src/core/util.h"

namespace fake {
using namespace vg;

class GitHub : public Net {
public:
    struct File {
        std::string bytes, sha;
    };

    struct Release {
        long long id = 0;
        std::string tag, name, body;
        std::map<std::string, std::string> assets;
        bool draft = false;
    };

    mutable std::recursive_mutex mu;
    std::string repo = "bemwee/Vanguard", token = "ghp_TESTTOKEN", login = "silenthill", branch = "main";
    bool exists = true, isEmpty = false, canPush = true, isPrivate = false;
    // status 0 for everything
    bool offline = false;
    // every API call answers 403 "API rate limit exceeded"
    bool rateLimited = false;
    // repo files by path
    std::map<std::string, File> files;
    // oldest first
    std::vector<Release> releases;
    // "METHOD /path"
    std::vector<std::string> log;
    // asset names whose upload answers 500
    std::set<std::string> failUploads;
    // the next request whose "METHOD /path" contains this answers failOnceStatus (once)
    std::string failOnce;
    int failOnceStatus = 500;
    std::string failAlways;
    // every request containing this answers failAlwaysStatus
    int failAlwaysStatus = 500;
    // the next N contents PUTs answer 409 (somebody else saved first)
    int conflictOnNextPut = 0;
    // full url -> body (to simulate a tampered download)
    std::map<std::string, std::string> downloadOverride;
    // full urls that answer 404
    std::set<std::string> downloadFail;
    long long nextRelease = 100;
    int nextSha = 1;

    int count(const std::string& prefix) const {
        std::lock_guard<std::recursive_mutex> l(mu);
        int n = 0;
        for (const auto& s : log) {
            if (startsWith(s, prefix))
                n++;
        }
        return n;
    }

    bool saw(const std::string& line) const {
        std::lock_guard<std::recursive_mutex> l(mu);
        for (const auto& s : log) {
            if (s == line)
                return true;
        }
        return false;
    }

    bool hasFile(const std::string& n) const {
        std::lock_guard<std::recursive_mutex> l(mu);
        return files.count(n) > 0;
    }

    Json fileJson(const std::string& n) const {
        std::lock_guard<std::recursive_mutex> l(mu);
        auto it = files.find(n);
        return it == files.end() ? Json() : Json::parse(it->second.bytes);
    }

    void putRaw(const std::string& n, const std::string& bytes) {
        std::lock_guard<std::recursive_mutex> l(mu);
        files[n] = File{bytes, "sha" + std::to_string(nextSha++)};
        isEmpty = false;
    }

    /// a finished release as the real one would look (used by the updater tests)
    Release& addRelease(const std::string& tag, const std::string& exe, const std::string& sig,
                        const std::string& body = "notes") {
        std::lock_guard<std::recursive_mutex> l(mu);
        Release r;
        r.id = nextRelease++;
        r.tag = tag;
        r.name = "Vanguard";
        r.body = body;
        if (!exe.empty())
            r.assets["Vanguard.exe"] = exe;
        if (!sig.empty())
            r.assets["Vanguard.exe.sig"] = sig;
        releases.push_back(r);
        return releases.back();
    }

    // empty = https://github.com/<repo>/releases/download ; tests set another host
    std::string downloadBase;

    std::string downloadUrl(const std::string& tag, const std::string& asset) const {
        return (downloadBase.empty() ? "https://github.com/" + repo + "/releases/download" : downloadBase) +
               "/" + tag + "/" + asset;
    }

    HttpResponse http(const HttpRequest& req) override {
        std::lock_guard<std::recursive_mutex> lock(mu);
        HttpResponse out;
        if (offline) {
            out.status = 0;
            out.error = "offline";
            return out;
        }
        std::string url = req.url, query;
        size_t qm = url.find('?');
        if (qm != std::string::npos) {
            query = url.substr(qm + 1);
            url = url.substr(0, qm);
        }
        size_t he = url.find("://");
        std::string host, path;
        if (he == std::string::npos)
            return reply(404, "no scheme");
        size_t ps = url.find('/', he + 3);
        host = url.substr(he + 3, ps == std::string::npos ? std::string::npos : ps - he - 3);
        path = ps == std::string::npos ? "/" : url.substr(ps);
        std::string line = req.method + " " + (host == "api.github.com" ? path : "[" + host + "]" + path);
        log.push_back(line);
        if (!failAlways.empty() && line.find(failAlways) != std::string::npos)
            return jsonReply(failAlwaysStatus, jobj({{"message", "boom"}}));
        if (!failOnce.empty() && line.find(failOnce) != std::string::npos) {
            failOnce.clear();
            return jsonReply(failOnceStatus, jobj({{"message", "Server Error"}}));
        }

        std::string auth;
        for (const auto& h : req.headers) {
            if (lower(h.first) == "authorization")
                auth = h.second;
        }
        if (host == "raw.githubusercontent.com")
            return raw(path);
        if (host == "github.com")
            return download(url, path);
        if (host != "api.github.com" && host != "uploads.github.com")
            return reply(404, "unknown host");

        if (rateLimited)
            return jsonReply(403, jobj({{"message", "API rate limit exceeded for 1.2.3.4."}}));
        bool write = req.method != "GET";
        if (!auth.empty() && auth != "Bearer " + token)
            return jsonReply(401, jobj({{"message", "Bad credentials"}}));
        if (write && auth.empty())
            return jsonReply(401, jobj({{"message", "Requires authentication"}}));

        std::vector<std::string> s;
        for (const auto& p : split(path, '/')) {
            if (!p.empty())
                s.push_back(p);
        }
        // /repos/{owner}/{name}/...
        if (s.size() < 3 || s[0] != "repos")
            return jsonReply(404, jobj({{"message", "Not Found"}}));
        std::string full = s[1] + "/" + s[2];
        if (!exists || lower(full) != lower(repo))
            return jsonReply(404, jobj({{"message", "Not Found"}}));
        std::string m = req.method;

        // /repos/o/n/releases/{id}/assets?name=X
        if (host == "uploads.github.com") {
            if (m == "POST" && s.size() == 6 && s[3] == "releases" && s[5] == "assets") {
                std::string name;
                for (const auto& kv : split(query, '&')) {
                    if (startsWith(kv, "name="))
                        name = urlDecode(kv.substr(5));
                }
                Release* r = find(s[4]);
                if (!r)
                    return jsonReply(404, jobj({{"message", "Not Found"}}));
                if (name.empty())
                    return jsonReply(422, jobj({{"message", "Validation Failed"}}));
                if (failUploads.count(name))
                    return jsonReply(500, jobj({{"message", "upload failed"}}));
                if (r->assets.count(name))
                    return jsonReply(422, jobj({{"message", "Validation Failed: already_exists"}}));
                r->assets[name] = req.body;
                return jsonReply(201, jobj({{"name", name},
                                            {"size", (long long)req.body.size()},
                                            {"browser_download_url", downloadUrl(r->tag, name)}}));
            }
            return jsonReply(404, jobj({{"message", "Not Found"}}));
        }

        if (s.size() == 3 && m == "GET") {
            Json perm = jobj({{"push", canPush}, {"admin", canPush}, {"pull", true}});
            return jsonReply(200, jobj({{"full_name", repo},
                                        {"default_branch", branch},
                                        {"private", isPrivate},
                                        {"permissions", perm}}));
        }
        if (s.size() == 4 && s[3] == "commits" && m == "GET") {
            if (isEmpty)
                return jsonReply(409, jobj({{"message", "Git Repository is empty."}}));
            return jsonReply(200, Json::array());
        }
        if (s.size() >= 5 && s[3] == "contents") {
            std::string name;
            for (size_t i = 4; i < s.size(); i++) {
                name += (i > 4 ? "/" : "") + s[i];
            }
            if (m == "GET") {
                auto it = files.find(name);
                if (it == files.end())
                    return jsonReply(404, jobj({{"message", "Not Found"}}));
                std::string b64 = base64Encode(it->second.bytes), wrapped;
                for (size_t i = 0; i < b64.size(); i += 60) {
                    wrapped += b64.substr(i, 60) + "\n";
                }
                return jsonReply(200, jobj({{"name", name},
                                            {"sha", it->second.sha},
                                            {"content", wrapped},
                                            {"encoding", "base64"}}));
            }
            if (m == "PUT") {
                if (!canPush)
                    return jsonReply(403,
                                     jobj({{"message", "Resource not accessible by personal access token"}}));
                if (conflictOnNextPut > 0) {
                    conflictOnNextPut--;
                    return jsonReply(409, jobj({{"message", name + " does not match sha"}}));
                }
                std::string perr;
                Json b = Json::parse(req.body, &perr);
                if (!perr.empty() || !b["content"].isStr())
                    return jsonReply(422, jobj({{"message", "Invalid request."}}));
                std::string bytes;
                if (!base64Decode(b["content"].asStr(), bytes))
                    return jsonReply(422, jobj({{"message", "content is not valid Base64"}}));
                auto it = files.find(name);
                if (it != files.end()) {
                    if (!b["sha"].isStr())
                        return jsonReply(422,
                                         jobj({{"message", "Invalid request. \"sha\" wasn't supplied."}}));
                    if (b["sha"].asStr() != it->second.sha)
                        return jsonReply(409,
                                         jobj({{"message", name + " does not match " + b["sha"].asStr()}}));
                }
                std::string sha = "sha" + std::to_string(nextSha++);
                bool created = it == files.end();
                files[name] = File{bytes, sha};
                isEmpty = false;
                return jsonReply(created ? 201 : 200,
                                 jobj({{"content", jobj({{"name", name}, {"sha", sha}})}}));
            }
        }
        if (s.size() >= 4 && s[3] == "releases") {
            if (s.size() == 5 && s[4] == "latest" && m == "GET") {
                for (size_t i = releases.size(); i-- > 0;) {
                    if (!releases[i].draft)
                        return jsonReply(200, releaseJson(releases[i]));
                }
                return jsonReply(404, jobj({{"message", "Not Found"}}));
            }
            if (s.size() == 4 && m == "POST") {
                if (!canPush)
                    return jsonReply(403,
                                     jobj({{"message", "Resource not accessible by personal access token"}}));
                Json b = Json::parse(req.body);
                std::string tag = b["tag_name"].asStr();
                if (tag.empty())
                    return jsonReply(422, jobj({{"message", "Validation Failed"}}));
                for (const auto& r : releases) {
                    if (r.tag == tag)
                        return jsonReply(422, jobj({{"message", "Validation Failed"},
                                                    {"errors", jarr({jobj({{"code", "already_exists"}})})}}));
                }
                Release r;
                r.id = nextRelease++;
                r.tag = tag;
                r.name = b["name"].asStr();
                r.body = b["body"].asStr();
                releases.push_back(r);
                return jsonReply(201, releaseJson(releases.back()));
            }
            if (s.size() == 5 && m == "DELETE") {
                for (size_t i = 0; i < releases.size(); i++) {
                    if (std::to_string(releases[i].id) == s[4]) {
                        releases.erase(releases.begin() + (long)i);
                        out.status = 204;
                        return out;
                    }
                }
                return jsonReply(404, jobj({{"message", "Not Found"}}));
            }
        }
        if (s.size() == 7 && s[3] == "git" && s[4] == "refs" && s[5] == "tags" && m == "DELETE") {
            out.status = 204;
            return out;
        }
        return jsonReply(404, jobj({{"message", "Not Found"}}));
    }

    std::unique_ptr<WebSocket> openSocket(const std::string&, std::string& err) override {
        err = "no sockets here";
        return nullptr;
    }

private:
    static HttpResponse reply(int status, const std::string& body) {
        HttpResponse r;
        r.status = status;
        r.body = body;
        return r;
    }

    static HttpResponse jsonReply(int status, const Json& j) { return reply(status, j.dump()); }

    Release* find(const std::string& id) {
        for (auto& r : releases) {
            if (std::to_string(r.id) == id)
                return &r;
        }
        return nullptr;
    }

    Json releaseJson(const Release& r) const {
        Json assets = Json::array();
        for (const auto& a : r.assets)
            assets.push(jobj({{"name", a.first},
                              {"size", (long long)a.second.size()},
                              {"browser_download_url", downloadUrl(r.tag, a.first)}}));
        return jobj({{"id", r.id},
                     {"tag_name", r.tag},
                     {"name", r.name},
                     {"body", r.body},
                     {"draft", r.draft},
                     {"html_url", "https://github.com/" + repo + "/releases/tag/" + r.tag},
                     {"upload_url", "https://uploads.github.com/repos/" + repo + "/releases/" +
                                        std::to_string(r.id) + "/assets{?name,label}"},
                     {"assets", assets}});
    }

    // /owner/name/branch/file
    HttpResponse raw(const std::string& path) {
        std::vector<std::string> s;
        for (const auto& p : split(path, '/')) {
            if (!p.empty())
                s.push_back(p);
        }
        if (s.size() < 4 || lower(s[0] + "/" + s[1]) != lower(repo) || s[2] != branch || !exists)
            return reply(404, "404: Not Found");
        std::string name;
        for (size_t i = 3; i < s.size(); i++) {
            name += (i > 3 ? "/" : "") + s[i];
        }
        auto it = files.find(name);
        if (it == files.end())
            return reply(404, "404: Not Found");
        return reply(200, it->second.bytes);
    }

    // /owner/name/releases/download/{tag}/{asset}
    HttpResponse download(const std::string& url, const std::string& path) {
        auto ov = downloadOverride.find(url);
        if (ov != downloadOverride.end())
            return reply(200, ov->second);
        if (downloadFail.count(url))
            return reply(404, "Not Found");
        std::vector<std::string> s;
        for (const auto& p : split(path, '/')) {
            if (!p.empty())
                s.push_back(p);
        }
        if (s.size() == 6 && lower(s[0] + "/" + s[1]) == lower(repo) && s[2] == "releases" &&
            s[3] == "download") {
            for (const auto& r : releases) {
                if (r.tag == s[4]) {
                    auto a = r.assets.find(s[5]);
                    if (a != r.assets.end())
                        return reply(200, a->second);
                }
            }
        }
        return reply(404, "Not Found");
    }
};

// namespace fake
}  // namespace fake
