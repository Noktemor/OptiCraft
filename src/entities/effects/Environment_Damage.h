#pragma once
#include "entities/effects/Status_Effects.h"
#include "physics/Liquid_Physics.h"
#include "world/fluids/Waterlogged.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <optional>
class Chunk_Manager;
namespace Environment_Damage {
// Shared per-second contact damage. Fire resistance cancels both hazards;
// ordinary resistance is applied by the entity's damage receiver exactly once.
inline int heat(Block_Types b){return b==Block_Types::Lava?4:b==Block_Types::Fire?1:0;}
template<class Read> int contact(glm::vec3 feet,float height,bool immune,Read&& read){
    if(immune||height<=0.f||!std::isfinite(height))return 0;
    const int x=int(std::floor(feet.x)),z=int(std::floor(feet.z));
    const int lo=int(std::floor(feet.y+.01f)),hi=int(std::floor(feet.y+std::max(.01f,height-.01f)));
    int damage=0;
    for(int y=lo;y<=hi;++y){auto b=read(x,y,z);if(b)damage=std::max(damage,heat(*b));if(damage==4)break;}
    return damage;
}
// Voxel overlap of the physical body, not just its central column. Touching a
// cell boundary without overlap does not count; a missing cell is not a hazard.
template<class Read> int contact_box(glm::vec3 lo,glm::vec3 hi,bool immune,Read&& read){
    if(immune)return 0;
    for(int i=0;i<3;++i)if(!std::isfinite(lo[i])||!std::isfinite(hi[i])||hi[i]<=lo[i])return 0;
    const glm::ivec3 a(glm::floor(lo));
    const glm::ivec3 b=glm::ivec3(glm::ceil(hi))-glm::ivec3(1);
    int damage=0;
    for(int y=a.y;y<=b.y;++y)for(int z=a.z;z<=b.z;++z)for(int x=a.x;x<=b.x;++x){
        const auto cell=read(x,y,z);if(cell)damage=std::max(damage,heat(*cell));if(damage==4)return damage;
    }
    return damage;
}
inline glm::vec3 body_min(glm::vec3 feet,float radius){return feet-glm::vec3(radius,0,radius);}
inline glm::vec3 body_max(glm::vec3 feet,float radius,float height){return feet+glm::vec3(radius,height,radius);}
std::optional<Block_Types> resident_block(const Chunk_Manager&,int,int,int);
// Shared real waterline (incl. waterlogged shapes) and roof/biome-aware rain.
bool doused(Chunk_Manager&,glm::vec3 feet,float height,bool rainy);
inline float drowning(Liquid_Physics::Breath& breath,float dt,std::optional<Block_Types> head,const Status_Effects& effects){
    if(!head||dt<=0.f)return 0.f;
    const bool wet=Waterlogged::medium(*head)==Block_Types::Water&&!effects.has(Status_Effect::Water_Breathing);
    return float(breath.tick(dt,wet,Config::breath_max_seconds))*Config::drown_damage*effects.damage_factor();
}
inline float drowning(const Chunk_Manager& chunks,Liquid_Physics::Breath& breath,glm::vec3 feet,float height,float dt,const Status_Effects& effects){
    const glm::ivec3 head(glm::floor(feet+glm::vec3(0,height*.9f,0)));
    return drowning(breath,dt,resident_block(chunks,head.x,head.y,head.z),effects);
}
inline int contact_box(const Chunk_Manager& chunks,glm::vec3 lo,glm::vec3 hi,const Status_Effects& effects){
    return contact_box(lo,hi,effects.has(Status_Effect::Fire_Resistance),[&](int x,int y,int z){return resident_block(chunks,x,y,z);});
}
inline int contact_body(const Chunk_Manager& chunks,glm::vec3 feet,float radius,float height,const Status_Effects& effects){
    return contact_box(chunks,body_min(feet,radius),body_max(feet,radius,height),effects);
}
inline int contact(const Chunk_Manager& chunks,glm::vec3 feet,float height,const Status_Effects& effects){
    return contact(feet,height,effects.has(Status_Effect::Fire_Resistance),[&](int x,int y,int z){return resident_block(chunks,x,y,z);});
}
}
