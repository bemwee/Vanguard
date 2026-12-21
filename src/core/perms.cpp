#include "perms.h"
#include <cstdlib>

namespace vg {
uint64_t permBits(const Json& v) {
    if (v.isNumber())
        return v.asInt() < 0 ? 0 : (uint64_t)v.asInt();
    if (!v.isStr())
        return 0;
    const std::string& s = v.asStr();
    if (s.empty() || s.size() > 20)
        return 0;
    for (char c : s)
        if (c < '0' || c > '9')
            return 0;
    return std::strtoull(s.c_str(), nullptr, 10);
}

// namespace vg
}  // namespace vg
