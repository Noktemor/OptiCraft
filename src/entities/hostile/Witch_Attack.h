#pragma once
#include "world/blocks/Block_Types.h"
namespace Witch_Attack {
using B=Block_Types;
// Use the current target state at emission rather than firing a fixed potion.
struct Target {float distance2=0.f;int health=20;bool slowed=false,poisoned=false,weakened=false;};
inline constexpr B select(Target t){
    if(t.distance2>=36.f&&!t.slowed)return B::Potion_Slowness;
    if(t.health>=8&&!t.poisoned)return B::Potion_Poison;
    if(t.distance2<=9.f&&!t.weakened)return B::Weakness_Splash;
    return B::Harming_Splash;
}
}
