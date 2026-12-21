// winrules.h - the small decisions the Windows layer makes, written without any Windows code so they are
// tested on every build.
#pragma once
#include <string>

namespace vg {
namespace winrules {

/// only http:// and https:// addresses, no spaces or control characters
bool urlAllowed(const std::string& url);
/// folders and ordinary documents - never programs, scripts, shortcuts or installers
bool pathOpenAllowed(const std::string& path);
/// "*.json;*.csv" -> "Files (*.json;*.csv)\0*.json;*.csv\0All files\0*.*\0\0" (a double-NUL list for the
/// Windows file dialog)
std::wstring dialogFilter(const std::string& spec);

struct ParsedUrl {
    bool ok = false;
    // scheme lower case; path always starts with "/" and keeps ?query
    std::string scheme, host, path;
    int port = 0;

    bool secure() const { return scheme == "https" || scheme == "wss"; }

    // "https://host" or "https://host:8443"
    std::string origin() const;
};

/// http, https, ws and wss only
ParsedUrl parseUrl(const std::string& url);
/// the address a redirect points to (absolute, "//host/..", "/path", or relative); empty when it cannot be
/// worked out
std::string resolveLocation(const std::string& base, const std::string& location);
/// what a redirect does to the request: 301/302 turn POST into GET, 303 turns everything but HEAD into GET,
/// 307/308 keep it
std::string redirectMethod(int status, const std::string& method);
/// a header value cannot carry line breaks (that would let a value smuggle in another header)
std::string cleanHeaderValue(const std::string& v);

// namespace winrules
}  // namespace winrules

// namespace vg
}  // namespace vg
