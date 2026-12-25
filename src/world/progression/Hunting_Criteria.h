#pragma once
#include "entities/hostile/Hostile_Kind.h"
#include <bit>
#include <cstdint>
namespace Hunting {
using Mask=uint32_t;
constexpr Mask bit(Hostile_Kind kind)noexcept{
    const auto id=unsigned(kind);
    return id<unsigned(Hostile_Kind::Count)&&id!=13?Mask(1)<<id:0;
}
inline constexpr Mask all=((Mask(1)<<unsigned(Hostile_Kind::Count))-1)&~(Mask(1)<<13);
// Core ordinary hostile encounters. Original raid summons and bosses
// are not prerequisites; the excluded Creeper/Enderman are not present.
inline constexpr Mask required=bit(Hostile_Kind::Zombie)|bit(Hostile_Kind::Skeleton)|
    bit(Hostile_Kind::Spider)|bit(Hostile_Kind::Witch)|bit(Hostile_Kind::Slime)|
    bit(Hostile_Kind::StoneBorer)|bit(Hostile_Kind::MineSpinner)|bit(Hostile_Kind::DuneWorn)|
    bit(Hostile_Kind::RimeArcher)|bit(Hostile_Kind::Emberback)|bit(Hostile_Kind::BasaltHopper)|
    bit(Hostile_Kind::EchoWailer);
inline constexpr unsigned required_count=std::popcount(required);
static_assert(required_count==12);
}
