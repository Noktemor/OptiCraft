#pragma once

#include "entities/effects/Status_Effect_Types.h"
#include "world/blocks/Block_Types.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>

namespace Beacon_Logic {
inline constexpr auto block=static_cast<Block_Types>(931);
inline constexpr int max_range=50,layer_count=4;
inline constexpr unsigned pulse_ticks=80;
inline constexpr float effect_seconds(int tier)noexcept{return tier>=1&&tier<=4?float(9+2*tier):0.f;}
// Keep the original three metadata IDs stable. Add Haste and Strength.
inline constexpr std::array choices{Status_Effect::Speed,Status_Effect::Jump_Boost,Status_Effect::Resistance,Status_Effect::Haste,Status_Effect::Strength};
enum class Secondary : uint8_t {None, Regeneration, Upgrade};
inline constexpr unsigned upgrade_bit=8u, no_secondary_bit=16u;
inline constexpr uint8_t unconfigured=0x80u, no_power=0xffu;
inline constexpr unsigned regen_mask=8u;
constexpr unsigned effect_mask(unsigned id)noexcept{return id<3?1u<<id:id<5?1u<<(id+1):0u;}
inline bool mineral(Block_Types block) noexcept {
    // Compact metal blocks plus diamond and emerald; lapis is storage only.
    const auto id=static_cast<Block_ID>(block);
    return (id>=257&&id<=259)||id==1338||id==1341;
}
template<class Read>
int layers(Read&& read){
    int complete=0;
    for(int layer=1;layer<=layer_count;++layer){
        for(int z=-layer;z<=layer;++z)for(int x=-layer;x<=layer;++x)
            if(!mineral(read(x,-layer,z)))return complete;
        complete=layer;
    }
    return complete;
}
inline int range(int tier) noexcept {return tier>=1&&tier<=layer_count?10+tier*10:0;}
inline constexpr bool unlocked(unsigned id,int tier)noexcept{
    return tier>=1&&(id==0||id==3||(tier>=2&&(id==1||id==2))||(tier>=3&&id==4));
}
inline constexpr bool configured(uint8_t metadata) noexcept {
    return !(metadata&0xe0u)&&(metadata&7u)<choices.size()&&
           (metadata&(upgrade_bit|no_secondary_bit))!=(upgrade_bit|no_secondary_bit);
}
inline constexpr uint8_t selected_power(uint8_t metadata,int tier) noexcept {
    return configured(metadata)&&unlocked(metadata&7u,tier)?uint8_t(metadata&7u):no_power;
}
inline constexpr unsigned focus(uint8_t metadata,int tier) noexcept {
    const auto selected=selected_power(metadata,tier);return selected==no_power?0u:selected;
}
inline constexpr Secondary secondary(uint8_t metadata,int tier) noexcept {
    if(tier!=4||selected_power(metadata,tier)==no_power||(metadata&no_secondary_bit))return Secondary::None;
    return (metadata&upgrade_bit)?Secondary::Upgrade:Secondary::Regeneration;
}
inline constexpr bool upgraded(uint8_t metadata,int tier)noexcept{return secondary(metadata,tier)==Secondary::Upgrade;}
inline constexpr bool regeneration(uint8_t metadata,int tier)noexcept{return secondary(metadata,tier)==Secondary::Regeneration;}
inline constexpr bool valid_choice(unsigned id,Secondary extra,int tier) noexcept {
    return unlocked(id,tier)&&(extra==Secondary::None||(tier==4&&(extra==Secondary::Regeneration||extra==Secondary::Upgrade)));
}
inline constexpr uint8_t configuration(unsigned id,Secondary extra) noexcept {
    return uint8_t(id|(extra==Secondary::None?no_secondary_bit:extra==Secondary::Upgrade?upgrade_bit:0u));
}
inline constexpr bool payment(Block_Types held)noexcept{
    return held==Block_Types::Iron_Ingot||held==Block_Types::Gold_Ingot||held==Block_Types::Copper_Ingot||
           held==Block_Types::Diamond||held==Block_Types::Emerald;
}
inline bool in_range(glm::vec3 player,glm::ivec3 cell,int tier) noexcept {
    const auto d=player-(glm::vec3(cell)+glm::vec3(.5f));
    const auto r=float(range(tier));
    // Square horizontal footprint; upwards to the world's ceiling.
    return r>0.f&&std::abs(d.x)<=r&&std::abs(d.z)<=r&&d.y>=-r;
}
}
