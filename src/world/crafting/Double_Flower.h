#pragma once
#include "world/crafting/Soil_Blocks.h"
#include <glm/vec3.hpp>
#include <optional>
namespace Double_Flower {
using B=Block_Types;
inline constexpr B sunflower=B(1294),peony=B(1296),rose_bush=B(1298);
inline constexpr B long_grass=B(1322),large_fern=B(1324);
inline constexpr bool grass_part(B b) noexcept{return unsigned(b)>=1322u&&unsigned(b)<=1325u;}
inline constexpr bool part(B b) noexcept{return (unsigned(b)>=1294u&&unsigned(b)<=1299u)||grass_part(b);}
inline constexpr B grown_from(B b) noexcept{
    return b==B::Tall_Grass||b==B(29)?long_grass:b==B::Fern?large_fern:B::Air;
}
inline constexpr B small_plant(B b) noexcept{
    return !grass_part(b)?B::Air:unsigned(b)<1324u?B::Tall_Grass:B::Fern;
}
inline constexpr bool upper(B b) noexcept{return part(b)&&(unsigned(b)&1u);}
inline constexpr bool lower(B b) noexcept{return part(b)&&!upper(b);}
inline constexpr B item(B b) noexcept{return part(b)?B(unsigned(b)&~1u):B::Air;}
inline constexpr B other(B b) noexcept{return part(b)?B(unsigned(b)^1u):B::Air;}
inline glm::ivec3 base(glm::ivec3 p,B b) noexcept{return upper(b)?p-glm::ivec3(0,1,0):p;}
inline glm::ivec3 companion(glm::ivec3 p,B b) noexcept{return p+glm::ivec3(0,upper(b)?-1:1,0);}
inline constexpr bool soil(B b) noexcept{
    return b==B::Grass||b==B::Dirt||b==Soil_Blocks::coarse_dirt||b==Soil_Blocks::podzol;
}
inline constexpr bool possible_soil(B b) noexcept{
    return soil(b)||b==B::Farmland||b==B::Farmland_Wet||b==B::Wild_Farmland;
}
inline constexpr bool soil_for(B plant,B ground) noexcept{
    return grass_part(plant)?possible_soil(ground):soil(ground);
}
template<class Read>
bool intact(glm::ivec3 p,B b,Read&& read){
    if(!part(b))return false;
    const auto bottom=base(p,b);
    const auto lo=read(bottom),hi=read(bottom+glm::ivec3(0,1,0)),ground=read(bottom-glm::ivec3(0,1,0));
    return lo==item(b)&&hi==other(item(b))&&ground&&soil_for(b,*ground);
}
}
