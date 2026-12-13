#pragma once
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>

namespace Airfoil_Flight {
inline constexpr float max_speed=24.f, max_step=.20f;
inline constexpr float boost_seconds=.95f;
inline constexpr bool can_deploy(bool equipped,bool pressed,bool grounded,float vertical,
                                 bool suitable){
    return equipped&&pressed&&!grounded&&vertical<-.20f&&suitable;
}

// Flight velocity in blocks per second. Pitch trades height against speed;
// traction is a low-pass turn, not an immediate replacement with the look vector.
inline glm::vec3 advance(glm::vec3 v,glm::vec3 look,float dt,bool thrust){
    const float pitch=std::clamp(look.y,-1.f,1.f);
    const float dive=std::max(0.f,-pitch), climb=std::max(0.f,pitch);
    glm::vec2 horizontal(v.x,v.z), heading(look.x,look.z);
    const float look_len=glm::length(heading), speed=glm::length(horizontal);
    if(look_len>.01f){
        heading/=look_len;
        const float desired=std::min(max_speed,std::max(5.f,speed)+(10.f*dive-8.f*climb-0.75f)*dt);
        horizontal=glm::mix(horizontal,heading*desired,1.f-std::exp(-2.8f*dt));
        horizontal+=heading*(12.f*dive-7.f*climb-0.5f)*dt;
    }
    const float lift=std::min(speed*.30f,6.0f)*(1.f-dive);
    const float vertical_target=-3.3f-8.7f*dive+climb*lift;
    v={horizontal.x,glm::mix(v.y,vertical_target,1.f-std::exp(-3.2f*dt)),horizontal.y};
    if(thrust)v+=look*15.5f*dt;
    const float length=glm::length(v);
    return length>max_speed?v*(max_speed/length):v;
}
inline unsigned steps(glm::vec3 motion){
    return std::max(1u,unsigned(std::ceil(glm::length(motion)/max_step)));
}
}
