#include "version.h"
#include <cstring>
#include <cstdint>

namespace vg {

const char* const kVersion = VG_VERSION;
// Kept as a plain array on purpose: the bytes appear once in the finished exe and nowhere else.
static const char kMarker[] = "VG-VER-MARK<" VG_VERSION ">";

const char* versionMarker() {
    return kMarker;
}

bool parseVersion(const std::string& text, int out[3]) {
    size_t i = 0;
    if (i < text.size() && (text[i] == 'v' || text[i] == 'V'))
        i++;
    int parts[3] = {0, 0, 0};
    for (int p = 0; p < 3; p++) {
        size_t start = i;
        long v = 0;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9' && i - start < 5) {
            v = v * 10 + (text[i] - '0');
            i++;
        }
        // no digits, or more than 5
        if (i == start || (i < text.size() && text[i] >= '0' && text[i] <= '9'))
            return false;
        parts[p] = (int)v;
        if (p < 2) {
            if (i >= text.size() || text[i] != '.')
                return false;
            i++;
        }
    }
    if (i != text.size())
        return false;
    for (int p = 0; p < 3; p++)
        out[p] = parts[p];
    return true;
}

int compareVersions(const std::string& a, const std::string& b) {
    int x[3], y[3];
    if (!parseVersion(a, x) || !parseVersion(b, y))
        return 0;
    for (int i = 0; i < 3; i++)
        if (x[i] != y[i])
            return x[i] < y[i] ? -1 : 1;
    return 0;
}

std::string findVersionMarker(const std::string& bytes) {
    // The text "VG-VER-MARK<" also sits in the program code that does this search; it is followed by a 0 byte
    // there, so only a real marker (digits, dots, ">") counts.
    static const char needle[] = {'V', 'G', '-', 'V', 'E', 'R', '-', 'M', 'A', 'R', 'K', '<'};
    const size_t nl = sizeof needle;
    std::string found;
    size_t pos = 0;
    while ((pos = bytes.find(std::string(needle, nl), pos)) != std::string::npos) {
        size_t s = pos + nl, e = s;
        while (e < bytes.size() && e - s < 16 && (bytes[e] == '.' || (bytes[e] >= '0' && bytes[e] <= '9')))
            e++;
        pos += nl;
        if (e >= bytes.size() || bytes[e] != '>')
            continue;
        std::string v = bytes.substr(s, e - s);
        int p[3];
        if (!parseVersion(v, p))
            continue;
        // two different versions: don't guess
        if (!found.empty() && found != v)
            return "";
        found = v;
    }
    return found;
}

// namespace vg
}  // namespace vg
