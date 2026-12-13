#pragma once
#include "world/blocks/Block_Types.h"
#include <array>
#include <algorithm>
#include <optional>
#include <span>
#include <glm/vec3.hpp>

namespace Golem_Assembly {
enum class Kind { Iron, Snow };
struct Pattern {
    std::array<glm::ivec3,4> iron;
    glm::ivec3 foot;
    Kind kind=Kind::Iron;
    std::span<const glm::ivec3> blocks() const {return {iron.data(),kind==Kind::Snow?2u:4u};}
};
template<class Read>
std::optional<Pattern> match(glm::ivec3 head,Read&& read) {
    using B=Block_Types;
    const auto torso=head-glm::ivec3(0,1,0),foot=head-glm::ivec3(0,2,0);
    if(read(head)!=B::Air)return {};
    const auto upper=read(torso),lower=read(foot);
    if(upper==B::Snow_Block&&lower==B::Snow_Block)return Pattern{{foot,torso},foot,Kind::Snow};
    if(upper!=B::Iron_Block||lower!=B::Iron_Block)return {};
    for(const auto arm:{glm::ivec3(1,0,0),glm::ivec3(0,0,1)}){
        if(read(torso-arm)==B::Iron_Block&&read(torso+arm)==B::Iron_Block)
            return Pattern{{foot,torso,torso-arm,torso+arm},foot};
    }
    return {};
}
template<class Read,class Floor,class Occupied>
bool room(const Pattern& shape,Read&& read,Floor&& floor,Occupied&& occupied) {
    const auto below=read(shape.foot-glm::ivec3(0,1,0));
    if(!below||!floor(*below))return false;
    // The narrow guardian fits one column, but placing its head still needs
    // the top cell. Iron extends into neighboring columns.
    const int radius=shape.kind==Kind::Snow?0:1;
    const auto inputs=shape.blocks();
    for(int dy=0;dy<3;++dy)for(int dz=-radius;dz<=radius;++dz)for(int dx=-radius;dx<=radius;++dx){
        const auto p=shape.foot+glm::ivec3(dx,dy,dz);
        if(occupied(p))return false;
        if(std::find(inputs.begin(),inputs.end(),p)!=inputs.end())continue;
        if(read(p)!=Block_Types::Air)return false;
    }
    return true;
}
constexpr bool can_target_builder(bool player_built) noexcept {return !player_built;}
}
