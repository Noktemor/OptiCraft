#ifndef OPTICRAFT_TEMPLE_LAYOUT_H
#define OPTICRAFT_TEMPLE_LAYOUT_H

#include "world/blocks/Block_Types.h"
#include <array>
#include <cstdint>
#include <vector>

struct Temple_Block {int x=0,y=0,z=0;Block_Types type=Block_Types::Air;};
struct Temple_Layout {
    static constexpr int tile_size=16,tile_count=4;
    int size_x=49,size_y=19,size_z=49;
    bool ruin=false;
    std::vector<Temple_Block> blocks;
    std::vector<Temple_Block> chests;
    std::vector<Temple_Block> secret_chests;
    std::vector<Temple_Block> hazards; // lava at the bottom of each fall pit
    std::array<uint32_t,tile_count*tile_count+1> tile_offsets{};
};

// Original layouts using existing OptiCraft blocks. Every coordinate occurs
// exactly once in a deterministic, tile-sorted write stream.
Temple_Layout make_temple_layout(uint32_t seed,bool ruin);
#endif
