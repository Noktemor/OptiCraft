#pragma once
#include "world/blocks/Block_Types.h"
#include <algorithm>
#include <cstdint>
#include <cstddef>
namespace Pets {
inline constexpr unsigned love_ticks=600, cooldown_ticks=6000, grow_ticks=24000, bite_ticks=20;
inline constexpr unsigned wild_budget=64;
inline bool can_add(bool persistent, std::size_t wild_count) { return persistent || wild_count < wild_budget; }
struct State {
    bool tamed=false, sitting=false;
    unsigned love=0, cooldown=0, baby=0, bite=0;
    bool can_breed() const {return !baby&&!love&&!cooldown&&!sitting;}
    void tick(){for(auto p:{&love,&cooldown,&baby,&bite})if(*p)--*p;}
    void bred(){love=0;cooldown=cooldown_ticks;}
};
inline bool meat(Block_Types b){using B=Block_Types;return b==B::Raw_Porkchop||b==B::Cooked_Porkchop||b==B::Raw_Beef||b==B::Cooked_Beef||b==B::Raw_Chicken||b==B::Cooked_Chicken||b==B::Raw_Rabbit||b==B::Cooked_Rabbit||b==B::Raw_Mutton||b==B::Cooked_Mutton||b==B::Raw_Horse_Meat||b==B::Cooked_Horse_Meat||b==B::Rotten_Flesh;}
inline int meat_health(Block_Types b){return meat(b)?std::max(1,get_block_props(b).food_points):0;}
enum class Feed { None, Tame, Heal, Breed };
inline Feed action(bool tamable,bool tame_food,bool breed_food,const State& s,bool injured){
    if(tamable&&!s.tamed)return tame_food&&!s.baby?Feed::Tame:Feed::None;
    if(!breed_food)return Feed::None;
    if(tamable&&injured)return Feed::Heal;
    return s.can_breed()?Feed::Breed:Feed::None;
}
inline bool may_pair(const State& a,const State& b){return a.love&&b.love&&!a.baby&&!b.baby&&!a.sitting&&!b.sitting&&!a.cooldown&&!b.cooldown&&a.tamed==b.tamed;}
}
