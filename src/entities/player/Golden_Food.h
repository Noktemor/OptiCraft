#pragma once
#include "world/blocks/Block_Types.h"

namespace Golden_Food {
constexpr bool can_eat_when_full(Block_Types b) noexcept {
    return b==Block_Types::Golden_Apple||b==Block_Types::Enchanted_Golden_Apple;
}
}
