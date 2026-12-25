#pragma once
#include <cstdint>
#include <algorithm>
#include "world/blocks/Block_Types.h"

namespace Anvil_Wear {
inline constexpr unsigned chance_percent = 12;
constexpr bool is_anvil(Block_Types block) noexcept {
    using B=Block_Types;
    return block==B::Anvil||block==B::Chipped_Anvil||block==B::Damaged_Anvil;
}
constexpr Block_Types advanced(Block_Types block) noexcept {
    using B=Block_Types;
    switch(block){
        case B::Anvil: return B::Chipped_Anvil;
        case B::Chipped_Anvil: return B::Damaged_Anvil;
        case B::Damaged_Anvil: return B::Air;
        default: return block;
    }
}
constexpr bool wears(unsigned roll) noexcept { return roll<chance_percent; }
// Falling damage is based on the travelled whole blocks, not queue length.
constexpr int impact_damage(unsigned distance) noexcept {
    return distance>1?int(std::min(distance-1u,20u)*2u):0;
}
constexpr unsigned fall_wear_chance(unsigned distance) noexcept {
    return distance?5u*(std::min(distance,19u)+1u):0u;
}
constexpr bool wears_on_landing(unsigned distance,unsigned roll) noexcept {
    return roll<fall_wear_chance(distance);
}
constexpr int helmet_damage(int raw) noexcept {return (raw*3+3)/4;}

}
