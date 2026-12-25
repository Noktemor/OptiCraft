#pragma once
#include "entities/effects/Environment_Damage.h"
#include <glm/glm.hpp>
#include <cmath>

namespace Suffocation {
inline constexpr unsigned player_period=10; // two ordinary one-HP pulses per second
inline constexpr int mob_damage_per_second=2;
inline bool full_opaque(Block_Types type){
    using B=Block_Types;
    if(type==B::Air||type==B::Cactus||type==B::Soul_Sand||shared_chest_block(type)||
       type==B::Farmland||type==B::Farmland_Wet||type==B::Wild_Farmland||
       type==B::Anvil||type==B::Chipped_Anvil||type==B::Damaged_Anvil||
       type==B::Enchanting_Table_I||type==B::Enchanting_Table_II||type==B::Enchanting_Table_III||
       type==B::Enchanting_Table_IV||type==B::End_Portal_Frame||type==B::End_Portal_Frame_Filled)return false;
    const auto& p=get_block_props(type);
    return p.is_solid&&p.is_opaque&&!p.is_item&&p.shape==Block_Shape::None&&
           p.mesh_type==Block_Mesh_Type::Solid&&p.state==Block_State::Solid;
}
// A thin section through the eyes, narrower than the body collision box.
// Merely touching a wall or a floor does not obstruct breathing.
template<class Read> bool head(glm::vec3 eye,float body_radius,Read&& read){
    if(!std::isfinite(body_radius)||body_radius<=0.f||body_radius>8.f)return false;
    for(int i=0;i<3;++i)if(!std::isfinite(eye[i]))return false;
    const glm::vec3 extent(body_radius*.8f,.05f,body_radius*.8f);
    const glm::ivec3 lo(glm::floor(eye-extent)),hi=glm::ivec3(glm::ceil(eye+extent))-glm::ivec3(1);
    for(int y=lo.y;y<=hi.y;++y)for(int z=lo.z;z<=hi.z;++z)for(int x=lo.x;x<=hi.x;++x){
        auto b=read(x,y,z);if(b&&full_opaque(*b))return true;
    }
    return false;
}
inline bool resident_head(const Chunk_Manager& chunks,glm::vec3 eye,float body_radius){
    return head(eye,body_radius,[&](int x,int y,int z){return Environment_Damage::resident_block(chunks,x,y,z);});
}
inline int mob(const Chunk_Manager& chunks,glm::vec3 feet,float radius,float height){
    if(!std::isfinite(height)||height<=0.f)return 0;
    return resident_head(chunks,feet+glm::vec3(0,height*.9f,0),radius)?mob_damage_per_second:0;
}
}
