#pragma once
#include "world/blocks/Block_Types.h"
#include <algorithm>
#include <cmath>

namespace Pressure_Plate {
enum class Kind : uint8_t {Living,Everything,Light,Heavy};
struct Probe {glm::ivec3 cell;Kind kind;bool thread=false;};
inline bool is(Block_Types t){return get_block_props(t).shape==Block_Shape::PressurePlate;}
inline constexpr Kind kind(Block_Types t){
    switch(unsigned(t)){
        case 405u: case 407u: return Kind::Living; // stone / cobblestone
        case 428u: return Kind::Heavy; // iron
        case 432u: return Kind::Light; // gold
        default: return Kind::Everything; // wood, copper
    }
}
inline constexpr unsigned interval(Kind k){return k==Kind::Light||k==Kind::Heavy?10u:20u;}
inline constexpr uint8_t level(Kind k,unsigned living,unsigned all) {
    switch(k){
        case Kind::Living:return living?15u:0u;
        case Kind::Everything:return all?15u:0u;
        case Kind::Light:return uint8_t(std::min(all,15u));
        case Kind::Heavy:return uint8_t((std::min(all,150u)+9u)/10u);
    }
    return 0;
}
inline constexpr uint8_t stored(uint8_t meta){return meta>>4u;}
inline constexpr uint8_t apply(uint8_t meta,uint8_t value){
    return uint8_t((meta&11u)|(std::min<uint8_t>(value,15u)<<4u)|(value?4u:0u));
}
inline bool overlaps(glm::ivec3 cell,glm::vec3 feet,float radius,float inset,float top){
    radius=std::clamp(radius,.01f,4.f);
    return feet.y-float(cell.y)<=top&&
        feet.x-radius<cell.x+1.f-inset&&feet.x+radius>cell.x+inset&&
        feet.z-radius<cell.z+1.f-inset&&feet.z+radius>cell.z+inset;
}

// A body's feet can straddle a cell edge. Use the inner trigger area,
// not the visually wider plate mesh or the center cell alone.
template<class Visitor>
void contacts(glm::vec3 feet,float radius,Visitor&& visit,float inset=.125f){
    if(!std::isfinite(feet.x)||!std::isfinite(feet.y)||!std::isfinite(feet.z)||
       !std::isfinite(radius)||std::abs(feet.x)>16'000'000.f||std::abs(feet.z)>16'000'000.f||
       std::abs(feet.y)>4096.f)return;
    radius=std::clamp(radius,.01f,4.f);
    const int y=int(std::floor(feet.y+.0125f));
    if(feet.y-float(y)>.25f)return;
    const float x0=feet.x-radius,x1=feet.x+radius,z0=feet.z-radius,z1=feet.z+radius;
    for(int z=int(std::floor(z0));z<=int(std::floor(z1));++z){
        if(z0>=z+1.f-inset||z1<=z+inset)continue;
        for(int x=int(std::floor(x0));x<=int(std::floor(x1));++x)
            if(x0<x+1.f-inset&&x1>x+inset)visit(glm::ivec3(x,y,z));
    }
}
}
