#pragma once
#include "core/game/Difficulty_Rules.h"
#include "world/blocks/Block_Types.h"
#include <algorithm>
namespace Zombie_Weapon {
using B=Block_Types;
inline constexpr B iron_shovel=B(94),iron_sword=B(95);
constexpr bool supported(B item)noexcept{
    switch(unsigned(item)){
        case 84:case 85:case 89:case 90:case 94:case 95:case 99:case 100:case 1329:case 1330:return true;
        default:return false;
    }
}
constexpr B natural(unsigned percent_roll,unsigned variant,int difficulty)noexcept{
    if(Difficulty_Rules::is_peaceful(difficulty)||percent_roll>=(difficulty==Difficulty_Rules::hard?5u:1u))return B::Air;
    return variant%3u==0u?iron_sword:iron_shovel;
}
constexpr const char* model(B item)noexcept{
    switch(unsigned(item)){
        case 84:return "assets/items/held_wooden_shovel.glb";case 85:return "assets/items/held_wooden_sword.glb";
        case 89:return "assets/items/held_stone_shovel.glb";case 90:return "assets/items/held_stone_sword.glb";
        case 94:return "assets/items/held_iron_shovel.glb";case 95:return "assets/items/held_iron_sword.glb";
        case 99:return "assets/items/held_diamond_shovel.glb";case 100:return "assets/items/held_diamond_sword.glb";
        case 1329:return "assets/items/held_gold_shovel.glb";case 1330:return "assets/items/held_gold_sword.glb";
        default:return nullptr;
    }
}
constexpr bool natural_drop(unsigned roll,int looting)noexcept{
    return roll<850u+100u*unsigned(std::clamp(looting,0,3));
}
inline float damage(float base,B item,int sharpness=0){
    if(!supported(item))return base;
    return base+std::max(0.f,get_block_props(item).attack_damage-1.f)+.75f*float(std::max(0,sharpness));
}
}
