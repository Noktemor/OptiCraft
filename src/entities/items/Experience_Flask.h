#pragma once
#include "world/blocks/Block_Types.h"

namespace Experience_Flask {
inline constexpr auto item=static_cast<Block_Types>(1343);
// In-game XP only. Two independent four-point rolls yield 3–11 points.
template<class Roll> int amount(Roll&& roll){return 3+roll(0,4)+roll(0,4);}
}
