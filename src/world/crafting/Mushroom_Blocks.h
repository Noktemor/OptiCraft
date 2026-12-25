#pragma once
#include "world/blocks/Block_Types.h"
namespace Mushroom_Growth {
using B=Block_Types;
inline constexpr B stem=static_cast<B>(1284),red_cap=static_cast<B>(1285),brown_cap=static_cast<B>(1286);
inline constexpr B mycelium=static_cast<B>(1287);
inline constexpr bool small(B b)noexcept{return b==B::Mushroom||b==B::Brown_Mushroom;}
inline constexpr bool large(B b)noexcept{return b==stem||b==red_cap||b==brown_cap;}
}
