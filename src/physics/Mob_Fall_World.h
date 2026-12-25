#pragma once
#include "physics/Mob_Fall_Landing.h"
#include "physics/Slime_Landing.h"
#include "physics/Bed_Collision.h"
#include "physics/Bed_Landing.h"
#include "world/chunks/Chunk_Manager.h"
#include "entities/effects/Environment_Damage.h"
#include "world/crafting/Hay_Bale.h"

namespace Mob_Fall {
inline bool wet_feet(const Chunk_Manager& world,glm::vec3 feet){
    return Liquid_Physics::point_in_water(world,feet+glm::vec3(0,.05f,0));
}
inline void observe_world(State& state,const Chunk_Manager& world,glm::vec3 feet,float height,bool on_ground){
    const auto wet=Liquid_Physics::sample(world,feet,height);
    const auto cell=glm::ivec3(glm::floor(feet+glm::vec3(0,.01f,0)));
    if(wet.body_in_liquid||(!on_ground&&(!wet.head_resident||
        !Environment_Damage::resident_block(world,cell.x,cell.y,cell.z)||wet_feet(world,feet))))
        state.clear();
    else state.observe(feet.y);
}
inline bool clear_body(const Chunk_Manager& world,glm::vec3 feet,float half,float height){
    for(int x=int(std::floor(feet.x-half+epsilon));x<=int(std::floor(feet.x+half-epsilon));++x)
        for(int z=int(std::floor(feet.z-half+epsilon));z<=int(std::floor(feet.z+half-epsilon));++z)
            for(int y=int(std::floor(feet.y+epsilon));y<=int(std::floor(feet.y+height-epsilon));++y){
                const auto b=Environment_Damage::resident_block(world,x,y,z);
                if(!b||Bed_Collision::solid(world,*b,x,y,z,feet,half,half,height))return false;
            }
    return true;
}
template<class Fits> std::optional<Contact> world_contact(const Chunk_Manager& world,glm::vec3 feet,float target_y,float half,Fits&& fits){
    auto ordinary=contact(feet.x,feet.z,feet.y,target_y,half,[&](int x,int y,int z)->std::optional<Support>{
        const auto b=Environment_Damage::resident_block(world,x,y,z);
        if(!b)return {};
        if(Bed_Mechanics::is_bed(*b)||*b==Block_Types::Soul_Sand||Shallow_Contact::low_soil(*b))return Support::Empty;
        if(*b==Snow_Layers::block)return Snow_Layers::collision_height(world.get_block_meta_world(x,y,z))>=1.f?Support::Solid:Support::Empty;
        if(*b==Block_Types::Slime_Block)return Support::Slime;
        if(*b==Block_Types::Amber_Resin||*b==Hay_Bale::block)return Support::Soft;
        return get_block_props(*b).is_solid?Support::Solid:Support::Empty;
    },fits);
    using Cell=Bed_Landing::Cell;using Kind=Bed_Landing::Kind;
    const auto bed=Bed_Landing::surface(feet.x,feet.z,feet.y,target_y,half,[&](int x,int y,int z)->std::optional<Cell>{
        const auto b=Environment_Damage::resident_block(world,x,y,z);
        if(!b)return {};
        if(Bed_Mechanics::is_bed(*b))return Cell{Kind::Bed,Bed_Collision::top(feet,half,half,{x,y,z},world.get_block_meta_world(x,y,z))};
        return Cell{get_block_props(*b).is_solid?Kind::OtherSolid:Kind::Empty};
    },fits);
    const auto shallow=Shallow_Contact::surface(feet.x,feet.z,feet.y,target_y,half,
        [&](int x,int y,int z)->std::optional<float>{
            const auto b=Environment_Damage::resident_block(world,x,y,z);
            if(!b)return {};
            return Shallow_Contact::height(*b,*b==Snow_Layers::block?world.get_block_meta_world(x,y,z):0);
        },fits);
    if(shallow&&(!ordinary||*shallow>ordinary->surface+epsilon))ordinary=Contact{*shallow,Support::Solid};
    if(bed&&(!ordinary||*bed>ordinary->surface+epsilon))return Contact{*bed-Bed_Landing::epsilon,Support::Bed};
    return ordinary;
}
inline float rebound(Support s,float speed){return s==Support::Slime?Slime_Landing::rebound(speed):s==Support::Bed?Bed_Landing::rebound(speed):0.f;}
// Called on the actual crossed support row, before land() clears peak.
// Worker jobs only record a small event; the world owner decides whether
// the garden edit and crop drops can be committed.
inline void record_farmland(State& state,const Chunk_Manager& world,const Contact& hit,glm::vec3 at,bool heavy,bool immersed){
    if(!heavy||immersed||hit.support!=Support::Solid||!state.peak||
       *state.peak-hit.surface<.6f)return;
    const auto soil=glm::ivec3(glm::floor(at-glm::vec3(0,.05f,0)));
    const auto b=Environment_Damage::resident_block(world,soil.x,soil.y,soil.z);
    if(b&&(*b==Block_Types::Farmland||*b==Block_Types::Farmland_Wet||*b==Block_Types::Wild_Farmland))
        state.pending_farmland=soil;
}
struct Impact {int damage=0;float rebound=0.f;};
inline Impact impact(State& state,const Chunk_Manager& world,const Contact& hit,glm::vec3 at,float height,float speed,bool was_immersed,bool heavy=true){
    if(was_immersed||wet_feet(world,at)||Liquid_Physics::sample(world,at,height).body_in_liquid){
        state.clear();return {};
    }
    record_farmland(state,world,hit,at,heavy,false);
    return {state.land(hit.surface,hit.support),rebound(hit.support,speed)};
}
}
