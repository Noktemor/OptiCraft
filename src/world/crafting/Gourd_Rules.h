#pragma once
#include "world/blocks/Block_Types.h"
#include <array>
#include <optional>

namespace Gourd_Rules {
using B=Block_Types;
constexpr float fruit_wait_seconds=35.f;
constexpr float retry_seconds=4.f;

constexpr bool fruit_soil(B soil) noexcept {
    return soil==B::Dirt||soil==B::Grass||soil==B::Farmland||
           soil==B::Farmland_Wet||soil==B::Wild_Farmland;
}
struct Neighbor {
    B above=B::Air,below=B::Air;
    bool loaded=false,player=false;
};
// Inspect all four neighbors before choosing: an unpublished boundary might
// conceal an existing fruit. The caller supplies a rotated candidate order.
constexpr std::optional<unsigned> select(const std::array<Neighbor,4>& cells,B fruit,unsigned start) noexcept {
    for(auto c:cells)if(!c.loaded||c.above==fruit)return {};
    for(unsigned i=0;i<4;++i){
        const auto j=(start+i)&3u;
        const auto c=cells[j];
        if(c.above==B::Air&&!c.player&&fruit_soil(c.below))return j;
    }
    return {};
}
}
