#pragma once
#include "world/blocks/Block_Types.h"
#include <array>

namespace Weakness_Brews {
using B=Block_Types;
inline constexpr std::array drinks{B::Weakness_Draught,B::Weakness_Draught_Extended};
inline constexpr std::array splashes{B::Weakness_Splash,B::Weakness_Splash_Extended};
inline constexpr std::array lingering{B::Weakness_Lingering,B::Weakness_Lingering_Extended};
inline constexpr std::array arrows{B::Weakness_Arrow,B::Weakness_Arrow_Extended};
inline constexpr std::array seconds{90.f,240.f};
inline constexpr float lingering_part=.25f;
inline constexpr float arrow_part_of_lingering=.5f;
inline constexpr int index(const std::array<B,2>& forms,B t) noexcept {
    return t==forms[0]?0:t==forms[1]?1:-1;
}
inline constexpr bool vessel(B t) noexcept {
    return index(drinks,t)>=0||index(splashes,t)>=0||index(lingering,t)>=0;
}
inline constexpr bool extended_vessel(B t) noexcept {
    return t==drinks[1]||t==splashes[1]||t==lingering[1];
}
}
