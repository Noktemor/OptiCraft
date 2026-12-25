#pragma once
#include "mobs/Mob.h"
#include "world/chunks/Chunk_Manager.h"
#include "entities/animals/Breeding.h"
#include <algorithm>
#include <cmath>

namespace Boat_Growth {
struct Box {glm::ivec3 lo,hi;};
inline Box extent(glm::vec3 feet,float radius,float height,float scale){
    const auto r=radius*scale;
    return {glm::ivec3(glm::floor(feet-glm::vec3(r,0,r))),
            glm::ivec3(glm::floor(feet+glm::vec3(r,height*scale,r)-glm::vec3(.001f)))};
}
template<class Read>
bool expand(glm::vec3 feet,float radius,float height,float before,float after,Read&& clear){
    if(after<=before)return true;
    const auto old=extent(feet,radius,height,before),next=extent(feet,radius,height,after);
    if(next.lo==old.lo&&next.hi==old.hi)return true; // no additional voxel touched
    for(int y=next.lo.y;y<=next.hi.y;++y)for(int z=next.lo.z;z<=next.hi.z;++z)for(int x=next.lo.x;x<=next.hi.x;++x){
        if(x>=old.lo.x&&x<=old.hi.x&&y>=old.lo.y&&y<=old.hi.y&&z>=old.lo.z&&z<=old.hi.z)continue;
        if(!clear(glm::ivec3(x,y,z)))return false;
    }
    return true;
}
inline bool model_can_expand(const Mob& model,float width,float height,float target,const Chunk_Manager& world){
    if(target<=model.get_scale())return true;
    float radius=width*.5f;glm::vec3 lo,hi;
    if(model.get_local_bounds(lo,hi)){
        radius=std::max(radius,std::max({std::abs(lo.x),std::abs(hi.x),std::abs(lo.z),std::abs(hi.z)}));
        height=std::max(height,hi.y);
    }
    return expand(model.get_position(),radius,height,model.get_scale(),target,[&](glm::ivec3 p){
        const auto c=world.get_chunk_coords_for_world(p.x,p.y,p.z);
        if(!world.is_chunk_loaded(c.x,c.y,c.z))return false;
        const auto b=world.get_block_world(p.x,p.y,p.z);
        return !get_block_props(b).is_solid&&b!=Block_Types::Lava&&b!=Block_Types::Fire;
    });
}
inline void freeze_at_visible_size(Breeding_State& state,float scale){
    if(scale<1.f)state.grow_left=std::clamp(2.f*(1.f-scale)*Config::animal_baby_grow_seconds,.01f,Config::animal_baby_grow_seconds);
}
}
