// streamer.h - Streamer Mode: checks links and turns them into Discord cards. Vanguard never opens the links
// itself; only Discord loads the pictures.
#pragma once
#include <string>
#include "json.h"

namespace vg {
namespace streamer {

struct Site {
    // "Twitch"; empty when it isn't a known one
    std::string name;
    long long colour;
};

/// "twitch.tv/me" -> "https://twitch.tv/me"; "" when it isn't a usable web address
std::string cleanUrl(const std::string& typed);
std::string hostOf(const std::string& url);
Site siteOf(const std::string& url);
/// the stream's own picture (Twitch channels, YouTube videos), or ""
std::string picture(const std::string& url);
/// "automatic" follows the site
long long colourOf(const std::string& name, const std::string& url);
/// "1h 20m"
std::string lasted(double seconds);

// Discord messages
Json livePost(const Json& cfg, const std::string& title, const std::string& game, const std::string& roleId);
Json endedPost(const Json& cfg, const Json& live, double now);
Json linksPost(const Json& cfg);
Json linkPost(const std::string& url, const std::string& title, const std::string& text);

}  // namespace streamer
}  // namespace vg
