#pragma once
#include "world/blocks/Block_Shapes.h"
#include <optional>
namespace Cart_Overhead_Intake {
// One confirmed supporting cell directly over the cart. Its real top is
// relevant for farmland, soul sand and both halves of a slab.
inline std::optional<float> top(Block_Types b,uint8_t meta){
    const auto& props=get_block_props(b);
    if(!props.is_solid)return {};
    if(b==Block_Types::Soul_Sand)return .875f;
    if(props.shape==Block_Shape::TampedPath)return .9375f;
    if(props.shape==Block_Shape::Slab)return Half_Block::upper(meta)?1.f:.5f;
    if(props.shape==Block_Shape::None)return 1.f;
    return {};
}
}
