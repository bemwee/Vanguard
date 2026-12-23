#include "util.h"
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <random>
#include <thread>

#ifdef _WIN32
#include <io.h>
// (windows.h brings macros along that break ordinary names)
extern "C" __declspec(dllimport) unsigned __stdcall timeBeginPeriod(unsigned ms);
extern "C" __declspec(dllimport) unsigned __stdcall timeEndPeriod(unsigned ms);
#pragma comment(lib, "winmm.lib")
#else
#include <sys/stat.h>
#endif

namespace fs = std::filesystem;

namespace vg {

// Strings
std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ')
        a++;
    while (b > a && (unsigned char)s[b - 1] <= ' ')
        b--;
    return s.substr(a, b - a);
}

std::string lower(std::string s) {
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z')
            c = (char)(c + 32);
    return s;
}

std::string upper(std::string s) {
    for (auto& c : s)
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 32);
    return s;
}

bool startsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

bool endsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}

bool contains(const std::string& s, const std::string& p) {
    return s.find(p) != std::string::npos;
}

bool containsCI(const std::string& s, const std::string& p) {
    return lower(s).find(lower(p)) != std::string::npos;
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t a = 0;
    for (;;) {
        size_t b = s.find(sep, a);
        if (b == std::string::npos) {
            out.push_back(s.substr(a));
            break;
        }
        out.push_back(s.substr(a, b - a));
        a = b + 1;
    }
    return out;
}

std::string join(const std::vector<std::string>& v, const std::string& sep) {
    std::string o;
    for (size_t i = 0; i < v.size(); i++) {
        if (i)
            o += sep;
        o += v[i];
    }
    return o;
}

std::string replaceAll(std::string s, const std::string& from, const std::string& to) {
    if (from.empty())
        return s;
    size_t p = 0;
    while ((p = s.find(from, p)) != std::string::npos) {
        s.replace(p, from.size(), to);
        p += to.size();
    }
    return s;
}

std::string fmt(const char* f, ...) {
    va_list a;
    va_start(a, f);
    va_list b;
    va_copy(b, a);
    int n = std::vsnprintf(nullptr, 0, f, a);
    va_end(a);
    std::string s;
    if (n > 0) {
        s.resize((size_t)n + 1);
        std::vsnprintf(&s[0], s.size(), f, b);
        s.resize((size_t)n);
    }
    va_end(b);
    return s;
}

// largest cut <= n that does not split a character
static size_t utf8Cut(const std::string& s, size_t n) {
    if (n >= s.size())
        return s.size();
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80)
        n--;
    return n;
}

std::string clip(const std::string& s, size_t n) {
    if (s.size() <= n)
        return s;
    if (n <= 3)
        return s.substr(0, utf8Cut(s, n));
    return s.substr(0, utf8Cut(s, n - 3)) + "...";
}

std::string cleanUtf8(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i];
        size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        bool ok = n && i + n <= s.size();
        for (size_t k = 1; ok && k < n; k++)
            if (((unsigned char)s[i + k] & 0xC0) != 0x80)
                ok = false;
        if (ok && n == 2 && c < 0xC2)
            ok = false;
        if (ok) {
            o.append(s, i, n);
            i += n;
        } else {
            o += '?';
            i++;
        }
    }
    return o;
}

std::string commas(long long v) {
    std::string d = std::to_string(v < 0 ? -v : v), o;
    for (size_t i = 0; i < d.size(); i++) {
        if (i && (d.size() - i) % 3 == 0)
            o += ',';
        o += d[i];
    }
    return v < 0 ? "-" + o : o;
}

bool allDigits(const std::string& s) {
    return !s.empty() &&
           std::all_of(s.begin(), s.end(), [](unsigned char c) { return c >= '0' && c <= '9'; });
}

// Encodings
static const char* B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string base64Encode(const std::string& in) {
    std::string o;
    o.reserve((in.size() + 2) / 3 * 4);
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        unsigned v =
            ((unsigned char)in[i] << 16) | ((unsigned char)in[i + 1] << 8) | (unsigned char)in[i + 2];
        o += B64[v >> 18];
        o += B64[(v >> 12) & 63];
        o += B64[(v >> 6) & 63];
        o += B64[v & 63];
    }
    if (i + 1 == in.size()) {
        unsigned v = (unsigned char)in[i] << 16;
        o += B64[v >> 18];
        o += B64[(v >> 12) & 63];
        o += "==";
    } else if (i + 2 == in.size()) {
        unsigned v = ((unsigned char)in[i] << 16) | ((unsigned char)in[i + 1] << 8);
        o += B64[v >> 18];
        o += B64[(v >> 12) & 63];
        o += B64[(v >> 6) & 63];
        o += '=';
    }
    return o;
}

bool base64Decode(const std::string& t, std::string& out) {
    out.clear();
    unsigned v = 0;
    int bits = 0;
    for (unsigned char c : t) {
        int d;
        if (c >= 'A' && c <= 'Z')
            d = c - 'A';
        else if (c >= 'a' && c <= 'z')
            d = c - 'a' + 26;
        else if (c >= '0' && c <= '9')
            d = c - '0' + 52;
        else if (c == '+' || c == '-')
            d = 62;
        else if (c == '/' || c == '_')
            d = 63;
        else if (c == '=' || c == '\r' || c == '\n' || c == ' ')
            continue;
        else {
            out.clear();
            return false;
        }
        v = (v << 6) | (unsigned)d;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += (char)((v >> bits) & 0xFF);
        }
    }
    return true;
}

std::string hexEncode(const std::string& b) {
    static const char* H = "0123456789abcdef";
    std::string o;
    for (unsigned char c : b) {
        o += H[c >> 4];
        o += H[c & 15];
    }
    return o;
}

bool hexDecode(const std::string& h, std::string& out) {
    out.clear();
    if (h.size() % 2)
        return false;
    auto d = [](char c) -> int {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < h.size(); i += 2) {
        int a = d(h[i]), b = d(h[i + 1]);
        if (a < 0 || b < 0) {
            out.clear();
            return false;
        }
        out += (char)(a * 16 + b);
    }
    return true;
}

std::string urlEncode(const std::string& s) {
    static const char* H = "0123456789ABCDEF";
    std::string o;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
            c == '_' || c == '.' || c == '~')
            o += (char)c;
        else {
            o += '%';
            o += H[c >> 4];
            o += H[c & 15];
        }
    }
    return o;
}

std::string urlDecode(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '+')
            o += ' ';
        else if (s[i] == '%' && i + 2 < s.size()) {
            std::string b;
            if (hexDecode(s.substr(i + 1, 2), b)) {
                o += b;
                i += 2;
            } else
                o += '%';
        } else
            o += s[i];
    }
    return o;
}

std::string formEncode(const std::vector<std::pair<std::string, std::string>>& kv) {
    std::string o;
    for (auto& p : kv) {
        if (!o.empty())
            o += '&';
        o += urlEncode(p.first) + "=" + urlEncode(p.second);
    }
    return o;
}

std::string randomBytes(size_t n) {
    std::random_device rd;
    std::string o;
    for (size_t i = 0; i < n; i++)
        o += (char)(rd() & 0xFF);
    return o;
}

std::string randomHex(size_t n) {
    return hexEncode(randomBytes(n));
}

// Time
double httpDate(const std::string& s) {
    char mon[4] = {0};
    int d = 0, y = 0, h = 0, m = 0, sec = 0;
    if (std::sscanf(s.c_str(), "%*3c, %d %3s %d %d:%d:%d GMT", &d, mon, &y, &h, &m, &sec) != 6)
        return 0;
    static const std::string names = "JanFebMarAprMayJunJulAugSepOctNovDec";
    size_t at = names.find(mon);
    if (std::strlen(mon) != 3 || at == std::string::npos || at % 3 || y < 1970 || y > 9999 || d < 1 || d > 31)
        return 0;
    // days since 1970, counting years from March so that a leap day comes last
    int mo = (int)(at / 3) + 1;
    long long yy = mo <= 2 ? y - 1 : y;
    long long days =
        365 * yy + yy / 4 - yy / 100 + yy / 400 + (153 * (mo > 2 ? mo - 3 : mo + 9) + 2) / 5 + d - 1 - 719468;
    return (double)(days * 86400 + h * 3600 + m * 60 + sec);
}

double nowSec() {
    using namespace std::chrono;
    return duration_cast<duration<double>>(system_clock::now().time_since_epoch()).count();
}

long long nowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

void sleepMs(long long ms) {
    if (ms > 0)
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

ExactSleep::ExactSleep() {
#ifdef _WIN32
    timeBeginPeriod(1);
#endif
}

ExactSleep::~ExactSleep() {
#ifdef _WIN32
    timeEndPeriod(1);
#endif
}

static std::tm localTm(double sec) {
    std::time_t t = (std::time_t)sec;
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm;
}

static std::tm utcTm(double sec) {
    std::time_t t = (std::time_t)sec;
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    return tm;
}

std::string stampOf(double sec) {
    std::tm tm = localTm(sec);
    return fmt("%04d%02d%02d_%02d%02d%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
               tm.tm_min, tm.tm_sec);
}

std::string stampNow() {
    return stampOf(nowSec());
}

std::string hhmmss(double sec) {
    if (sec < 0)
        sec = nowSec();
    std::tm tm = localTm(sec);
    return fmt("%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
}

std::string isoUtc(double sec) {
    if (sec < 0)
        sec = nowSec();
    std::tm tm = utcTm(sec);
    return fmt("%04d-%02d-%02dT%02d:%02d:%02dZ", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
               tm.tm_min, tm.tm_sec);
}

// days since 1970-01-01 (Howard Hinnant)
static long long daysFromCivil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? (unsigned)-3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}

double parseIso(const std::string& s) {
    int Y, M, D, h = 0, m = 0;
    double sec = 0;
    size_t i = 0;
    if (s.size() < 10 || std::sscanf(s.c_str(), "%4d-%2d-%2d", &Y, &M, &D) != 3)
        return 0;
    if (M < 1 || M > 12 || D < 1 || D > 31)
        return 0;
    i = 10;
    if (i < s.size() && (s[i] == 'T' || s[i] == ' ')) {
        if (std::sscanf(s.c_str() + i + 1, "%2d:%2d:%lf", &h, &m, &sec) < 2)
            return 0;
        i += 1;
        while (i < s.size() && (s[i] != '+' && s[i] != 'Z' && !(s[i] == '-' && i > 10)))
            i++;
    }
    double off = 0;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) {
        int oh = 0, om = 0;
        if (std::sscanf(s.c_str() + i + 1, "%2d:%2d", &oh, &om) >= 1)
            off = (oh * 3600 + om * 60) * (s[i] == '+' ? 1 : -1);
    }
    return (double)daysFromCivil(Y, (unsigned)M, (unsigned)D) * 86400.0 + h * 3600 + m * 60 + sec - off;
}

std::string agoText(double sec, double now) {
    if (now < 0)
        now = nowSec();
    long long d = (long long)(now - sec);
    if (sec <= 0)
        return "never";
    if (d < 0)
        d = 0;
    if (d < 45)
        return "just now";
    if (d < 3600)
        return fmt("%lld min ago", std::max(1LL, d / 60));
    if (d < 86400)
        return fmt("%lld h ago", d / 3600);
    if (d < 86400 * 60)
        return fmt("%lld d ago", d / 86400);
    return fmt("%lld mo ago", d / (86400 * 30));
}

double snowflakeTime(const std::string& id) {
    if (!allDigits(id) || id.size() > 20)
        return 0;
    unsigned long long v = std::strtoull(id.c_str(), nullptr, 10);
    return (double)((v >> 22) + 1420070400000ULL) / 1000.0;
}

long long parseDuration(const std::string& in) {
    std::string s = lower(trim(in));
    if (s.empty())
        return 0;
    long long total = 0, cur = 0;
    bool have = false;
    for (char c : s) {
        if (c >= '0' && c <= '9') {
            cur = cur * 10 + (c - '0');
            have = true;
            if (cur > 1000000000LL)
                return 0;
        } else if (c == ' ')
            continue;
        else {
            long long mul = c == 's'   ? 1
                            : c == 'm' ? 60
                            : c == 'h' ? 3600
                            : c == 'd' ? 86400
                            : c == 'w' ? 604800
                                       : 0;
            if (!mul || !have)
                return 0;
            total += cur * mul;
            cur = 0;
            have = false;
        }
    }
    if (have)
        total += cur;
    return total;
}

std::string durationText(long long s) {
    if (s <= 0)
        return "0s";
    std::string o;
    auto part = [&](long long unit, const char* u) {
        if (s >= unit) {
            o += std::to_string(s / unit) + u;
            s %= unit;
            if (!o.empty() && s)
                o += " ";
        }
    };
    part(604800, "w");
    part(86400, "d");
    part(3600, "h");
    part(60, "m");
    part(1, "s");
    return trim(o);
}

// Files
static fs::path P(const std::string& s) {
    return fs::u8path(s);
}

static std::string S(const fs::path& p) {
    return p.u8string();
}

bool readFile(const std::string& path, std::string& out) {
    std::ifstream f(P(path), std::ios::binary);
    if (!f)
        return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool writeFile(const std::string& path, const std::string& data) {
    std::ofstream f(P(path), std::ios::binary | std::ios::trunc);
    if (!f)
        return false;
    f.write(data.data(), (std::streamsize)data.size());
    return (bool)f;
}

bool appendFile(const std::string& path, const std::string& data) {
    std::ofstream f(P(path), std::ios::binary | std::ios::app);
    if (!f)
        return false;
    f.write(data.data(), (std::streamsize)data.size());
    return (bool)f;
}

bool atomicWrite(const std::string& path, const std::string& data) {
    std::error_code ec;
    fs::path p = P(path);
    if (p.has_parent_path())
        fs::create_directories(p.parent_path(), ec);
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f)
            return false;
        f.write(data.data(), (std::streamsize)data.size());
        f.flush();
        if (!f) {
            f.close();
            fs::remove(tmp, ec);
            return false;
        }
    }
#ifndef _WIN32
    ::chmod(tmp.c_str(), 0600);
#endif
    // replaces an existing file on both POSIX and Windows (std::filesystem uses MoveFileEx there)
    fs::rename(tmp, p, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

bool fileExists(const std::string& path) {
    std::error_code ec;
    return fs::exists(P(path), ec);
}

bool makeDirs(const std::string& path) {
    std::error_code ec;
    fs::create_directories(P(path), ec);
    return !ec && fs::is_directory(P(path), ec);
}

bool removeFile(const std::string& path) {
    std::error_code ec;
    return fs::remove(P(path), ec);
}

bool renameFile(const std::string& a, const std::string& b) {
    std::error_code ec;
    fs::rename(P(a), P(b), ec);
    return !ec;
}

std::vector<std::string> listFiles(const std::string& dir) {
    std::vector<std::string> out;
    std::error_code ec;
    for (fs::directory_iterator it(P(dir), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_regular_file(e2))
            out.push_back(S(it->path().filename()));
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<std::string> findFiles(const std::string& dir, const std::vector<std::string>& endings,
                                   size_t max) {
    std::vector<std::string> out;
    std::error_code ec;
    fs::recursive_directory_iterator it(P(dir), fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end && out.size() < max; it.increment(ec)) {
        std::error_code e2;
        if (!it->is_regular_file(e2))
            continue;
        std::string path = S(it->path()), low = lower(path);
        for (const std::string& x : endings)
            if (endsWith(low, x)) {
                out.push_back(path);
                break;
            }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string pathJoin(const std::string& a, const std::string& b) {
    if (a.empty())
        return b;
    return S(P(a) / P(b));
}

std::string baseName(const std::string& p) {
    return S(P(p).filename());
}

std::string dirName(const std::string& p) {
    return S(P(p).parent_path());
}
#ifdef _WIN32
// src/platform/win_env.cpp: always UTF-8, whatever the PC's language settings
std::string envVarWin(const char* name);

std::string envVar(const char* n) {
    return envVarWin(n);
}
#else
std::string envVar(const char* n) {
    const char* v = std::getenv(n);
    return v ? v : "";
}
#endif
std::string safeName(const std::string& s) {
    std::string o;
    for (unsigned char c : s)
        o += ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ||
              c == '.' || c == '-')
                 ? (char)c
                 : '_';
    // collapse runs of '_'
    std::string r;
    for (char c : o) {
        if (c == '_' && !r.empty() && r.back() == '_')
            continue;
        r += c;
    }
    if (r.size() > 60)
        r.resize(60);
    return r.empty() ? "x" : r;
}

long long fileSize(const std::string& path) {
    std::error_code ec;
    auto n = fs::file_size(P(path), ec);
    return ec ? -1 : (long long)n;
}

// Csv
std::string csvSafe(const std::string& v) {
    if (!v.empty() &&
        (v[0] == '=' || v[0] == '+' || v[0] == '-' || v[0] == '@' || v[0] == '\t' || v[0] == '\r'))
        return "'" + v;
    return v;
}

std::string csvLine(const std::vector<std::string>& cells) {
    std::string o;
    for (size_t i = 0; i < cells.size(); i++) {
        if (i)
            o += ',';
        const std::string& c = cells[i];
        if (c.find_first_of("\",\r\n") != std::string::npos)
            o += "\"" + replaceAll(c, "\"", "\"\"") + "\"";
        else
            o += c;
    }
    return o + "\r\n";
}

}  // namespace vg
