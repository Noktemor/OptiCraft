#pragma once
#include "world/blocks/Block_Types.h"
#include <array>

namespace Instant_Brews {
using B=Block_Types;
inline constexpr std::array splashes{B::Healing_Splash,B::Healing_Splash_II,B::Harming_Splash,B::Harming_Splash_II};
inline constexpr std::array lingering{B::Healing_Lingering,B::Healing_Lingering_II,B::Harming_Lingering,B::Harming_Lingering_II};
inline constexpr std::array arrows{B::Healing_Arrow,B::Healing_Arrow_II,B::Harming_Arrow,B::Harming_Arrow_II};
inline constexpr float cloud_strength=.5f;
inline constexpr int index(const std::array<B,4>& types,B value) noexcept {
    for(int i=0;i<4;++i)if(types[i]==value)return i;
    return -1;
}
}
