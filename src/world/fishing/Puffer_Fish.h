#pragma once
#include "world/blocks/Block_Types.h"
namespace Puffer_Fish {
inline constexpr auto item=static_cast<Block_Types>(1345);
inline constexpr float poison_seconds=60.f,hunger_seconds=15.f;
inline constexpr int poison_amp=3,hunger_amp=2;
constexpr bool ocean_variant(unsigned roll)noexcept{
    const auto bucket=roll%20u;
    return bucket==5u||bucket==6u||bucket==15u;
}
}
