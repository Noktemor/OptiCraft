#pragma once
#include "world/blocks/Snow_Layers.h"
#include "world/decoration/Snow_Guardian_Trail.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/fluids/Waterlogged.h"
namespace Snowfall {
using B=Block_Types;
inline constexpr unsigned cadence=30; // fixed simulation steps
inline constexpr int side=17;
inline glm::ivec2 sample(uint64_t tick,glm::ivec3 center)noexcept{
    // Full 17x17 traversal with a coprime stride, no RNG or world allocation.
    const unsigned k=unsigned((tick/cadence)%(side*side))*73u%(side*side);
    return {center.x+int(k%side)-side/2,center.z+int(k/side)-side/2};
}
inline bool try_column(Chunk_Manager& w,int x,int z,int lo,int hi,bool deposit=true,bool freeze=false){
    if(!w.block_light_stable_for_simulation())return false;
    bool solid=false,snow=false;
    const auto y=w.rain_visual_floor(x,z,lo,hi,&solid,&snow);
    if(!y||!snow||*y<=Config::world_min_y||*y>Config::world_max_y)return false;
    const glm::ivec3 p{x,*y,z};
    const auto read=[&](glm::ivec3 q)->std::optional<B>{
        const auto c=w.get_chunk_coords_for_world(q.x,q.y,q.z);
        if(!w.is_chunk_loaded(c.x,c.y,c.z))return {};
        return w.get_block_world(q.x,q.y,q.z);
    };
    if(!solid){
        if(!freeze)return false;
        const auto water=p-glm::ivec3(0,1,0);
        // Only pure source water exposed at the surface, never flowing or
        // waterlogged vegetation. Require a known non-water edge and air above.
        if(read(p)!=B::Air||read(water)!=B::Water||
           w.get_block_meta_world(water.x,water.y,water.z)!=0||
           (w.get_packed_light_world(water.x,water.y,water.z)&15u)>=10u)return false;
        bool edge=false;
        for(const auto d:{glm::ivec3(1,0,0),glm::ivec3(-1,0,0),glm::ivec3(0,0,1),glm::ivec3(0,0,-1)}){
            const auto b=read(water+d);
            if(!b)continue;
            const auto meta=w.get_block_meta_world(water.x+d.x,water.y,water.z+d.z);
            if(Waterlogged::medium(*b)!=B::Water&&!Waterlogged::wet(get_block_props(*b).shape,meta)){edge=true;break;}
        }
        return edge&&w.set_plant_block_world(water,B::Ice,0);
    }
    if(!deposit)return false;
    if((w.get_packed_light_world(x,*y,z)&15u)>=12u)return false;
    return Snow_Guardian_Trail::try_place(p,Snow_Layers::block,read,
        [&](glm::ivec3 q,B b){return w.set_plant_block_world(q,b,0);});
}
inline bool tick(Chunk_Manager& world,uint64_t tick,bool precipitating,glm::ivec3 center){
    if(tick%cadence)return false;
    const auto* generator=world.world_generator();
    if(!generator||!generator->get_dimension().has_sky_light||
       generator->get_dimension().terrain==Terrain_Mode::Void)return false;
    const auto p=sample(tick,center);
    // Do not freeze water around the player's current body. The shared
    // bounded column scan handles freezing in clear weather too.
    const bool freeze=std::abs(p.x-center.x)>1||std::abs(p.y-center.z)>1;
    return try_column(world,p.x,p.y,center.y-10,center.y+13,precipitating,freeze);
}
}
