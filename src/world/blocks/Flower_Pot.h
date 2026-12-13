#pragma once
#include "world/blocks/Block_Types.h"
#include <array>
#include <cstdint>

namespace Flower_Pot {
using B=Block_Types;
inline constexpr auto block=static_cast<B>(424);
// Stable persisted indices. Keep both GPU lookup tables in the same order.
inline constexpr std::array plants={B::Rose,B::Cornflower,B::Oxeye_Daisy,B::Azure_Bluet,
    B::Orange_Tulip,B::Pink_Tulip,B::White_Tulip,B::Oak_Sapling,B::Birch_Sapling,
    B::Spruce_Sapling,B::Jungle_Sapling,B::Acacia_Sapling,B::Slimewood_Sapling,B::Fern};
inline constexpr uint8_t encode(B type) {
    for(size_t i=0;i<plants.size();++i)if(plants[i]==type)return uint8_t(i+1);
    return 0;
}
inline constexpr B decode(uint8_t meta) {
    return meta>=1&&meta<=plants.size()?plants[meta-1]:B::Air;
}
}
