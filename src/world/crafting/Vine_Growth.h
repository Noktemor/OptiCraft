#pragma once
#include "world/blocks/Ladder_Mount.h"

namespace Vine_Growth {
inline constexpr int max_length=12,local_limit=5;
struct Wall_Spread {glm::ivec3 cell{};uint8_t facing=0;};
// Retain the project's single-face geometry: extend along the same real
// wall, not onto unsupported air or a different/unknown wall.
template<class Read,class Meta>
std::optional<Wall_Spread> wall_target(glm::ivec3 p,unsigned direction,Read&& read,Meta&& meta){
    if(direction>2||read(p)!=Wall_Vine::block)return {};
    const uint8_t facing=meta(p)&3u;
    const auto wall=Ladder_Mount::offset(facing);
    const auto source=read(p+wall);
    if(!source||!Ladder_Mount::supports(*source))return {};
    const glm::ivec3 tangent(wall.z,0,-wall.x);
    const auto q=p+(direction==0?glm::ivec3(0,1,0):direction==1?tangent:-tangent);
    const auto target_wall=read(q+wall);
    if(read(q)!=Block_Types::Air||!target_wall||!Ladder_Mount::supports(*target_wall))return {};
    return Wall_Spread{q,facing};
}
template<class Read>
bool sparse_neighborhood(glm::ivec3 p,Read&& read){
    int count=0;
    for(int dy=-1;dy<=1;++dy)for(int dz=-4;dz<=4;++dz)for(int dx=-4;dx<=4;++dx){
        const auto b=read(p+glm::ivec3(dx,dy,dz));
        if(!b)return false; // cannot prove density in an unavailable section
        if(*b==Wall_Vine::block&&++count>=local_limit)return false;
    }
    return true;
}

// Only exact resident reads; an unknown cell postpones a candidate. The
// chain must have a known wall anchor, and its new cell must still be air.
template<class Read,class Meta>
std::optional<uint8_t> downward(glm::ivec3 tip,Read&& read,Meta&& meta){
    const glm::ivec3 up(0,1,0);
    if(read(tip)!=Wall_Vine::block||read(tip-up)!=Block_Types::Air)return {};
    bool anchored=false;
    for(int len=0;len<max_length;++len){
        const auto p=tip+len*up;
        const auto b=read(p);
        if(!b)return {};
        if(*b!=Wall_Vine::block)
            return anchored?std::optional<uint8_t>(meta(tip)&3u):std::nullopt;
        const auto wall=read(p+Ladder_Mount::offset(meta(p)));
        anchored|=wall&&Ladder_Mount::supports(*wall);
    }
    return {}; // already at or beyond the growth cap
}
}
