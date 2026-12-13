#pragma once
#include "world/blocks/Block_Types.h"
#include <optional>

namespace Banner_Rules {
inline constexpr uint8_t wall_bit=4u;
inline constexpr unsigned first=844, colors=16, designs=5, last=first+colors*designs-1;
inline constexpr bool is_banner(Block_Types type){
    unsigned id=unsigned(type);return id>=first&&id<=last;
}
inline glm::ivec3 support(uint8_t meta){
    if(!(meta&wall_bit))return {0,-1,0};
    constexpr glm::ivec3 reverse[]={{0,0,1},{-1,0,0},{0,0,-1},{1,0,0}};
    return reverse[meta&3u];
}
inline std::optional<uint8_t> attach(glm::ivec3 normal,uint8_t toward_player,bool solid){
    if(!solid)return {};
    if(normal==glm::ivec3(0,1,0))return uint8_t(toward_player&3u);
    if(normal==glm::ivec3(0,0,-1))return wall_bit|Block_Meta::facing_north;
    if(normal==glm::ivec3(1,0,0))return wall_bit|Block_Meta::facing_east;
    if(normal==glm::ivec3(0,0,1))return wall_bit|Block_Meta::facing_south;
    if(normal==glm::ivec3(-1,0,0))return wall_bit|Block_Meta::facing_west;
    return {};
}
}
