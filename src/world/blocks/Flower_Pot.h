#pragma once
#include "world/blocks/Block_Types.h"
#include <array>
#include <cstdint>

namespace Flower_Pot {
using B=Block_Types;
inline constexpr auto block=static_cast<B>(424);
// Stable persisted indices. Existing entries must not move.
// tools/sync_flower_pot_catalog.py syncs both GPU lookup tables from these IDs.
inline constexpr std::array<uint16_t,34> plant_ids{
    9,440,445,446,441,442,443,128,129,124,130,131,132,30,
    33,1087,1089,198,199,192,191,31,200,444,
    209,210,211,212,213,214,215,216,220,224
};
inline constexpr auto plants=[]{
    std::array<B,plant_ids.size()> out{};
    for(size_t i=0;i<out.size();++i)out[i]=static_cast<B>(plant_ids[i]);
    return out;
}();
static_assert(plants[0]==B::Rose&&plants[13]==B::Fern&&plants[20]==B::Cactus);
inline constexpr uint8_t encode(B type) {
    for(size_t i=0;i<plants.size();++i)if(plants[i]==type)return uint8_t(i+1);
    return 0;
}
inline constexpr B decode(uint8_t meta) {
    return meta>=1&&meta<=plants.size()?plants[meta-1]:B::Air;
}
}
