#pragma once
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>

namespace Bird_Perch {
enum class Cell { Open, Solid, Unknown };
// Probe at most one vertical step per tick, never query through unavailable terrain.
template<class Read,class Fits>
bool descend(glm::vec3& feet,float dt,Read&& read,Fits&& fits){
    const glm::ivec3 below(glm::floor(feet-glm::vec3(0,.015f,0)));
    const auto support=read(below);
    if(support==Cell::Unknown)return false;
    auto next=feet;
    if(support==Cell::Solid){
        next.y=float(below.y+1);
        if(!fits(next))return false;
        feet=next;return true;
    }
    next.y=std::max(feet.y-1.6f*dt,float(below.y));
    if(fits(next))feet=next;
    return false;
}
}
