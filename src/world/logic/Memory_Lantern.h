#pragma once

#include "world/blocks/Block_Types.h"
#include <cstdint>

namespace Memory_Lantern {
inline constexpr uint8_t input_bit=8u;

constexpr bool is(Block_Types t){
    return t==Block_Types::Memory_Lantern||t==Block_Types::Memory_Lantern_On;
}
constexpr int analog(Block_Types t){return t==Block_Types::Memory_Lantern_On?15:0;}

struct Change{Block_Types type;uint8_t meta;};
constexpr Change sample(Block_Types t,uint8_t meta,bool powered){
    const bool previous=(meta&input_bit)!=0;
    if(previous==powered)return {t,meta};
    if(powered)return {t==Block_Types::Memory_Lantern?Block_Types::Memory_Lantern_On:
                                                      Block_Types::Memory_Lantern,
                       static_cast<uint8_t>(meta|input_bit)};
    return {t,static_cast<uint8_t>(meta&~input_bit)};
}
} // namespace Memory_Lantern
