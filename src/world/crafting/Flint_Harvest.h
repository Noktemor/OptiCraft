#pragma once
#include "world/blocks/Block_Types.h"
#include <algorithm>
namespace Flint_Harvest {
using B=Block_Types;
inline constexpr B item=B(1300);
inline constexpr unsigned denominator(int fortune) noexcept{
    constexpr unsigned d[]{10,7,4,1};
    return d[std::clamp(fortune,0,3)];
}
template<class Roll>
B drop(int fortune,Roll&& roll){
    const auto n=denominator(fortune);
    return n==1||roll(0u,n-1u)==0u?item:B::Gravel;
}
}
