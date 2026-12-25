#pragma once
#include "physics/Web_Contact.h"
#include "entities/effects/Environment_Damage.h"
#include "world/chunks/Chunk_Manager.h"

namespace Mob_Web_Contact {
inline bool inside(const Chunk_Manager& world,glm::vec3 feet,float height){
    return Web_Contact::inside(int(std::floor(feet.x)),int(std::floor(feet.z)),feet.y,height,
        [&](int x,int y,int z){return Environment_Damage::resident_block(world,x,y,z);});
}
inline float horizontal_factor(const Chunk_Manager& world,glm::vec3 feet,float height){
    return inside(world,feet,height)?Web_Contact::walk_factor:1.f;
}
// Web contact is resolved before ordinary landing. A solid/unknown cell
// stops the downward search so a buried web cannot cancel a real impact.
template<class Fall>
float vertical_delta(const Chunk_Manager& world,glm::vec3 feet,float height,float dt,float& velocity,Fall& fall){
    if(inside(world,feet,height)){
        velocity=Web_Contact::vertical(velocity);
        fall.clear();
        return velocity*dt;
    }
    const float delta=velocity*dt;
    if(delta<0.f){
        const auto caught=Web_Contact::descending_into(int(std::floor(feet.x)),int(std::floor(feet.z)),feet.y,feet.y+delta,
            [&](int x,int y,int z)->std::optional<Block_Types>{
                const auto block=Environment_Damage::resident_block(world,x,y,z);
                if(!block||get_block_props(*block).is_solid)return {};
                return block;
            });
        if(caught){
            velocity=-Web_Contact::downward_speed;
            fall.clear();
            return *caught-feet.y;
        }
    }
    return delta;
}
}
