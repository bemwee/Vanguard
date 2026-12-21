// util.h - small helpers shared by everything (strings, time, files, errors).
#pragma once
#include <atomic>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vg {

// ---- errors ---------------------------------------------------------------------------------------------------
/// A mistake the person can fix (bad input, missing permission...). The message is shown as-is.
struct UserError : std::runtime_error { using std::runtime_error::runtime_error; };
/// The operation was cancelled (Cancel button / quitting).
struct Cancelled : std::runtime_error { Cancelled() : std::runtime_error("cancelled") {} };

/// A cancel switch that can be read from any thread.
class Flag {
public:
    bool isSet() const { return on_.load(); }
    void set() { on_.store(true); }
    void clear() { on_.store(false); }
private:
    std::atomic<bool> on_{false};
};

// ---- strings --------------------------------------------------------------------------------------------------
std::string trim(const std::string& s);
std::string lower(std::string s);
std::string upper(std::string s);
bool startsWith(const std::string& s, const std::string& p);
bool endsWith(const std::string& s, const std::string& p);
bool contains(const std::string& s, const std::string& p);
bool containsCI(const std::string& s, const std::string& p);
std::vector<std::string> split(const std::string& s, char sep);
std::string join(const std::vector<std::string>& v, const std::string& sep);
std::string replaceAll(std::string s, const std::string& from, const std::string& to);
std::string fmt(const char* f, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;
/// shorten to at most n bytes without cutting a UTF-8 character; adds "..." when shortened
std::string clip(const std::string& s, size_t n);
/// keep only valid UTF-8 (bad bytes become '?')
std::string cleanUtf8(const std::string& s);
std::string commas(long long v);
bool allDigits(const std::string& s);

// ---- encodings ------------------------------------------------------------------------------------------------
std::string base64Encode(const std::string& bin);
bool base64Decode(const std::string& text, std::string& out);   // accepts standard alphabet, padding optional
std::string hexEncode(const std::string& bin);
bool hexDecode(const std::string& hex, std::string& out);
std::string urlEncode(const std::string& s);
std::string urlDecode(const std::string& s);
std::string formEncode(const std::vector<std::pair<std::string, std::string>>& kv);
std::string randomBytes(size_t n);
std::string randomHex(size_t nBytes);

// ---- time -----------------------------------------------------------------------------------------------------
double nowSec();                                   // seconds since 1970 (fractions)
long long nowMs();
void sleepMs(long long ms);
std::string stampNow();                            // 20260131_235959 (local)
std::string stampOf(double sec);
std::string hhmmss(double sec = -1);               // local clock text
std::string isoUtc(double sec = -1);               // 2026-01-31T23:59:59Z
/// Discord timestamps ("2024-05-06T07:08:09.123000+00:00") -> seconds since 1970, or 0 if unreadable
double parseIso(const std::string& s);
/// seconds since 1970 -> "3 min ago" / "2 d ago"
std::string agoText(double sec, double now = -1);
/// Discord ids carry their creation time. Returns seconds since 1970 (0 if not an id).
double snowflakeTime(const std::string& id);
/// "10m", "2h", "1d", "30s", "1w" or plain seconds -> seconds (0 if unreadable)
long long parseDuration(const std::string& s);
std::string durationText(long long seconds);

// ---- files ----------------------------------------------------------------------------------------------------
bool readFile(const std::string& path, std::string& out);
bool writeFile(const std::string& path, const std::string& data);          // plain overwrite
bool atomicWrite(const std::string& path, const std::string& data);       // temp file + rename (+ private permissions)
bool appendFile(const std::string& path, const std::string& data);
bool fileExists(const std::string& path);
bool makeDirs(const std::string& path);
bool removeFile(const std::string& path);
bool renameFile(const std::string& from, const std::string& to);
std::vector<std::string> listFiles(const std::string& dir);                  // file names (not paths), sorted
std::string pathJoin(const std::string& a, const std::string& b);
std::string baseName(const std::string& path);
std::string dirName(const std::string& path);
std::string envVar(const char* name);                                       // "" when unset
std::string safeName(const std::string& s);                                  // letters, digits, _ . - only
long long fileSize(const std::string& path);

// ---- csv ------------------------------------------------------------------------------------------------------
/// spreadsheets run text starting with = + - @ as a formula, so those get a leading apostrophe
std::string csvSafe(const std::string& v);
std::string csvLine(const std::vector<std::string>& cells);               // quoted as needed, ends with \r\n

}  // namespace vg
