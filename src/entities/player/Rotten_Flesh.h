#pragma once
namespace Rotten_Flesh {
inline constexpr float hunger_seconds=30.f;
inline constexpr float exhaustion_per_second=.1f;
// Input is a uniform roll in [0, 99].
constexpr bool causes_hunger(int roll) noexcept {return roll>=0&&roll<80;}
}
