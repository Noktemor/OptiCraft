#pragma once
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <optional>

namespace Spider_Climb {
inline constexpr float speed=2.8f;
inline constexpr float side_probe=.22f;
// A climb requires a full resident solid block on the attempted face.
// The other coordinates cover the physical body, not a diagonal corner.
template<class Solid>
std::optional<glm::ivec3> wall(glm::vec3 feet,float width,float height,glm::vec3 drive,Solid&& solid){
    constexpr float eps=.001f;
    const float half=width*.5f;
    const int y0=int(std::floor(feet.y+eps)),y1=int(std::floor(feet.y+height-eps));
    const int order[2]={std::abs(drive.x)>=std::abs(drive.z)?0:2,std::abs(drive.x)>=std::abs(drive.z)?2:0};
    for(int axis:order){
        if(std::abs(drive[axis])<.01f)continue;
        const int sign=drive[axis]>0.f?1:-1,other=2-axis;
        const int face=int(std::floor(feet[axis]+sign*(half+side_probe)));
        const int inner=int(std::floor(feet[axis]+sign*(half-eps)));
        if(face==inner)continue;
        for(int y=y0;y<=y1;++y)for(int t=int(std::floor(feet[other]-half+eps));t<=int(std::floor(feet[other]+half-eps));++t){
            glm::ivec3 p{};p.y=y;p[axis]=face;p[other]=t;
            if(solid(p)){glm::ivec3 normal{};normal[axis]=sign;return normal;}
        }
    }
    return {};
}
}
