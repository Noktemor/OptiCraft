#pragma once
#include "world/blocks/Block_Types.h"

namespace Fish_Food {
inline constexpr auto silverfin=static_cast<Block_Types>(1154);
inline constexpr auto roast_silverfin=static_cast<Block_Types>(1155);
inline constexpr auto copperfin=static_cast<Block_Types>(1156);
inline constexpr auto roast_copperfin=static_cast<Block_Types>(1157);
constexpr bool raw(Block_Types item){return item==Block_Types::Raw_Fish||item==silverfin||item==copperfin;}
constexpr const char* label(Block_Types item){
    if(item==silverfin)return "fish.silverfin";
    if(item==roast_silverfin)return "fish.roast_silverfin";
    if(item==copperfin)return "fish.copperfin";
    if(item==roast_copperfin)return "fish.roast_copperfin";
    return nullptr;
}
}
