#pragma once
#include "world/blocks/Block_Types.h"
namespace Poisonous_Potato {
inline constexpr Block_Types item=static_cast<Block_Types>(1283);
inline constexpr float poison_seconds=5.f;
constexpr bool bonus(bool mature,int uniform_percent)noexcept{return mature&&uniform_percent>=0&&uniform_percent<2;}
constexpr bool poisons(int uniform_percent)noexcept{return uniform_percent>=0&&uniform_percent<60;}
}
