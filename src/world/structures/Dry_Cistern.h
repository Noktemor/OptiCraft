#pragma once
#include "world/blocks/Block_Types.h"
#include <cstdint>

namespace Dry_Cistern {
struct Cell {int x,y,z;};
inline constexpr int min_x=11,max_x=37,min_z=11,max_z=38;
inline constexpr int min_y=0,max_y=12,ground_y=5,center=24;
// The outer natural ground just beyond this lip should be no farther than
// one block from the courtyard's floor, regardless of the rest of the slope.
inline constexpr int entry_min_x=23,entry_max_x=25;
inline constexpr Cell entrance{24,6,38}, lower_landing{24,2,23};
inline constexpr int entry_x=entrance.x,entry_y=entrance.y,entry_z=entrance.z;
inline constexpr Cell door{24,2,21}, lever{25,2,21};
inline constexpr Cell supplies{18,6,30}, treasure{24,2,15};
inline constexpr int baffle_min_x=22,baffle_max_x=26,baffle_z=18;
inline constexpr Block_Types metal_door=static_cast<Block_Types>(430);
inline constexpr uint8_t door_lower=Block_Meta::facing_north,door_upper=door_lower|8u,lever_floor=0;
}
