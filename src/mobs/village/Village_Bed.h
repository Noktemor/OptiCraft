#pragma once
#include "world/blocks/Bed_Mechanics.h"
#include "utils/configs/Config_World.h"
#include <glm/glm.hpp>

namespace Village_Bed {
enum class Status {Unknown,Invalid,Valid};
struct Probe {Status status;glm::ivec3 foot{};};
template<class World> Probe probe(const World& world,glm::ivec3 p) {
    const auto in_world=[](glm::ivec3 q){return q.y>=Config::world_min_y&&q.y<=Config::world_max_y;};
    const auto resident=[&](glm::ivec3 q){
        const auto c=world.get_chunk_coords_for_world(q.x,q.y,q.z);
        return world.is_chunk_loaded(c.x,c.y,c.z);
    };
    if(!in_world(p))return {Status::Invalid};
    if(!resident(p))return {Status::Unknown};
    const auto type=world.get_block_world(p.x,p.y,p.z);
    if(!Bed_Mechanics::is_bed(type))return {Status::Invalid};
    const auto meta=world.get_block_meta_world(p.x,p.y,p.z);
    const auto other=Bed_Mechanics::companion(p,meta);
    if(!in_world(other))return {Status::Invalid};
    if(!resident(other))return {Status::Unknown};
    if(world.get_block_world(other.x,other.y,other.z)!=type||
       !Bed_Mechanics::paired(meta,world.get_block_meta_world(other.x,other.y,other.z)))return {Status::Invalid};
    return {Status::Valid,Bed_Mechanics::is_head(meta)?other:p};
}
}
