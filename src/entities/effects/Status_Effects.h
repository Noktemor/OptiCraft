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
};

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

inline const char* effect_name(Status_Effect effect){switch(effect){case Status_Effect::Regeneration:return "Regeneration";case Status_Effect::Speed:return "Speed";case Status_Effect::Jump_Boost:return "Jump Boost";case Status_Effect::Slowness:return "Slowness";case Status_Effect::Poison:return "Poison";case Status_Effect::Resistance:return "Resistance";case Status_Effect::Water_Breathing:return "Water Breathing";case Status_Effect::Fire_Resistance:return "Fire Resistance";case Status_Effect::Invisibility:return "Invisibility";case Status_Effect::Night_Vision:return "Night Vision";case Status_Effect::Strength:return "Strength";default:return "Unknown";}}

class Status_Effects {
public:
    // Same tier refreshes duration; stronger tier replaces; weaker tier cannot extend a stronger effect.
    void apply(Status_Effect effect, float duration, int amplifier);
    void clear() noexcept;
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
    bool empty() const { return m_slots.empty(); }
    const std::vector<Effect_Slot>& slots() const { return m_slots; }

    // Множители для движения. Без эффекта — 1.
    float speed_factor() const;
    float jump_factor() const;
    float damage_factor() const;
    int take_poison_ticks(){int n=m_poison_ticks;m_poison_ticks=0;return n;}

private:
    std::vector<Effect_Slot> m_slots;
    bool m_equipment_fire_resistance=false; // Не таймер зелья и не часть сохранения.
    uint64_t m_cloud_target_key=0;
    float m_poison_progress=0.f;
    int m_poison_ticks=0;
    float m_regen_progress = 0.0f;   // секунд, накопленных до следующего тика регенерации
};

#endif //OPTICRAFT_STATUS_EFFECTS_H
