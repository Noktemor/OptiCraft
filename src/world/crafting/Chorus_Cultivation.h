#pragma once
#include <cstdint>

// Meta is zero for existing wild stems; these two values are exclusive to
// player cultivation. No new block IDs or state changes to old groves.
namespace Chorus_Cultivation {
inline constexpr uint8_t root=32;
inline constexpr uint8_t crown=64;
inline constexpr float grow_seconds=50.f;
}
