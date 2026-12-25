#pragma once
#include <array>
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <glm/glm.hpp>
namespace Village_Play {
inline constexpr size_t max_pairs=8;
inline constexpr float start_range=6.f,play_radius=5.5f,duration=10.f,tag_range=1.2f;
inline glm::vec3 flat(glm::vec3 d)noexcept{d.y=0;return d;}
inline float dist2(glm::vec3 a,glm::vec3 b)noexcept{const auto d=flat(a-b);return glm::dot(d,d);}
inline glm::vec3 clamp_area(glm::vec3 p,glm::vec3 center)noexcept{
    auto d=flat(p-center);const float sq=glm::dot(d,d);
    if(sq>play_radius*play_radius){d*=play_radius/std::sqrt(sq);p.x=center.x+d.x;p.z=center.z+d.z;}return p;
}
struct Pair{
    std::array<uint64_t,2> ids{};
    glm::vec3 origin{};
    unsigned chaser=0;
    float remaining=duration,tag_cooldown=.8f;
    std::array<glm::vec3,2> goals{};
    bool contains(uint64_t id)const noexcept{return ids[0]==id||ids[1]==id;}
    unsigned index(uint64_t id)const noexcept{return ids[1]==id?1u:0u;}
    bool step(float dt,glm::vec3 a,glm::vec3 b)noexcept{
        if(!ids[0]||!ids[1]||ids[0]==ids[1]||!(dt>=0.f)||!std::isfinite(dt))return false;
        remaining-=dt;tag_cooldown=std::max(0.f,tag_cooldown-dt);
        if(remaining<=0.f||dist2(a,origin)>8.f*8.f||dist2(b,origin)>8.f*8.f||
           std::abs(a.y-b.y)>2.f||dist2(a,b)>9.f*9.f)return false;
        if(tag_cooldown<=0.f&&dist2(a,b)<=tag_range*tag_range&&std::abs(a.y-b.y)<1.f){
            chaser^=1u;tag_cooldown=1.f;
        }
        const std::array p{a,b};const unsigned runner=1u-chaser;
        goals[chaser]=p[runner];
        auto away=flat(p[runner]-p[chaser]);const float length=glm::length(away);
        away=length>.01f?away/length:glm::vec3(1,0,0);
        goals[runner]=clamp_area(p[runner]+away*3.f,origin);
        if(dist2(goals[runner],p[runner])<.16f){
            const auto tangent=glm::vec3(-away.z,0,away.x)*(ids[runner]&1u?1.f:-1.f);
            goals[runner]=clamp_area(p[runner]+tangent*2.7f,origin);
        }
        return true;
    }
};
inline Pair begin(uint64_t a,uint64_t b,glm::vec3 pa,glm::vec3 pb)noexcept {
    Pair p;p.ids={a,b};p.origin=(pa+pb)*.5f;p.chaser=0;(void)p.step(0.f,pa,pb);return p;
}
}
