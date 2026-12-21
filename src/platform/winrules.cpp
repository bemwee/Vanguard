#include "winrules.h"
#include <cctype>
#include <cstdlib>
#include "../core/util.h"

namespace vg {
namespace winrules {

static bool hasControl(const std::string& s) {
    for (unsigned char c : s)
        if (c < 0x20 || c == 0x7F)
            return true;
    return false;
}

bool urlAllowed(const std::string& url) {
    if (url.empty() || url.size() > 4000 || hasControl(url) || url.find(' ') != std::string::npos)
        return false;
    std::string l = lower(url.substr(0, 8));
    return l.rfind("http://", 0) == 0 || l.rfind("https://", 0) == 0;
}

bool pathOpenAllowed(const std::string& path) {
    if (path.empty() || path.size() > 1000 || hasControl(path))
        return false;
    // links go through openUrl
    if (urlAllowed(path))
        return false;
    std::string name = path;
    size_t slash = name.find_last_of("/\\");
    if (slash != std::string::npos)
        name = name.substr(slash + 1);
    // Windows ignores trailing dots and spaces
    while (!name.empty() && (name.back() == ' ' || name.back() == '.'))
        name.pop_back();
    size_t dot = name.find_last_of('.');
    // a folder (or a file without an extension)
    if (dot == std::string::npos)
        return true;
    std::string ext = lower(name.substr(dot));
    static const char* const bad[] = {
        ".exe", ".com", ".bat", ".cmd",    ".scr",  ".pif",  ".msi",         ".msp", ".ps1", ".psm1", ".vbs",
        ".vbe", ".js",  ".jse", ".wsf",    ".wsh",  ".lnk",  ".url",         ".cpl", ".hta", ".jar",  ".reg",
        ".dll", ".sys", ".inf", ".gadget", ".appx", ".msix", ".application", ".msc", ".sct"};
    for (const char* b : bad)
        if (ext == b)
            return false;
    return true;
}

std::wstring dialogFilter(const std::string& spec) {
    std::wstring pat;
    for (unsigned char c : spec)
        if (c > 32 && c < 127 && c != '|')
            pat.push_back((wchar_t)c);
    if (pat.empty())
        pat = L"*.*";
    std::wstring out = L"Files (" + pat + L")";
    out.push_back(L'\0');
    out += pat;
    out.push_back(L'\0');
    out += L"All files";
    out.push_back(L'\0');
    out += L"*.*";
    out.push_back(L'\0');
    out.push_back(L'\0');
    return out;
}

std::string ParsedUrl::origin() const {
    int def = secure() ? 443 : 80;
    return std::string(secure() ? "https://" : "http://") +
           (host.find(':') != std::string::npos ? "[" + host + "]" : host) +
           (port != def ? ":" + std::to_string(port) : "");
}

ParsedUrl parseUrl(const std::string& url) {
    ParsedUrl u;
    if (url.size() > 8000 || hasControl(url))
        return u;
    size_t p = url.find("://");
    if (p == std::string::npos)
        return u;
    u.scheme = lower(url.substr(0, p));
    if (u.scheme != "http" && u.scheme != "https" && u.scheme != "ws" && u.scheme != "wss")
        return u;
    std::string rest = url.substr(p + 3);
    size_t hash = rest.find('#');
    if (hash != std::string::npos)
        rest = rest.substr(0, hash);
    size_t end = rest.find_first_of("/?");
    std::string auth = end == std::string::npos ? rest : rest.substr(0, end);
    std::string path = end == std::string::npos ? "/" : rest.substr(end);
    if (path[0] == '?')
        path = "/" + path;
    size_t at = auth.rfind('@');
    // user:password@ is never used
    if (at != std::string::npos)
        auth = auth.substr(at + 1);
    std::string host = auth, portText;
    // [::1]:8080
    if (!auth.empty() && auth[0] == '[') {
        size_t close = auth.find(']');
        if (close == std::string::npos)
            return u;
        host = auth.substr(1, close - 1);
        if (close + 1 < auth.size()) {
            if (auth[close + 1] != ':')
                return u;
            portText = auth.substr(close + 2);
        }
    } else {
        size_t colon = auth.rfind(':');
        if (colon != std::string::npos) {
            host = auth.substr(0, colon);
            portText = auth.substr(colon + 1);
        }
    }
    if (host.empty() || host.find(' ') != std::string::npos)
        return u;
    int port = u.scheme == "https" || u.scheme == "wss" ? 443 : 80;
    if (!portText.empty()) {
        for (char c : portText)
            if (!std::isdigit((unsigned char)c))
                return u;
        if (portText.size() > 5)
            return u;
        port = std::atoi(portText.c_str());
        if (port < 1 || port > 65535)
            return u;
    }
    u.host = host;
    u.port = port;
    u.path = path;
    u.ok = true;
    return u;
}

std::string resolveLocation(const std::string& base, const std::string& location) {
    std::string loc = trim(location);
    if (loc.empty() || hasControl(loc))
        return "";
    ParsedUrl b = parseUrl(base);
    if (!b.ok)
        return "";
    if (loc.find("://") != std::string::npos) {
        return parseUrl(loc).ok ? loc : "";
    }
    if (loc.rfind("//", 0) == 0)
        return std::string(b.secure() ? "https:" : "http:") + loc;
    if (loc[0] == '/')
        return b.origin() + loc;
    if (loc[0] == '?') {
        std::string path = b.path;
        size_t q = path.find('?');
        if (q != std::string::npos)
            path = path.substr(0, q);
        return b.origin() + path + loc;
    }
    std::string dir = b.path;
    size_t q = dir.find('?');
    if (q != std::string::npos)
        dir = dir.substr(0, q);
    size_t slash = dir.rfind('/');
    dir = dir.substr(0, slash + 1);
    return b.origin() + dir + loc;
}

std::string redirectMethod(int status, const std::string& method) {
    std::string m = method.empty() ? "GET" : method;
    for (char& c : m)
        c = (char)std::toupper((unsigned char)c);
    if (status == 303)
        return m == "HEAD" ? m : "GET";
    if ((status == 301 || status == 302) && m == "POST")
        return "GET";
    return m;
}

std::string cleanHeaderValue(const std::string& v) {
    std::string o;
    o.reserve(v.size());
    for (unsigned char c : v)
        if (c != '\r' && c != '\n' && c != 0)
            o.push_back((char)c);
    return trim(o);
}

// namespace winrules
}  // namespace winrules

// namespace vg
}  // namespace vg
