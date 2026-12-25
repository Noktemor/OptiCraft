#pragma once
#include "world/blocks/Block_Entity.h"
#include "world/crafting/Smelting.h"
#include "world/crafting/Processing_Output.h"
#include <cmath>
#include <algorithm>
#include <limits>

namespace Furnace {
struct Events { bool ignited = false, completed = false; };
inline void sanitize_timers(Block_Entity& e) noexcept {
    if (!std::isfinite(e.burn_time_total) || e.burn_time_total <= 0.f ||
        !std::isfinite(e.burn_time_left) || e.burn_time_left <= 0.f ||
        e.burn_time_left > e.burn_time_total) {
        e.burn_time_total = e.burn_time_left = 0.f;
    }
    if (!std::isfinite(e.cook_progress) || e.cook_progress < 0.f) e.cook_progress = 0.f;
}
inline Events tick(Block_Entity& e, float dt, const Smelting_Registry& recipes) {
    Events events;
    if (e.type != Block_Entity_Type::Furnace || e.slots.size() != Block_Entity_Slots::furnace ||
        !std::isfinite(dt) || dt <= 0.f) return events;
    sanitize_timers(e);
    auto& input = e.slots[Block_Entity_Slots::furnace_input];
    auto& fuel = e.slots[Block_Entity_Slots::furnace_fuel];
    auto& output = e.slots[Block_Entity_Slots::furnace_output];
    const auto* recipe = input.is_empty() ? nullptr : recipes.find(input.type);
    const bool valid = recipe && std::isfinite(recipe->time_seconds) && recipe->time_seconds > 0.f &&
                       recipe->output != Block_Types::Air && recipe->output_count > 0;
    const auto key = valid ? input.type : Block_Types::Air;
    if (e.furnace_input != key || !valid || e.cook_progress >= recipe->time_seconds) {
        e.furnace_input = key;
        e.cook_progress = 0.f;
    }
    const bool can_smelt = valid && Processing_Output::fits(output, recipe->output, recipe->output_count)&&
                           recipe->xp_hundredths<=std::numeric_limits<uint32_t>::max()-e.furnace_xp_hundredths;
    if (!e.is_burning() && can_smelt && !fuel.is_empty()) {
        const float time = recipes.get_fuel_time(fuel.type);
        const bool lava_bucket=fuel.type==Block_Types::Lava_Bucket;
        if (std::isfinite(time) && time > 0.f && (!lava_bucket||fuel.count==1)) {
            e.burn_time_left = e.burn_time_total = time;
            if(lava_bucket)fuel={Block_Types::Iron_Bucket,1};
            else Processing_Output::consume_one(fuel);
            events.ignited = true;
        }
    }
    if (e.is_burning()) {
        // Один шаг, не больше одной порции результата. Не начисляем время без топлива.
        const float heated = std::min(dt, e.burn_time_left);
        e.burn_time_left -= heated;
        if (can_smelt) {
            e.cook_progress += heated;
            if (e.cook_progress >= recipe->time_seconds) {
                Processing_Output::publish(output, recipe->output, recipe->output_count);
                if(key==Block_Types::Wet_Sponge&&recipe->output==Block_Types::Sponge&&
                   fuel.type==Block_Types::Iron_Bucket&&fuel.count==1)
                    fuel={Block_Types::Water_Bucket,1};
                Processing_Output::consume_one(input);
                e.furnace_xp_hundredths+=recipe->xp_hundredths;
                e.cook_progress = 0.f;
                events.completed = true;
            }
        } else e.cook_progress = 0.f;
    } else if (e.cook_progress > 0.f) {
        e.cook_progress = std::max(0.f, e.cook_progress - dt * 2.f);
    }
    if (!e.is_burning()) e.burn_time_total = 0.f;
    return events;
}
}
