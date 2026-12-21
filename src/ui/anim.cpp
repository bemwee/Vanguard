#include "anim.h"

namespace vg {
AnimStore& Anim() {
    static AnimStore s;
    return s;
}

// namespace vg
}  // namespace vg
