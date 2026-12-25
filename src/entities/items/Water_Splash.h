#pragma once
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <array>

namespace Water_Splash {
inline constexpr auto item=static_cast<Block_Types>(1354);
inline constexpr float radius=4.f;
// The projectile stops immediately outside the hit surface. Only the
// surrounding seven explicitly resident cells may be edited; no water is placed.
inline std::array<glm::ivec3,7> cells(glm::vec3 impact){
    const auto p=glm::ivec3(glm::floor(impact));
    return {p,p+glm::ivec3(1,0,0),p+glm::ivec3(-1,0,0),
              p+glm::ivec3(0,1,0),p+glm::ivec3(0,-1,0),
              p+glm::ivec3(0,0,1),p+glm::ivec3(0,0,-1)};
}
template<class Visible>
bool reaches(glm::vec3 impact,glm::vec3 feet,float height,Visible&& visible){
    const auto point=feet+glm::vec3(0,glm::clamp(impact.y-feet.y,.01f,glm::max(.01f,height-.01f)),0);
    return glm::distance(impact,point)<=radius&&visible(impact,point);
}
}
