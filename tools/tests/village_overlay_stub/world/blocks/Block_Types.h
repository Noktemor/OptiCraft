#pragma once
#include <cstdint>
using Block_ID=uint16_t;
enum class Block_Types:Block_ID {Air=0,Stone=5,Water=7};
namespace Block_Meta {inline constexpr uint32_t direction_mask=3;}
namespace Config {inline constexpr int world_min_y=-256,world_max_y=1024;}
