#ifndef OPTICRAFT_DUNGEON_LAYOUT_H
#define OPTICRAFT_DUNGEON_LAYOUT_H

#include "world/blocks/Block_Types.h"
#include <cstdint>
#include <array>
#include <utility>
#include <vector>

// Неизменяемый план подземелья. Координаты блоков локальны относительно origin.
// Порядок записей фиксирован: план можно независимо воспроизвести в любом чанке.
struct Dungeon_Block {
    int x=0, y=0, z=0;
    Block_Types type=Block_Types::Air;
};
struct Dungeon_Room {
    int x=0, z=0;
    int radius_x=0, radius_z=0;
};
struct Dungeon_Layout {
    std::vector<Dungeon_Block> blocks;
    std::vector<Dungeon_Room> rooms;
    std::vector<std::pair<int,int>> connections;
    std::vector<Dungeon_Block> chests;
    Dungeon_Block spawner{};
    std::array<Dungeon_Block,3> signal_stations{};
    // Optional overlay coordinates; base blocks retain the original dungeon.
    std::array<Dungeon_Block,3> stone_borer_nests{};
    uint8_t stone_borer_nest_count=0;
    int size_x=0,size_y=0,size_z=0;
};

Dungeon_Layout make_dungeon_layout(std::uint32_t seed);
#endif
