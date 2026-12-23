#pragma once

#include <array>
#include <cstdlib>
#include <glm/glm.hpp>
#include <optional>

namespace Coffer_Gas {
inline constexpr float radius=3.f,visible_seconds=1.25f,cooldown_seconds=4.f;
inline constexpr int damage=4;

struct Vent {
    glm::ivec3 block{};
    glm::vec3 origin{};
    double started=-10000.;
};

// Fixed budget on the simulation owner. The cooldown does not affect contents,
// metadata, harvesting or the saves that already contain a packed coffer.
class Vents {
    std::array<Vent,32> m_recent{};
    double m_time=0.;
public:
    void tick(float seconds) noexcept {
        if(seconds>0.f)m_time+=seconds;
    }
    std::optional<Vent> strike(glm::ivec3 block,glm::ivec3 exterior) noexcept {
        const auto d=exterior-block;
        if(std::abs(d.x)+std::abs(d.y)+std::abs(d.z)!=1)return {};
        Vent* free=nullptr;
        for(auto& v:m_recent){
            if(m_time-v.started<cooldown_seconds){
                if(v.block==block)return {};
            }else if(!free)free=&v;
        }
        if(!free)return {};
        *free={block,glm::vec3(block)+glm::vec3(.5f)+glm::vec3(d)*.56f,m_time};
        return *free;
    }
    template<class Visitor>
    void visual(Visitor&& visitor)const{
        for(const auto& v:m_recent){
            const float age=float(m_time-v.started);
            if(age<visible_seconds)visitor(v.origin,radius*(.42f+.58f*age/visible_seconds));
        }
    }
};

template<class Visible>
bool reaches(glm::vec3 origin,glm::vec3 lo,glm::vec3 hi,Visible&& visible){
    const auto to=glm::clamp(origin,lo+glm::vec3(.01f),hi-glm::vec3(.01f));
    const auto d=to-origin;
    return glm::dot(d,d)<=radius*radius&&visible(origin,to);
}
}
