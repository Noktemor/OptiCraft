#pragma once

#include "world/blocks/Block_Types.h"

namespace Stone_Borer_Nest {
inline constexpr auto block=Block_Types::Infested_Stone;

constexpr Block_Types disguise(Block_Types type) noexcept {
    return type==block?Block_Types::Stone:type;
}

struct Mining {
    Block_Types drop=Block_Types::Air;
    bool release=false;
};

// Only the player's committed break route calls this. Gentle Mining already
// went through the normal harvest and proper pickaxe checks for plain Stone.
constexpr Mining decide(bool survival,bool gentle) noexcept {
    if(!survival)return {};
    if(gentle)return {Block_Types::Stone,false};
    return {Block_Types::Air,true};
}
}
