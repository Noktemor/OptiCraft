#pragma once
#include "world/blocks/Block_Types.h"
#include "world/structures/Dungeon_Regions.h"

// Original cellar appended only to a frozen world's opted-in snow shelters.
// Coordinates are relative to the existing 49 x 19 x 49 temple overlay.
namespace Snow_Refuge {
constexpr int min_x=19,max_x=29,min_z=19,max_z=30;
constexpr int hatch_x=21,hatch_y=5,hatch_z=26;
constexpr int stash_x=26,stash_y=1,stash_z=26;
constexpr int patient_x=26,patient_y=1,patient_z=21;
constexpr int room_door_x=25,room_door_z=23;
constexpr auto patient_floor=Block_Types::Sun_Stone;
constexpr auto hatch=static_cast<Block_Types>(276); // Spruce Trapdoor, original joinery registry
constexpr auto room_door=static_cast<Block_Types>(275); // Spruce Door
constexpr auto lantern=static_cast<Block_Types>(416);
constexpr auto iron_bars=static_cast<Block_Types>(409);

inline bool selected(uint32_t layout_seed) {
    return Dungeon_Regions::mix(uint64_t(layout_seed)^0x46524f5354524546ull)%3u==0;
}
}
