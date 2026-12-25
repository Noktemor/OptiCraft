#pragma once
#include "world/fishing/Puffer_Fish.h"

namespace Fish_Food {
inline constexpr auto silverfin=static_cast<Block_Types>(1154);
inline constexpr auto roast_silverfin=static_cast<Block_Types>(1155);
inline constexpr auto copperfin=static_cast<Block_Types>(1156);
inline constexpr auto roast_copperfin=static_cast<Block_Types>(1157);
constexpr bool raw(Block_Types item){return item==Block_Types::Raw_Fish||item==silverfin||item==copperfin||item==Puffer_Fish::item;}
// Puffer fish remains a catch and player potion ingredient, not feline food.
constexpr bool feline_raw(Block_Types item){return raw(item)&&item!=Puffer_Fish::item;}
constexpr const char* label(Block_Types item){
    if(item==silverfin)return "fish.silverfin";
    if(item==roast_silverfin)return "fish.roast_silverfin";
    if(item==copperfin)return "fish.copperfin";
    if(item==roast_copperfin)return "fish.roast_copperfin";
    if(item==Puffer_Fish::item)return "fish.pufferfish";
    return nullptr;
}
}
