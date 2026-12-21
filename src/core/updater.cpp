#include "updater.h"
#include "license.h"
#include "ownerkit.h"
#include "util.h"
#include "version.h"

namespace vg {

Updater::Updater(Net* net, const std::string& v, const std::string& r)
    : version(v), repo(r), publicKeyHex(license::kPublicKeyHex), net_(net) {}

std::string Updater::oldPath(const std::string& exe) {
    return exe.size() > 4 && lower(exe.substr(exe.size() - 4)) == ".exe"
               ? exe.substr(0, exe.size() - 4) + ".old.exe"
               : exe + ".old";
}

std::string Updater::newPath(const std::string& exe) {
    return exe.size() > 4 && lower(exe.substr(exe.size() - 4)) == ".exe"
               ? exe.substr(0, exe.size() - 4) + ".new.exe"
               : exe + ".new";
}

bool Updater::okUrl(const std::string& u) const {
    return u.compare(0, ("https://github.com/" + repo + "/").size(), "https://github.com/" + repo + "/") ==
               0 ||
           u.compare(0, api.size() + 1, api + "/") == 0;
}

UpdateInfo Updater::check() {
    UpdateInfo none;
    none.current = version;
    HttpRequest req;
    req.url = api + "/repos/" + repo + "/releases/latest";
    req.timeoutMs = timeoutMs;
    req.headers = {{"User-Agent", "Vanguard-Updater"}, {"Accept", "application/vnd.github+json"}};
    HttpResponse r = net_->http(req);
    if (r.status == 0)
        throw UserError("Couldn't reach GitHub - check your internet connection.");
    if (r.status == 404) {
        none.reason = "No release has been published yet.";
        return none;
    }
    if (r.status == 403 || r.status == 429)
        throw UserError("GitHub is limiting requests right now. Try again later.");
    if (r.status != 200)
        throw UserError("GitHub answered with an error (" + std::to_string(r.status) + ").");
    std::string err;
    Json d = Json::parse(r.body, &err);
    if (!err.empty() || !d.isObj())
        throw UserError("GitHub sent something unreadable.");
    std::string tag = d["tag_name"].asStr();
    int lv[3], cv[3];
    if (!parseVersion(tag, lv)) {
        none.reason = "The newest release has an odd version name, so it was ignored.";
        return none;
    }
    std::string latest = std::to_string(lv[0]) + "." + std::to_string(lv[1]) + "." + std::to_string(lv[2]);
    if (!parseVersion(version, cv) || compareVersions(latest, version) <= 0) {
        none.version = latest;
        return none;
    }
    UpdateInfo info;
    info.current = version;
    info.version = latest;
    info.tag = tag;
    info.notes = clip(d["body"].asStr(), 4000);
    std::string html = d["html_url"].asStr();
    info.url = html.compare(0, 19, "https://github.com/") == 0 ? html : releasePage();
    for (const Json& a : d["assets"].arr()) {
        std::string n = a["name"].asStr(), u = a["browser_download_url"].asStr();
        if (n == owner::kExeAsset) {
            info.exeUrl = u;
            info.size = a["size"].asInt();
        } else if (n == std::string(owner::kExeAsset) + ".sig")
            info.sigUrl = u;
    }
    if (info.exeUrl.empty() || info.sigUrl.empty()) {
        info.reason = "Version " + latest + " is on GitHub but its update files are not attached yet.";
        return info;
    }
    if (!okUrl(info.exeUrl) || !okUrl(info.sigUrl))
        throw UserError("The release points at a download address Vanguard does not trust.");
    info.available = true;
    return info;
}

std::string Updater::bytes(const std::string& url, long long cap, bool) {
    HttpRequest req;
    req.url = url;
    req.timeoutMs = 300000;
    req.headers = {{"User-Agent", "Vanguard-Updater"}, {"Accept", "application/octet-stream"}};
    HttpResponse r = net_->http(req);
    if (r.status == 0)
        throw UserError("The download stopped - check your internet connection.");
    if (r.status != 200)
        throw UserError("The download failed (" + std::to_string(r.status) + ").");
    if ((long long)r.body.size() > cap)
        throw UserError("The download is far bigger than expected, so it was stopped.");
    return r.body;
}

std::string Updater::download(const UpdateInfo& info,
                              const std::function<void(const std::string&)>& progress) {
    if (!info.available || info.exeUrl.empty() || info.sigUrl.empty())
        throw UserError("There is no update to download.");
    if (!okUrl(info.exeUrl) || !okUrl(info.sigUrl))
        throw UserError("The release points at a download address Vanguard does not trust.");
    if (progress)
        progress("Downloading...");
    std::string exe = bytes(info.exeUrl, maxBytes);
    std::string sig = bytes(info.sigUrl, 256);
    if (progress)
        progress("Checking the signature...");
    if (!license::verifyFile(exe, sig, publicKeyHex))
        throw UserError(
            "The update's signature is wrong - it was NOT installed (it may be fake or damaged).");
    std::string inside = findVersionMarker(exe);
    if (inside.empty() || compareVersions(inside, info.version) != 0)
        throw UserError("The update does not match the version that was announced, so it was not installed.");
    if (compareVersions(inside, version) <= 0)
        throw UserError("That update is not newer than what you have.");
    return exe;
}

void Updater::install(const std::string& exe, const std::string& exePath, const std::string& expectVersion) {
    if (exePath.empty() || !fileExists(exePath))
        throw UserError(
            "Vanguard can't find its own program file, so it can't update itself. Download the new version from " +
            releasePage() + ".");
    std::string inside = findVersionMarker(exe);
    if (inside.empty() || (!expectVersion.empty() && compareVersions(inside, expectVersion) != 0))
        throw UserError("The update does not match the version that was announced, so it was not installed.");
    if (compareVersions(inside, version) <= 0)
        throw UserError("That update is not newer than what you have.");
    std::string np = newPath(exePath), op = oldPath(exePath);
    removeFile(np);
    if (!writeFile(np, exe) || fileSize(np) != (long long)exe.size()) {
        removeFile(np);
        throw UserError(
            "Couldn't write the new program completely (disk full, or the folder isn't writable).");
    }
    auto rename = [&](const std::string& a, const std::string& b) {
        return renamer ? renamer(a, b) : renameFile(a, b);
    };
    removeFile(op);
    if (fileExists(op)) {
        removeFile(np);
        throw UserError(
            "The previous update's backup file is still in use. Close other Vanguard windows and try again.");
    }
    if (!rename(exePath, op)) {
        removeFile(np);
        throw UserError(
            "Windows won't let Vanguard replace itself here (the folder may be read-only). Move Vanguard.exe to your Desktop and try again.");
    }
    if (!rename(np, exePath)) {
        // put the old one back
        renameFile(op, exePath);
        removeFile(np);
        throw UserError("Installing failed and was undone: the new program couldn't be put in place.");
    }
}

void Updater::cleanup(const std::string& exePath) {
    if (exePath.empty())
        return;
    removeFile(newPath(exePath));
    // may still be locked right after a restart; the next start gets it
    removeFile(oldPath(exePath));
}

// namespace vg
}  // namespace vg
