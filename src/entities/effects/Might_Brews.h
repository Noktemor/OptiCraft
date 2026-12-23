#pragma once
#include "world/blocks/Block_Types.h"
#include <array>

namespace Might_Brews {
using B=Block_Types;
inline constexpr std::array drinks{B::Might_Draught,B::Might_Draught_II,B::Might_Draught_Extended};
inline constexpr std::array splashes{B::Might_Splash,B::Might_Splash_II,B::Might_Splash_Extended};
inline constexpr std::array lingering{B::Might_Lingering,B::Might_Lingering_II,B::Might_Lingering_Extended};
inline constexpr std::array arrows{B::Might_Arrow,B::Might_Arrow_II,B::Might_Arrow_Extended};
inline constexpr std::array durations{180.f,90.f,480.f};
inline constexpr std::array amplifiers{0,1,0};
inline constexpr int index(const std::array<B,3>& types,B type) noexcept {
    for(int i=0;i<3;++i)if(types[i]==type)return i;
    return -1;
}
// Consecutive IDs are reserved exclusively for this new family. Keep the
// common stack-limit check a range test rather than scanning old catalogs.
static_assert(unsigned(drinks[2])==unsigned(drinks[0])+2&&
              unsigned(splashes[0])==unsigned(drinks[0])+3&&
              unsigned(splashes[2])==unsigned(drinks[0])+5&&
              unsigned(lingering[0])==unsigned(drinks[0])+6&&
              unsigned(lingering[2])==unsigned(drinks[0])+8);
inline constexpr bool vessel(B type) noexcept {return type>=drinks[0]&&type<=lingering[2];}
inline constexpr int potion_index(B type) noexcept {
    return vessel(type)?int((unsigned(type)-unsigned(drinks[0]))%3u):-1;
}
}
