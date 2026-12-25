#pragma once
#include "world/blocks/Block_Types.h"

namespace Hopper_Intake {
// A full collision cube seals the loose-item intake. Partial blocks may
// expose a positive portion of the upper collection voxel. Soul sand has
// a full render cube but its physical top is 7/8.
inline bool upper_open(Block_Types type){
    const auto& props=get_block_props(type);
    return !props.is_solid||props.shape!=Block_Shape::None||type==Block_Types::Soul_Sand;
}
}
