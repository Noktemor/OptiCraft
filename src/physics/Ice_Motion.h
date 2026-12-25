#pragma once
#include <glm/glm.hpp>
#include <cmath>
namespace Ice_Motion {
inline glm::vec2 advance(glm::vec2 previous,glm::vec2 desired,float dt,bool ice,bool sneaking) noexcept{
    if(!ice||sneaking)return desired;
    const float rate=glm::dot(desired,desired)>.0001f?5.f:2.3f;
    auto result=desired+(previous-desired)*std::exp(-rate*dt);
    return glm::dot(result,result)<.0004f?glm::vec2(0):result;
}
}
