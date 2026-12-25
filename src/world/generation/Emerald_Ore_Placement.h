#pragma once
#include <cstdint>
#include "world/blocks/Block_Types.h"

// One independent candidate per aligned 8x8 world column; one cell only,
// never a vein or a replacement of another ore. The same address is used
// for single-block queries and the sparse final material pass.
namespace Emerald_Ore_Placement {
inline constexpr Block_Types ore=static_cast<Block_Types>(1337);
inline constexpr Block_Types block=static_cast<Block_Types>(1338);
inline constexpr int spacing=8, min_y=4, max_y=31;
inline constexpr int cell(int p) noexcept {return p/spacing-int(p<0&&p%spacing!=0);}
inline constexpr uint32_t mix(uint32_t x) noexcept {
    x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;return x^(x>>16);
}
struct Candidate {int x,y,z;};
inline constexpr Candidate candidate(uint32_t seed,int cx,int cz) noexcept {
    const uint32_t h=mix(seed^mix(uint32_t(cx)*0x9e3779b9u)^mix(uint32_t(cz)*0x85ebca6bu)^0x4d57c275u);
    return {cx*spacing+int(h&7u),min_y+int((h>>6)%28u),cz*spacing+int((h>>3)&7u)};
}
inline constexpr bool at(uint32_t seed,int x,int y,int z) noexcept {
    if(y<min_y||y>max_y)return false;
    const auto p=candidate(seed,cell(x),cell(z));return p.x==x&&p.y==y&&p.z==z;
}
inline constexpr bool host(Block_Types b) noexcept {
    return b==Block_Types::Stone||b==Block_Types::Deep_Stone;
}
}
