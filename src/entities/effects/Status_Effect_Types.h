#pragma once
#include <cstdint>

enum class Status_Effect : uint8_t { Regeneration, Speed, Jump_Boost, Slowness, Poison, Resistance, Water_Breathing, Fire_Resistance, Invisibility, Night_Vision, Strength };
inline constexpr unsigned status_effect_count=11;

struct Effect_Slot {
    Status_Effect effect;
    float remaining;   // секунд до конца
    int amplifier;     // 0 — первый уровень, 1 — второй и т.д.
};
