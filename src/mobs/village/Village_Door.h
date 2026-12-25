#pragma once
#include "world/blocks/Block_Types.h"
#include "world/logic/Copper_Gates.h"
#include "utils/configs/Config_World.h"
#include <glm/glm.hpp>
#include <optional>

namespace Village_Door {
inline bool wooden(Block_Types type) noexcept {
    const auto& props=get_block_props(type);
    return props.shape==Block_Shape::Door&&props.effective_tool==Tool_Type::Axe&&Copper_Gates::manually_openable(type);
}
struct Pair {glm::ivec3 lower,upper;Block_Types type;uint8_t low_meta,high_meta;};
template<class World> std::optional<Pair> pair_at(const World& world,glm::ivec3 p) {
    const auto resident=[&](glm::ivec3 q){
        if(q.y<Config::world_min_y||q.y>Config::world_max_y)return false;
        const auto c=world.get_chunk_coords_for_world(q.x,q.y,q.z);
        return world.is_chunk_loaded(c.x,c.y,c.z);
    };
    if(!resident(p))return {};
    const auto type=world.get_block_world(p.x,p.y,p.z);
    if(!wooden(type))return {};
    const auto meta=world.get_block_meta_world(p.x,p.y,p.z);
    const glm::ivec3 low=p-glm::ivec3(0,(meta&8u)?1:0,0),high=low+glm::ivec3(0,1,0);
    if(!resident(low)||!resident(high)||world.get_block_world(low.x,low.y,low.z)!=type||
       world.get_block_world(high.x,high.y,high.z)!=type)return {};
    const auto lm=world.get_block_meta_world(low.x,low.y,low.z),hm=world.get_block_meta_world(high.x,high.y,high.z);
    if((lm&8u)||!(hm&8u)||((lm^hm)&3u))return {};
    return Pair{low,high,type,lm,hm};
}
template<class World> bool set_open(World& world,glm::ivec3 p,bool open) {
    const auto pair=pair_at(world,p);
    if(!pair||(pair->low_meta|pair->high_meta)&Copper_Gates::power_bit)return false;
    const auto changed=[&](uint8_t m){return uint8_t(open?m|Copper_Gates::open_bit:m&~Copper_Gates::open_bit);};
    const auto low=changed(pair->low_meta),high=changed(pair->high_meta);
    if(low==pair->low_meta&&high==pair->high_meta)return false;
    return world.set_block_pair_world(pair->lower,pair->upper,pair->type,low,high);
}
}
