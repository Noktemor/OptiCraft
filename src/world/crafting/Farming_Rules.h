#pragma once

#include <algorithm>
#include <cstdint>
#include "world/blocks/Block_Types.h"

// Общие правила фермерства без графики, генератора мира и выделений памяти.
namespace Farming_Rules {
inline constexpr int growth_light = 9;
inline constexpr int planting_light = 8;
inline constexpr float soil_check_seconds = 2.0f;
inline constexpr float soil_dry_step_seconds = 6.0f;
inline constexpr float empty_soil_decay_seconds = 20.0f;
inline constexpr float composter_ready_seconds = 1.0f;

inline int light_level(std::uint8_t packed) {
    // Небесный свет хранится без привязки ко времени суток: посевы могут расти ночью.
    return std::max(int(packed & 15u), int((packed >> 4u) & 15u));
}
inline bool can_plant(std::uint8_t light) { return light_level(light) >= planting_light; }
inline bool can_grow(std::uint8_t light) { return light_level(light) >= growth_light; }

inline float compost_probability(Block_Types item) {
    switch (item) {
        case Block_Types::Beetroot_Seeds: case Block_Types::Wheat_Seeds: case Block_Types::Pumpkin_Seeds: case Block_Types::Melon_Seeds: return 0.30f;
        case Block_Types::Melon_Slice: return 0.50f;
        case Block_Types::Pumpkin: case Block_Types::Melon: return 0.65f;
        case Block_Types::Beetroot: case Block_Types::Wheat: case Block_Types::Carrot: case Block_Types::Potato: return 0.65f;
        case Block_Types::Bread: case Block_Types::Baked_Potato: return 0.85f;
        case Block_Types::Oak_Sapling: case Block_Types::Spruce_Sapling:
        case Block_Types::Birch_Sapling: return 0.30f;
        default: return 0.0f;
    }
}
inline bool compostable(Block_Types item) { return compost_probability(item) > 0.f; }

// Защита от порчи сохранения: корм, хранящийся в компостере, представлен только уровнем 0..8.
inline int composter_level(std::uint8_t meta) { return std::min<int>(8, meta & 15u); }
}
