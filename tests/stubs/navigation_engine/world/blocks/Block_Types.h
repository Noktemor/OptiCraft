#pragma once
#include <cstdint>
enum class Block_Types { Air, Stone, Water, Lava, Fire, Cactus };
enum class Block_Shape { Cube, Door };
struct Block_Properties { bool is_solid; Block_Shape shape; };
inline const Block_Properties& get_block_props(Block_Types b) {
    static const Block_Properties air{false,Block_Shape::Cube}, stone{true,Block_Shape::Cube};
    return b==Block_Types::Stone ? stone : air;
}
