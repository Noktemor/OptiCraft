#pragma once
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <optional>
#include <limits>
namespace Hostile_Extras {
inline constexpr float slime_scale(unsigned n){return n==0?.42f:n==1?.68f:1.f;}
inline constexpr unsigned child_count(unsigned tier,unsigned roll=0){return tier>=1&&tier<=2?2u+std::min(roll,2u):0u;}
inline glm::vec3 launch_velocity(glm::vec3 a,glm::vec3 b,float g){auto d=b-a;float t=std::clamp(glm::length(d)/12.f,.25f,.85f);return d/t-glm::vec3(0,g*t*.5f,0);}
inline glm::vec3 displacement(glm::vec3 v,float t,float g){return v*t+glm::vec3(0,g*t*t*.5f,0);}
inline unsigned segment_steps(glm::vec3 d){return std::max(1u,unsigned(std::ceil(glm::length(d)/.18f)));}
template<class Clear> bool clear_segment(glm::vec3 a,glm::vec3 b,Clear&& clear){
    auto cell=glm::ivec3(glm::floor(a)),end=glm::ivec3(glm::floor(b));
    const auto d=b-a;
    glm::ivec3 step(0);glm::vec3 next(std::numeric_limits<float>::infinity()),stride=next;
    for(int i=0;i<3;++i){if(d[i]==0)continue;step[i]=d[i]>0?1:-1;stride[i]=std::abs(1.f/d[i]);next[i]=(float(cell[i]+(step[i]>0?1:0))-a[i])/d[i];}
    for(;;){
        if(!clear(cell))return false;
        if(cell==end)return true;
        // Ignore axes already at their destination to avoid stepping past the endpoint.
        float t=std::numeric_limits<float>::infinity();for(int i=0;i<3;++i)if(cell[i]!=end[i])t=std::min(t,next[i]);
        unsigned axes=0;for(int i=0;i<3;++i)if(cell[i]!=end[i]&&std::abs(next[i]-t)<1e-6f)axes|=1u<<i;
        if(!axes)return false;
        // At edge/corner contacts, any touched solid cell blocks the splash.
        for(unsigned subset=axes;subset;subset=(subset-1)&axes){auto p=cell;for(int i=0;i<3;++i)if(subset&(1u<<i))p[i]+=step[i];if(!clear(p))return false;}
        for(int i=0;i<3;++i)if(axes&(1u<<i)){cell[i]+=step[i];next[i]+=stride[i];}
    }
}
// Horizontal blink: keep the full player AABB clear along the route; only stop on support.
template<class Fits,class Supported> std::optional<glm::vec3> blink(glm::vec3 origin,glm::vec3 direction,Fits&& fits,Supported&& supported){
    direction.y=0;float len=glm::length(direction);if(len<.001f)return {};direction/=len;
    std::optional<glm::vec3> best;
    for(int i=1;i<=32;++i){auto p=origin+direction*(.25f*float(i));if(!fits(p))break;if(i>=4&&supported(p))best=p;}
    return best;
}
}
