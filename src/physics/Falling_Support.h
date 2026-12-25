#pragma once
#include "world/blocks/Block_Shapes.h"
namespace Falling_Support {
// These thin occupied voxels cannot host a settled falling block. Keep
// full-height supports and the anvil owner independent of this rule.
inline bool weak(Block_Types support,uint8_t meta) {
    using S=Block_Shape;
    switch(get_block_props(support).shape){
        case S::TorchPost:case S::CopperTorchPost:case S::Rail:case S::Wire:
        case S::Plate:case S::PressurePlate:case S::Carpet:return true;
        case S::Slab:return !Half_Block::upper(meta);
        default:return false;
    }
}
}
