#pragma once
#include "world/blocks/Block_Types.h"
namespace Lily_Pad {
inline constexpr auto block=static_cast<Block_Types>(1293);
inline constexpr float bottom=56.f/64.f,top=58.f/64.f;
inline constexpr bool may_place(Block_Types cell,uint8_t meta,Block_Types above) noexcept{
    return cell==Block_Types::Water&&meta==0&&above==Block_Types::Air;
}
}
