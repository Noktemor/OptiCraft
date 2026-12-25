#pragma once
#include "world/blocks/Block_Types.h"
#include "world/blocks/Lily_Pad.h"

namespace Waterlogged {
// Reserved on these shapes only. Facing and other existing metadata stay intact.
inline constexpr uint8_t bit=0x80u;
constexpr bool supports(Block_Shape shape) noexcept {
    return shape==Block_Shape::Slab||shape==Block_Shape::Stairs||
        shape==Block_Shape::Fence||shape==Block_Shape::Wall||shape==Block_Shape::Pane;
}
constexpr bool wet(Block_Shape shape,uint8_t meta) noexcept {
    return (meta&bit)!=0&&supports(shape);
}
// IDs with a crossed sprite or surface leaf and a full fluid cell, never an air pocket.
// Natural / legacy plants already store meta=0 (a water source); in a
// current the same four bits as a Water voxel encode level/falling.
constexpr bool aquatic(Block_Types type) noexcept {
    return (type>=Block_Types::Kelp && type<=Block_Types::Sea_Anemone)||type==Lily_Pad::block;
}
static_assert(int(Block_Types::Kelp)==182 && int(Block_Types::Sea_Anemone)==188);
constexpr Block_Types medium(Block_Types type) noexcept {
    return aquatic(type)?Block_Types::Water:type;
}
constexpr uint8_t level(uint8_t meta) noexcept {
    return meta&(Block_Meta::fluid_level_mask|Block_Meta::fluid_falling_bit);
}
constexpr bool any_water(Block_Types type,Block_Shape shape,uint8_t meta) noexcept {
    return medium(type)==Block_Types::Water||wet(shape,meta);
}
constexpr uint8_t fill(uint8_t meta) noexcept {return uint8_t(meta|bit);}
constexpr uint8_t drain(uint8_t meta) noexcept {return uint8_t(meta&~bit);}
}
