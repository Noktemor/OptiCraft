#pragma once
#include "world/blocks/Wall_Vine.h"
#include <glm/vec3.hpp>
#include <array>
#include <optional>

namespace Ladder_Mount {
// Metadata points from the ladder cell toward its wall.
inline constexpr std::array<glm::ivec3,4> directions={{{0,0,-1},{1,0,0},{0,0,1},{-1,0,0}}};
inline glm::ivec3 offset(uint8_t facing) noexcept{return directions[facing&3u];}
inline bool ladder(Block_Types type){return get_block_props(type).shape==Block_Shape::Ladder;}
inline bool supports(Block_Types type){
    const auto& props=get_block_props(type);
    return props.is_solid&&props.shape==Block_Shape::None;
}
enum class State {Unknown,Missing,Supported};
template<class Read>
State state(glm::ivec3 cell,uint8_t facing,Read&& read,Block_Types type=Block_Types::Air){
    const auto wall=read(cell+offset(facing));
    if(wall&&supports(*wall))return State::Supported;
    if(type==Wall_Vine::block){
        const auto above=read(cell+glm::ivec3(0,1,0));
        if(above&&*above==Wall_Vine::block)return State::Supported;
        return !wall||!above?State::Unknown:State::Missing;
    }
    return !wall?State::Unknown:State::Missing;
}
}
