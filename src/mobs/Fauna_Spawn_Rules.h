#pragma once
#include "mobs/Aquatic_Mob.h"
#include "mobs/Rabbit_Coat.h"
#include "world/generation/World_Generator.h"
namespace Fauna {
inline constexpr Rabbit_Coat::Climate rabbit_climate(Biome_Id b){
    switch(b){
        case Biome_Id::Snowy_Taiga:case Biome_Id::Tundra:case Biome_Id::Ice_Fields:return Rabbit_Coat::Climate::Cold;
        case Biome_Id::Desert:case Biome_Id::Stone_Desert:case Biome_Id::Badlands:return Rabbit_Coat::Climate::Dry;
        default:return Rabbit_Coat::Climate::Temperate;
    }
}
inline bool marine(Biome_Id b){return b==Biome_Id::Ocean||b==Biome_Id::Cold_Ocean||b==Biome_Id::Warm_Ocean||b==Biome_Id::Coral_Reef;}
inline bool fauna_biome(Aquatic::Kind k,Biome_Id b){
    if(k==Aquatic::Kind::Llama)return b==Biome_Id::Mountains||b==Biome_Id::High_Mountains||b==Biome_Id::Plateau||b==Biome_Id::Savanna;
    using K=Aquatic::Kind;
    if(k==K::Rabbit&&rabbit_climate(b)!=Rabbit_Coat::Climate::Temperate)return true;
    if(k==K::Bat)return b!=Biome_Id::Sky&&b!=Biome_Id::Solar&&b!=Biome_Id::Flooded_Underground;
    if(k==K::Sporeback)return b==Biome_Id::Mushroom_Fields;
    if(k==K::SlimeJellyfish)return b==Biome_Id::Slime;
    // Дикие виды имеют отдельные природные ареалы; домашние виды не заменяют их.
    if(k==K::Wolf)return b==Biome_Id::Taiga||b==Biome_Id::Snowy_Taiga||b==Biome_Id::Forest||b==Biome_Id::Aspen_Grove;
    if(k==K::Ocelot)return b==Biome_Id::Jungle;
    if(k==K::CrestedWhistler)return b==Biome_Id::Jungle||b==Biome_Id::Forest||b==Biome_Id::Birch_Forest||b==Biome_Id::Cherry_Grove;
    if(k==K::Jellyfish||k==K::GiantJellyfish||k==K::Squid||k==K::Dolphin)return marine(b);
    if(k==K::Turtle)return marine(b)||b==Biome_Id::Shallow_Water||b==Biome_Id::Beach;
    if(k==K::Fish||k==K::Axolotl){
        if(k==K::Axolotl&&marine(b))return false;
        return b!=Biome_Id::Sky&&b!=Biome_Id::Solar&&b!=Biome_Id::Underground&&b!=Biome_Id::Deep_Underground;
    }
    switch(b){
        case Biome_Id::Plains:case Biome_Id::Forest:case Biome_Id::Birch_Forest:case Biome_Id::Meadow:case Biome_Id::Cherry_Grove:case Biome_Id::Beech_Forest:case Biome_Id::Aspen_Grove:return true;
        case Biome_Id::Taiga:case Biome_Id::Snowy_Taiga:case Biome_Id::Steppe:case Biome_Id::Shrubland:return k!=K::Cat;
        case Biome_Id::Jungle:case Biome_Id::Savanna:return k!=K::Dog;
        default:return false;
    }
}
inline int local_budget(Aquatic::Habitat h,bool ocean){return h==Aquatic::Habitat::Water?(ocean?10:5):h==Aquatic::Habitat::Air?1:h==Aquatic::Habitat::Bird?3:h==Aquatic::Habitat::Cave?4:5;}
inline int allowance(const Aquatic::Stats& s,int population,int local,int same,int budget,bool fish){return std::max(0,std::min({s.school,s.cap-population,budget-local,(fish?4:2)-same}));}
}
