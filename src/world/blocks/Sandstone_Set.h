#pragma once

#include "world/blocks/Block_Types.h"
#include <array>

namespace Sandstone_Set {
inline constexpr std::array<Block_Types,10> types{
    static_cast<Block_Types>(1158),static_cast<Block_Types>(1159),static_cast<Block_Types>(1160),
    static_cast<Block_Types>(1161),static_cast<Block_Types>(1162),static_cast<Block_Types>(1163),
    static_cast<Block_Types>(1164),static_cast<Block_Types>(1165),static_cast<Block_Types>(1166),
    static_cast<Block_Types>(1167)
};

inline constexpr const char* label(Block_Types type) {
    constexpr std::array labels{
        "block.sandstone.dune.raw","block.sandstone.dune.smooth","block.sandstone.dune.carved",
        "block.sandstone.dune.slab","block.sandstone.dune.stairs","block.sandstone.rust.raw",
        "block.sandstone.rust.smooth","block.sandstone.rust.carved","block.sandstone.rust.slab",
        "block.sandstone.rust.stairs"
    };
    for (std::size_t i=0;i<types.size();++i) if (types[i]==type) return labels[i];
    return nullptr;
}
}
