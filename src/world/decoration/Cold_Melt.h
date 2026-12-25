#pragma once
#include "world/blocks/Snow_Layers.h"
namespace Cold_Melt {
using B=Block_Types;
inline constexpr bool candidate(B b) noexcept{return b==B::Ice||b==Snow_Layers::block;}
// Same local artificial light threshold as snow guardian footprints.
// Skylight is deliberately excluded; ordinary snow blocks never melt.
inline constexpr std::optional<B> replacement(B b,uint8_t packed,bool nether) noexcept{
    if((packed&15u)<12u)return {};
    if(b==Snow_Layers::block)return B::Air;
    if(b==B::Ice)return nether?B::Air:B::Water;
    return {};
}
}
