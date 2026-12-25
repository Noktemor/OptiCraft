#pragma once
#include "world/blocks/Block_Types.h"
#include "world/blocks/Banner_Rules.h"
#include "entities/hostile/Hostile_Kind.h"
#include <algorithm>

namespace Trophy_Head {
inline constexpr Block_Types zombie=Block_Types(1352), skeleton=Block_Types(1353);
inline constexpr bool is_head(Block_Types t) noexcept {return t==zombie||t==skeleton;}
inline constexpr auto wall_bit=Banner_Rules::wall_bit;
inline glm::ivec3 support(uint8_t meta) {return Banner_Rules::support(meta);}
inline std::optional<uint8_t> attach(glm::ivec3 normal,uint8_t toward_player,bool solid) {
    return Banner_Rules::attach(normal,toward_player,solid);
}
inline constexpr Block_Types of(Hostile_Kind kind) noexcept {
    return kind==Hostile_Kind::Zombie?zombie:kind==Hostile_Kind::Skeleton?skeleton:Block_Types::Air;
}
template<class Roll>
Block_Types drop(Hostile_Kind kind,Roll&& roll,int looting,bool player_credit){
    const auto item=of(kind);
    // The game has no charged creeper. Only a rare, player-credited
    // kill of an ordinary zombie or skeleton may award its own trophy.
    if(!player_credit||item==Block_Types::Air)return Block_Types::Air;
    return roll(1,1000)<=25+10*std::clamp(looting,0,3)?item:Block_Types::Air;
}
}
