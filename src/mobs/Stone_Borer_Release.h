#pragma once
#include "world/blocks/Block_Types.h"

namespace Stone_Borer_Release {
inline constexpr unsigned active_hostile_cap=128;
inline constexpr unsigned local_cap=8;
inline constexpr float local_radius=20.f;
enum class Cell_Status { Skip, Retry, Ready };

// No scanning or generation. Both reads are resident-only callbacks from
// the simulation owner. Only exact Air above a complete, dry solid cell
// qualifies: no unsafe fall onto a lower, shaped, or liquid support.
template<class Read,class Properties>
Cell_Status check_cell(glm::ivec3 origin,Read&& read,Properties&& properties){
    if(origin.y<=Config::world_min_y||origin.y>Config::world_max_y||
       origin.x<-8'000'000||origin.x>8'000'000||origin.z<-8'000'000||origin.z>8'000'000)
        return Cell_Status::Skip;
    const auto cell=read(origin);
    if(!cell)return Cell_Status::Retry;
    if(*cell!=Block_Types::Air)return Cell_Status::Skip;
    const auto ground=read(origin-glm::ivec3(0,1,0));
    if(!ground)return Cell_Status::Retry;
    const auto& p=properties(*ground);
    return p.is_solid&&p.state==Block_State::Solid&&p.mesh_type==Block_Mesh_Type::Solid&&
        p.shape==Block_Shape::None?Cell_Status::Ready:Cell_Status::Skip;
}
}
