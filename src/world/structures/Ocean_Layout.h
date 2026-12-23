#ifndef OPTICRAFT_OCEAN_LAYOUT_H
#define OPTICRAFT_OCEAN_LAYOUT_H
#include "world/blocks/Block_Types.h"
#include <array>
#include <cstdint>
#include <vector>

struct Ocean_Block{int x=0,y=0,z=0;Block_Types type=Block_Types::Air;};
struct Ocean_Layout{
    static constexpr int tile_size=16,tile_count=4;
    int size_x=49,size_y=23,size_z=49;
    bool ruin=false, survey=false;
    std::vector<Ocean_Block> blocks;
    std::vector<Ocean_Block> chests;
    std::vector<Ocean_Block> secret_chests;
    std::vector<Ocean_Block> salvage_chests; // explicit new marked owner, not old treasury
    std::vector<Ocean_Block> dry_air; // positions in a fully sealed chamber
    std::array<uint32_t,tile_count*tile_count+1> tile_offsets{};
};
Ocean_Layout make_ocean_layout(uint32_t seed,bool ruin,bool salvage_halls=false);
Ocean_Layout make_ocean_survey(uint32_t seed);
#endif
