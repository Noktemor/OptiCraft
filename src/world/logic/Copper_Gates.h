#pragma once

#include "world/blocks/Block_Types.h"

namespace Copper_Gates {

constexpr uint8_t open_bit=4u,power_bit=16u;
inline bool single(Block_Shape shape) {
    return shape==Block_Shape::Trapdoor||shape==Block_Shape::FenceGate;
}
inline bool manually_openable(Block_Types type) {
    // Железная дверь и железный люк. Медные варианты можно открывать вручную.
    return static_cast<Block_ID>(type)!=429u&&static_cast<Block_ID>(type)!=430u;
}
inline uint8_t update(uint8_t meta,bool powered) {
    if(bool(meta&power_bit)==powered)return meta;
    return static_cast<uint8_t>(powered?meta|(open_bit|power_bit):meta&~(open_bit|power_bit));
}

} // namespace Copper_Gates
