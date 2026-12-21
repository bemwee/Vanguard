#include "net.h"
#include "util.h"

namespace vg {
std::string HttpResponse::header(const std::string& n) const {
    for (const auto& h : headers)
        if (lower(h.first) == n)
            return h.second;
    return std::string();
}

// namespace vg
}  // namespace vg
