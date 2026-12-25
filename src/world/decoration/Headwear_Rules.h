#pragma once
#include "world/blocks/Trophy_Head.h"

namespace Headwear_Rules {
// Cosmetic blocks can be carried and placed normally. Only player/stand
// head slots admit the trophies; do not give a decorative skull armor stats
// or route it through the mob's metallic armor renderer.
inline constexpr bool cosmetic(Block_Types type) noexcept {
    return type==Block_Types::Carved_Pumpkin||Trophy_Head::is_head(type);
}
inline Armor_Slot wearable_slot(Block_Types type) {
    return cosmetic(type)?Armor_Slot::Head:get_block_props(type).armor_slot;
}
}
