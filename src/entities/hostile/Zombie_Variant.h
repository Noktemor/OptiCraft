#pragma once
#include "entities/hostile/Hostile_Kind.h"
namespace Zombie_Variant {
inline constexpr unsigned adult=2,young=1;
inline constexpr float young_scale=.5f,young_speed=1.4f,young_reach=.7f;
// Only ordinary zombies use this age variant; slime tiers and other species
// retain their current meaning. Natural selection shares the ordinary quota.
constexpr bool is_young(Hostile_Kind kind,unsigned tier) noexcept {
    return kind==Hostile_Kind::Zombie&&tier==young;
}
constexpr unsigned tier_for_roll(unsigned roll) noexcept {return roll%20==0?young:adult;}
}
