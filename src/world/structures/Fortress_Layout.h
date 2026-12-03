#ifndef OPTICRAFT_FORTRESS_LAYOUT_H
#define OPTICRAFT_FORTRESS_LAYOUT_H
#include "world/blocks/Block_Types.h"
#include <array>
#include <cstdint>
#include <vector>

struct Fortress_Block{int x=0,y=0,z=0;Block_Types type=Block_Types::Air;};
struct Fortress_Layout{
    static constexpr int tile_size=16,tile_count=5;
    int size_x=65,size_y=37,size_z=65;
    bool ruined=false;
    std::vector<Fortress_Block> blocks;
    std::vector<Fortress_Block> chests;
    std::vector<Fortress_Block> secret_chests;
    std::array<uint32_t,tile_count*tile_count+1> tile_offsets{};
};
Fortress_Layout make_fortress_layout(uint32_t seed,bool ruined);
#endif
