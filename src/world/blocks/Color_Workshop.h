#pragma once
#include "world/blocks/Block_Types.h"
namespace Color_Workshop {
inline constexpr Block_ID powder_first=720, concrete_first=736;
inline constexpr unsigned colors=16;
constexpr bool powder(Block_Types block) {
    const auto id=static_cast<Block_ID>(block);
    return id>=powder_first&&id<powder_first+colors;
}
constexpr Block_Types hardened(Block_Types block) {
    if(!powder(block))return block;
    return static_cast<Block_Types>(concrete_first+static_cast<Block_ID>(block)-powder_first);
}
}
