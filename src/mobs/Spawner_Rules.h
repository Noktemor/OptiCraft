#pragma once
#include "world/blocks/Block_Types.h"
#include "entities/animals/Passive_Kind.h"
#include "entities/animals/Equine_Kind.h"
#include "entities/hostile/Hostile_Kind.h"
#include "mobs/Aquatic_Kind.h"
#include "mobs/Fauna_Egg_Items.h"
#include <array>
#include <cstdint>
namespace Spawner_Rules {
using B=Block_Types;
template<class Roll> constexpr int mining_experience(Roll&& roll){return 15+roll(0,14)+roll(0,14);}
inline constexpr unsigned initial_ticks=20,min_success_ticks=200,max_success_ticks=799,retry_ticks=40,local_cap=6,burst_count=4;
enum class Owner : uint8_t { Pig, Passive, Horse, Hostile, Fauna };
struct Species {B egg;Owner owner;unsigned kind;};
// One admitted-species table is used by configuration, save validation and
// the real owner. Story bosses and the separate village owner are excluded.
inline constexpr std::array species{
    Species{B::Pig_Spawn_Egg,Owner::Pig,0},
    Species{B::Cow_Spawn_Egg,Owner::Passive,unsigned(Passive_Kind::Cow)},
    Species{B::Sheep_Spawn_Egg,Owner::Passive,unsigned(Passive_Kind::Sheep)},
    Species{B::Chicken_Spawn_Egg,Owner::Passive,unsigned(Passive_Kind::Chicken)},
    Species{B::Zombie_Spawn_Egg,Owner::Hostile,unsigned(Hostile_Kind::Zombie)},
    Species{B::Skeleton_Spawn_Egg,Owner::Hostile,unsigned(Hostile_Kind::Skeleton)},
    Species{B::Spider_Spawn_Egg,Owner::Hostile,unsigned(Hostile_Kind::Spider)},
    Species{B::Witch_Spawn_Egg,Owner::Hostile,unsigned(Hostile_Kind::Witch)},
    Species{B::Slime_Spawn_Egg,Owner::Hostile,unsigned(Hostile_Kind::Slime)},
    Species{B::Horse_Spawn_Egg,Owner::Horse,unsigned(Equine::Kind::Horse)},
    Species{B::Pack_Donkey_Spawn_Egg,Owner::Horse,unsigned(Equine::Kind::Donkey)},
    Species{Fauna_Egg_Items::wolf,Owner::Fauna,unsigned(Aquatic::Kind::Wolf)},
    Species{Fauna_Egg_Items::ocelot,Owner::Fauna,unsigned(Aquatic::Kind::Ocelot)},
    Species{Fauna_Egg_Items::rabbit,Owner::Fauna,unsigned(Aquatic::Kind::Rabbit)},
    Species{Fauna_Egg_Items::squid,Owner::Fauna,unsigned(Aquatic::Kind::Squid)},
    Species{Fauna_Egg_Items::llama,Owner::Fauna,unsigned(Aquatic::Kind::Llama)},
    Species{B::Bat_Spawn_Egg,Owner::Fauna,unsigned(Aquatic::Kind::Bat)},
    Species{B::Crested_Whistler_Spawn_Egg,Owner::Fauna,unsigned(Aquatic::Kind::CrestedWhistler)}
};
inline constexpr const Species* find(B egg){for(const auto& s:species)if(s.egg==egg)return &s;return nullptr;}
inline constexpr bool supports(B egg){return find(egg)!=nullptr;}
inline constexpr bool hostile(B egg){const auto* s=find(egg);return s&&s->owner==Owner::Hostile;}
inline constexpr bool dark(uint8_t packed){return (packed&15u)<=7&&(packed>>4)<=7;}
inline constexpr bool active(float distance_squared){return distance_squared>=0.f&&distance_squared<=256.f;}
// An attempt searches the bounded candidate set and checks all real owners.
// If that search fails, repeating it immediately cannot open another cell.
template<class Spawn,class Roll> unsigned tick(B egg,uint16_t& ticks,bool observer,Spawn&& spawn,Roll&& roll){
    if(!observer||!supports(egg))return 0;
    if(ticks&&--ticks)return 0;
    unsigned admitted=0;
    while(admitted<burst_count&&spawn())++admitted;
    ticks=admitted?uint16_t(roll(min_success_ticks,max_success_ticks)):retry_ticks;
    return admitted;
}
}
