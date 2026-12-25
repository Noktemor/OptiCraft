#pragma once
#include <glm/glm.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace Sun_Shelter {
inline constexpr int radius=8,roof_height=12;
inline constexpr unsigned budget=12;
inline constexpr float probe_period=.2f,goal_timeout=8.f;
inline constexpr bool daylight(float strength) noexcept {return strength>=.8f;}
inline bool burns(unsigned sky,float strength) noexcept {return float(sky)*std::clamp(strength,0.f,1.f)>=12.f;}
inline const auto& offsets(){
    static const auto ordered=[]{
        std::array<glm::ivec2,(radius*2+1)*(radius*2+1)> a{};
        unsigned i=0;for(int z=-radius;z<=radius;++z)for(int x=-radius;x<=radius;++x)a[i++]={x,z};
        std::sort(a.begin(),a.end(),[](auto a,auto b){
            const int da=a.x*a.x+a.y*a.y,db=b.x*b.x+b.y*b.y;
            return da!=db?da<db:a.x!=b.x?a.x<b.x:a.y<b.y;
        });return a;
    }();return ordered;
}
struct State {
    bool active=false,sheltered=false;
    glm::ivec3 origin{};
    unsigned cursor=0;
    float retry=0.f,timeout=0.f;
    std::optional<glm::vec3> goal;
    void reset() noexcept{*this={};}
    void start(glm::vec3 p)noexcept{reset();active=true;origin=glm::ivec3(glm::floor(p+glm::vec3(0,.01f,0)));}
    void reject(glm::vec3 p)noexcept{
        goal.reset();timeout=0.f;
        const auto off=p-glm::vec3(origin);
        if(glm::dot(glm::vec2(off.x,off.z),glm::vec2(off.x,off.z))>9.f){origin=glm::ivec3(glm::floor(p+glm::vec3(0,.01f,0)));cursor=0;}
        retry=probe_period;
    }
    template<class Valid> bool search(glm::vec3 p,float dt,Valid&& valid){
        retry=std::max(0.f,retry-dt);
        if(retry>0.f||goal)return false;
        const auto off=p-glm::vec3(origin);
        if(glm::dot(glm::vec2(off.x,off.z),glm::vec2(off.x,off.z))>9.f){origin=glm::ivec3(glm::floor(p+glm::vec3(0,.01f,0)));cursor=0;}
        const auto& a=offsets();unsigned checked=0;
        while(cursor<a.size()&&checked<budget){
            const auto d=a[cursor++];if(d.x*d.x+d.y*d.y>radius*radius)continue;
            ++checked;
            for(int dy:{0,1,-1}){
                const auto at=glm::vec3(origin+glm::ivec3(d.x,dy,d.y))+glm::vec3(.5f,0,.5f);
                if(valid(at)){goal=at;timeout=goal_timeout;return true;}
            }
        }
        if(cursor==a.size()){cursor=0;retry=1.f;}else retry=probe_period;
        return false;
    }
};
}
