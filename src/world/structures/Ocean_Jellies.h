#pragma once

#include <algorithm>
#include <array>
#include <optional>
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>

// Existing Giant Jellyfish gain a habitat-specific defense; no second mob or
// world-save record type. Survey stations remain a lower-risk alternative.
namespace Ocean_Jellies {
inline constexpr std::array<glm::ivec3,2> posts{{{12,6,26},{36,6,26}}};
inline constexpr unsigned charge_ticks=16,cooldown_ticks=75;
inline constexpr float reach=3.5f,territory=6.0f;
inline constexpr int damage(int iron) noexcept {return 3+std::clamp(iron,0,4);}
inline glm::vec3 center(glm::ivec3 p) noexcept {return glm::vec3(p)+glm::vec3(.5f,.05f,.5f);}
inline std::optional<glm::ivec3> post_near(glm::ivec3 origin,glm::vec3 pos){
    for(auto d:posts){
        const auto p=origin+d;const auto v=center(p)-pos;
        if(glm::dot(v,v)<=territory*territory)return p;
    }
    return {};
}
template<class Roll,class Drop>
void loot(Roll&& roll,int looting,Drop&& drop){
    const int level=std::clamp(looting,0,3);
    drop(Block_Types::Prismarine_Shard,roll(1,2)+roll(0,level));
    if(roll(1,100)<=35+level*8)drop(Block_Types::Prismarine_Crystals,1);
}
}
