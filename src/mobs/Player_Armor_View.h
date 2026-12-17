#pragma once
#include "world/blocks/Block_Types.h"
#include <array>

// Пустой слот — Air. nullopt у наблюдателя означает, что игрока не видно.
using Player_Armor_View=std::array<Block_Types,4>;
