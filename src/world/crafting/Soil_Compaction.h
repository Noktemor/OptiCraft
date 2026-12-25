#pragma once
#include "world/blocks/Block_Types.h"
namespace Soil_Compaction {
// Path and cultivated soil use the same material rule, not a full-cube
// geometry test. A gate is the explicit exception among solid shapes.
inline bool cover(Block_Types b) noexcept {
    const auto& props=get_block_props(b);
    return props.is_solid&&props.shape!=Block_Shape::FenceGate;
}
}
