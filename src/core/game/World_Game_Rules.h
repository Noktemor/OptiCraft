#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
namespace World_Game_Rules {
enum class Rule:std::uint32_t { Daylight=1u, Natural_Regeneration=2u, Weather=4u, Mob_Spawning=8u, Mob_Griefing=16u, Fire_Tick=32u, Keep_Inventory=64u, Mob_Loot=128u, Tile_Drops=256u, Entity_Drops=512u, Limited_Crafting=1024u };
struct Entry {Rule rule;std::string_view name;};
inline constexpr std::array entries{Entry{Rule::Daylight,"doDaylightCycle"},Entry{Rule::Natural_Regeneration,"naturalRegeneration"},Entry{Rule::Weather,"doWeatherCycle"},Entry{Rule::Mob_Spawning,"doMobSpawning"},Entry{Rule::Mob_Griefing,"mobGriefing"},Entry{Rule::Fire_Tick,"doFireTick"},Entry{Rule::Keep_Inventory,"keepInventory"},Entry{Rule::Mob_Loot,"doMobLoot"},Entry{Rule::Tile_Drops,"doTileDrops"},Entry{Rule::Entity_Drops,"doEntityDrops"},Entry{Rule::Limited_Crafting,"doLimitedCrafting"}};
inline constexpr std::uint32_t valid_mask=1023u;
inline constexpr unsigned default_random_tick_speed=3,max_random_tick_speed=4096;
inline constexpr unsigned default_entity_cramming=24,max_entity_cramming=4096;
constexpr bool valid_cramming(unsigned v) noexcept{return v<=max_entity_cramming;}
constexpr bool valid_speed(unsigned v) noexcept{return v<=max_random_tick_speed;}
constexpr float growth_scale(unsigned v) noexcept{return valid_speed(v)?float(v)/float(default_random_tick_speed):1.f;}
constexpr std::optional<Rule> parse(std::string_view name) noexcept{
    for(auto e:entries)if(e.name==name)return e.rule;
    return {};
}
constexpr std::string_view name(Rule rule) noexcept{
    for(auto e:entries)if(e.rule==rule)return e.name;
    return {};
}
struct State {
    // Store disabled flags; absent bits use the standard enabled default.
    std::uint32_t disabled=0;
    unsigned random_tick_speed=default_random_tick_speed;
    bool limited_crafting=false; // opt-in rule, separate from legacy disabled mask
    unsigned entity_cramming=default_entity_cramming;
    constexpr bool valid()const noexcept{return !(disabled&~valid_mask)&&valid_speed(random_tick_speed)&&valid_cramming(entity_cramming);}
    constexpr bool enabled(Rule rule)const noexcept{return rule==Rule::Limited_Crafting?limited_crafting:!(disabled&std::uint32_t(rule));}
    constexpr void set(Rule rule,bool enabled)noexcept{
        if(rule==Rule::Limited_Crafting){limited_crafting=enabled;return;}
        if(enabled)disabled&=~std::uint32_t(rule);else disabled|=std::uint32_t(rule);
    }
};
}
