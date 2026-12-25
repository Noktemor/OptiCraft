#pragma once
#include <cstdint>

enum class Status_Effect : uint8_t { Regeneration, Speed, Jump_Boost, Slowness, Poison, Resistance, Water_Breathing, Fire_Resistance, Invisibility, Night_Vision, Strength, Hunger, Instant_Health, Instant_Damage, Weakness, Reef_Pressure=15, Updraft=16, Haste=17 };
// Instant potion actions are never stored as timed effects.
inline constexpr unsigned legacy_timed_status_count=12;
inline constexpr unsigned status_effect_count=16;
inline constexpr bool is_timed_status_effect(Status_Effect e) noexcept {
    return unsigned(e)<legacy_timed_status_count||e==Status_Effect::Weakness||e==Status_Effect::Reef_Pressure||e==Status_Effect::Updraft||e==Status_Effect::Haste;
}
inline constexpr unsigned timed_status_effect_index(Status_Effect e) noexcept {
    return e==Status_Effect::Haste?legacy_timed_status_count+3u:
        e==Status_Effect::Updraft?legacy_timed_status_count+2u:
        e==Status_Effect::Reef_Pressure?legacy_timed_status_count+1u:
        e==Status_Effect::Weakness?legacy_timed_status_count:
        unsigned(e)<legacy_timed_status_count?unsigned(e):status_effect_count;
}
static_assert(unsigned(Status_Effect::Instant_Health)==12&&unsigned(Status_Effect::Instant_Damage)==13&&unsigned(Status_Effect::Weakness)==14&&unsigned(Status_Effect::Reef_Pressure)==15&&unsigned(Status_Effect::Updraft)==16&&unsigned(Status_Effect::Haste)==17);

struct Effect_Slot {
    Status_Effect effect;
    float remaining;   // секунд до конца
    int amplifier;     // 0 — первый уровень, 1 — второй и т.д.
};
