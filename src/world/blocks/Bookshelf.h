#pragma once
#include "world/blocks/Block_Types.h"
namespace Bookshelf {
inline constexpr auto block=static_cast<Block_Types>(1319);
inline constexpr bool empowers(Block_Types type) noexcept {
    return type==block||type==Block_Types::Scribe_Shelf;
}
}
