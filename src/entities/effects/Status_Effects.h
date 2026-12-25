#ifndef OPTICRAFT_STATUS_EFFECTS_H
#define OPTICRAFT_STATUS_EFFECTS_H

#include <cstdint>
#include <optional>
#include <vector>
#include <string>
#include <string_view>
#include "world/blocks/Block_Types.h"

#include "entities/effects/Status_Effect_Types.h"

// Что даёт зелье-шарик: эффект, длительность в секундах и уровень (0 — первый).
struct Potion_Info {
    Status_Effect effect;
    float duration;
    int amplifier;
    bool instant() const noexcept {return effect==Status_Effect::Instant_Health||effect==Status_Effect::Instant_Damage;}
};
// Signed HP change. Damage (6/12 HP) and healing (4/8 HP) swap on undead.
int instant_health_delta(const Potion_Info& potion, bool undead=false, float strength=1.f) noexcept;

// Зелье по типу предмета; nullopt — предмет не зелье.
std::optional<Potion_Info> potion_of(Block_Types type);
bool is_potion(Block_Types type);
bool is_drinkable(Block_Types type);
bool is_lingering(Block_Types type);
Block_Types lingering_variant(Block_Types splash);
Block_Types drink_variant(Block_Types type);
Block_Types splash_variant(Block_Types type);
Block_Types extended_variant(Block_Types type);
bool is_extended_potion(Block_Types type);

inline const char* effect_name(Status_Effect effect){switch(effect){case Status_Effect::Regeneration:return "Regeneration";case Status_Effect::Speed:return "Speed";case Status_Effect::Jump_Boost:return "Jump Boost";case Status_Effect::Slowness:return "Slowness";case Status_Effect::Poison:return "Poison";case Status_Effect::Resistance:return "Resistance";case Status_Effect::Water_Breathing:return "Water Breathing";case Status_Effect::Fire_Resistance:return "Fire Resistance";case Status_Effect::Invisibility:return "Invisibility";case Status_Effect::Night_Vision:return "Night Vision";case Status_Effect::Strength:return "Strength";case Status_Effect::Hunger:return "Hunger";case Status_Effect::Weakness:return "Weakness";case Status_Effect::Reef_Pressure:return "Depth Hum";case Status_Effect::Updraft:return "Updraft";case Status_Effect::Haste:return "Haste";case Status_Effect::Instant_Health:return "Instant Health";case Status_Effect::Instant_Damage:return "Instant Damage";default:return "Unknown";}}

class Status_Effects {
public:
    // Same tier refreshes duration; stronger tier replaces; weaker tier cannot extend a stronger effect.
    // Reef_Pressure is environmental and admits only tier 0.
    void apply(Status_Effect effect, float duration, int amplifier);
    // Intrinsic owner traits are not serialized and survive clearing/loading.
    bool accepts_timed(Status_Effect effect) const noexcept {
        return !(effect==Status_Effect::Poison&&(m_timed_immunity&1u))&&
               !(effect==Status_Effect::Regeneration&&(m_timed_immunity&2u));
    }
    void set_timed_immunity(bool poison,bool regeneration) noexcept;
    void clear() noexcept;
    void clear_updraft() noexcept;
    float updraft_remaining() const noexcept;
    uint64_t cloud_target_key() noexcept;
    std::string serialize() const;
    bool deserialize(std::string_view data);

    // Уменьшает таймеры. Возвращает число тиков регенерации за этот шаг (1 тик = 1 HP).
    int update(float dt,float negative_timer_rate=1.f);

    bool has(Status_Effect effect) const;
    void set_equipment_fire_resistance(bool active) noexcept { m_equipment_fire_resistance=active; }
    // Уровень эффекта, или -1, если эффекта нет.
    int amplifier(Status_Effect effect) const;
    float visibility_factor() const {const int level=amplifier(Status_Effect::Invisibility);return level<0?1.f:(level==0?.30f:.15f);}
    float night_vision_floor() const {const int level=amplifier(Status_Effect::Night_Vision);return level<0?0.f:(level==0?.48f:.72f);}
    bool empty() const { return m_slots.empty()&&!m_ember_pulses; }
    // Temporary for this actor only; not a potion, damage modifier or saved field.
    void set_beacon_mark() noexcept;
    float beacon_mark_remaining() const noexcept { return m_beacon_mark_remaining; }
    unsigned ember_pulses_remaining() const noexcept { return m_ember_pulses; }
    bool ember_burning() const { return m_ember_pulses&&!has(Status_Effect::Fire_Resistance); }
    bool ignite_ember() noexcept;
    bool ignite_ember(unsigned pulses) noexcept;
    void clear_ember() noexcept {m_ember_pulses=0;}
    bool take_ember_pulse() noexcept { if(!m_ember_pulses)return false;--m_ember_pulses;return true; }
    const std::vector<Effect_Slot>& slots() const { return m_slots; }

    // Множители для движения. Без эффекта — 1.
    float speed_factor() const;
    float jump_factor() const;
    float damage_factor() const;
    // Additive melee only. Ranged launch/arrow damage does not use it.
    float melee_modifier() const;
    float attack_damage(float incoming) const;
    float hunger_exhaustion(float dt) const noexcept;
    int take_poison_ticks(){int n=m_poison_ticks;m_poison_ticks=0;return n;}

private:
    std::vector<Effect_Slot> m_slots;
    uint8_t m_timed_immunity=0; // species, not a potion or saved field
    bool m_equipment_fire_resistance=false; // Не таймер зелья и не часть сохранения.
    uint64_t m_cloud_target_key=0;
    float m_poison_progress=0.f;
    int m_poison_ticks=0;
    uint8_t m_ember_pulses=0; // solely owned by the one-second environment damage step
    float m_beacon_mark_remaining=0.f;
    float m_regen_progress = 0.0f;   // секунд, накопленных до следующего тика регенерации
};

#endif //OPTICRAFT_STATUS_EFFECTS_H
