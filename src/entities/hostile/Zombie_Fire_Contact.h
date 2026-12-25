#pragma once
#include "core/game/Difficulty_Rules.h"
namespace Zombie_Fire_Contact {
constexpr unsigned chance(int difficulty) noexcept {
    switch(Difficulty_Rules::clamp(difficulty)){
        case Difficulty_Rules::easy:return 10;
        case Difficulty_Rules::normal:return 20;
        case Difficulty_Rules::hard:return 30;
        default:return 0;
    }
}
constexpr bool eligible(bool zombie,bool melee,bool burning,bool unarmed,int difficulty,unsigned roll) noexcept {
    return zombie&&melee&&burning&&unarmed&&roll<chance(difficulty);
}
constexpr bool landed(bool tagged,bool alive,int before,int after,unsigned absorption_before,unsigned absorption_after,bool resistant) noexcept {
    return tagged&&alive&&!resistant&&(after<before||absorption_after<absorption_before);
}
}
