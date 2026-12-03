#pragma once
// A bed is two cells of the same block type. Low bits encode the foot-to-head
// direction, bit 3 identifies the head. The layout survives ordinary chunk saves.
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <cstdint>

namespace Bed_Mechanics {
constexpr uint8_t kHead=0x08u;
inline bool is_bed(Block_Types type){return get_block_props(type).shape==Block_Shape::Bed;}
inline bool is_head(uint8_t meta){return (meta&kHead)!=0;}
inline glm::ivec3 forward(uint8_t meta){
    switch(meta&Block_Meta::direction_mask){
        case Block_Meta::facing_east:return {1,0,0};
        case Block_Meta::facing_south:return {0,0,1};
        case Block_Meta::facing_west:return {-1,0,0};
        default:return {0,0,-1};
    }
}
inline glm::ivec3 companion(glm::ivec3 cell,uint8_t meta){
    const auto d=forward(meta);
    return is_head(meta)?cell-d:cell+d;
}
inline uint8_t other_meta(uint8_t meta){return static_cast<uint8_t>(meta^kHead);}
inline bool paired(uint8_t first,uint8_t second){
    return (first&Block_Meta::direction_mask)==(second&Block_Meta::direction_mask)
        && is_head(first)!=is_head(second);
}
}
