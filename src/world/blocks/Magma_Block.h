#pragma once
#include "world/blocks/Block_Types.h"
#include <algorithm>

namespace Magma_Block {
inline constexpr auto cream=static_cast<Block_Types>(1339);
inline constexpr auto block=static_cast<Block_Types>(1340);
template<class Roll> int cream_count(Roll&& roll,int looting){
    return std::max(0,roll(0,3+std::clamp(looting,0,3))-2);
}
}
