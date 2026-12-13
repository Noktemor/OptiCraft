#pragma once
#include <cstdint>

namespace Chest_Visual {
// Bits 0..1 keep the original placement orientation. Pair appearance is a
// derived cache of a reciprocal block-entity link, never the inventory owner.
constexpr uint8_t second_bit = 0x40, joined_bit = 0x80;
constexpr bool joined(uint8_t meta) { return (meta & joined_bit) != 0; }
constexpr unsigned half(uint8_t meta) { return (meta & second_bit) != 0; }
constexpr unsigned facing(uint8_t meta) { return (joined(meta) ? meta >> 4 : meta) & 3u; }
constexpr uint8_t single(uint8_t meta) { return meta & 3u; }
constexpr bool along_x(unsigned front) { return (front & 1u) == 0; }

constexpr uint8_t pair(uint8_t own, unsigned preferred, bool x_axis, bool second) {
    // The front must be perpendicular to the join. The first half chooses
    // the facing for both halves; when it faces the seam, turn 90 degrees.
    if (along_x(preferred) != x_axis) preferred = (preferred+1u)&3u;
    return uint8_t(single(own) | joined_bit | (second ? second_bit : 0u) | (preferred << 4u));
}
}
