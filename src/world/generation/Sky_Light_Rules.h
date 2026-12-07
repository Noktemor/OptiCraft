#pragma once
#include <cstdint>

namespace Sky_Light_Rules {
// Full sky travels vertically down without decay. All indirect paths lose
// one level per step; an opaque destination terminates propagation.
constexpr uint8_t propagate(uint8_t source, bool downward, bool transparent) noexcept {
    if (!transparent || source == 0) return 0;
    return downward && source == 15 ? 15 : static_cast<uint8_t>(source - 1);
}
}
