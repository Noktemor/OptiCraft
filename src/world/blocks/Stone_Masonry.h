#pragma once

#include "world/blocks/Block_Types.h"
#include <array>

namespace Stone_Masonry {
inline constexpr std::array<Block_Types,7> types{
    static_cast<Block_Types>(1168),static_cast<Block_Types>(1169),static_cast<Block_Types>(1170),
    static_cast<Block_Types>(1171),static_cast<Block_Types>(1172),static_cast<Block_Types>(1173),
    static_cast<Block_Types>(1174)
};
inline constexpr const char* label(Block_Types type) {
    constexpr std::array labels{
        "block.masonry.plain","block.masonry.moss","block.masonry.cracked","block.masonry.carved",
        "block.masonry.slab","block.masonry.stairs","block.masonry.wall"
    };
    for (std::size_t i=0;i<types.size();++i) if(types[i]==type)return labels[i];
    return nullptr;
}
}
