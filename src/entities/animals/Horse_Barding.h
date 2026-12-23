#pragma once
#include "world/blocks/Block_Types.h"

namespace Horse_Barding {
inline constexpr auto iron=static_cast<Block_Types>(1234);
inline constexpr auto gilded=static_cast<Block_Types>(1235);
inline constexpr auto diamond=static_cast<Block_Types>(1236);
inline constexpr bool is(Block_Types block) noexcept {
    return block==iron||block==gilded||block==diamond;
}
inline constexpr float damage_after(float incoming,Block_Types block) noexcept {
    return incoming*(block==iron?.80f:block==gilded?.72f:block==diamond?.56f:1.f);
}
}
