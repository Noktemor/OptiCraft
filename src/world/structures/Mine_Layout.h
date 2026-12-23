#ifndef OPTICRAFT_MINE_LAYOUT_H
#define OPTICRAFT_MINE_LAYOUT_H
#include "world/blocks/Block_Types.h"
#include <cstdint>
#include <array>
#include <optional>
#include <vector>

struct Mine_Block { int x=0,y=0,z=0;Block_Types type=Block_Types::Air; };
struct Mine_Layout {
    std::vector<Mine_Block> blocks;
    std::vector<Mine_Block> chests;
    // Datum only: an existing emitted web, never an additional voxel.
    std::optional<Mine_Block> brood_web;
    // Sparse blocks ordered by 16x16 XZ tiles: only overlapping tiles are
    // scanned for any particular 32x32x32 chunk.
    static constexpr int tile_size=16,tile_count=9;
    std::array<std::uint32_t,tile_count*tile_count+1> tile_offsets{};
    int size_x=129,size_y=16,size_z=129;
    int lower_y=1,upper_y=10;
};
// Immutable, order-independent floor plan, including two connected levels.
Mine_Layout make_mine_layout(uint32_t seed);
#endif
