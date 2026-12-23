#pragma once
#include "world/blocks/Block_Types.h"
#include <glm/glm.hpp>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace Village_Watch {
inline constexpr unsigned wave_size=2,duration=900,retry_ticks=79;
inline constexpr float territory=42.f,retire_distance=49.f,stay_near=53.f;
inline constexpr unsigned sample_limit=6800;
struct Site {
    glm::ivec3 street{};
    glm::ivec2 town{};
    int radius=0;
};
inline bool eligible_night(int day,int spent,bool night,float sky) noexcept {
    return night&&std::isfinite(sky)&&sky<=.45f&&day>=2&&day>spent&&day%3==2;
}
inline glm::vec3 feet(glm::ivec3 p) noexcept {return glm::vec3(p)+glm::vec3(.5f,0,.5f);}
inline float distance_sq(glm::vec3 a,glm::vec3 b) noexcept {
    const auto d=a-b;
    return d.x*d.x+d.z*d.z;
}
inline bool valid_cell(glm::ivec3 p) noexcept {
    return std::abs(int64_t(p.x))<9999800&&std::abs(int64_t(p.z))<9999800&&p.y>=-220&&p.y<=260;
}
inline bool within(glm::ivec3 p,glm::vec3 q,float distance,float vertical) noexcept {
    const auto a=feet(p);
    return std::abs(a.y-q.y)<=vertical&&distance_sq(a,q)<=distance*distance;
}
// Check a short, conservative stair-step walk along a real bank/road. A
// missing chunk, open drop, vegetation blocking the body or liquid is not
// interchangeable with dry passable space. All y samples use integer cells.
template<class Sample,class Spot> std::optional<std::array<glm::ivec3,wave_size>>
approaches(const Site& s,glm::vec3 player,Sample&& sample,Spot&& accept) {
    using B=Block_Types;
    using V=glm::ivec3;
    if(!valid_cell(s.street))return {};
    unsigned reads=0;
    const auto at=[&](V p)->std::optional<B>{
        if(reads>=sample_limit)return {};
        ++reads;return sample(p);
    };
    const auto pass=[&](V p) {
        if(at(p)!=B::Air||at(p+V(0,1,0))!=B::Air)return false;
        const auto b=at(p-V(0,1,0));
        return b&&*b!=B::Cactus&&get_block_props(*b).is_solid&&get_block_props(*b).shape==Block_Shape::None;
    };
    if(at(s.street-V(0,1,0))!=B::Stone||!pass(s.street))return {};
    const auto d=glm::ivec2(s.street.x,s.street.z)-s.town;
    const int axis=std::abs(d.x)>=std::abs(d.y)?0:1;
    const int sign=d[axis]>=0?1:-1;
    const auto edge=axis==0?glm::ivec2(sign,0):glm::ivec2(0,sign);
    const auto side=glm::ivec2(-edge.y,edge.x);
    std::array<V,wave_size> out{};unsigned count=0;
    for(int span:{22,20,24,18,26}){
        for(int cross:{0,-4,4,-8,8,-12,12}){
            if(reads>=sample_limit)return {};
            const auto end=edge*span+side*cross;
            const int sx=end.x>=0?1:-1,sz=end.y>=0?1:-1;
            const int ax=std::abs(end.x),az=std::abs(end.y);
            int nx=0,nz=0;bool path=true;
            V p=s.street;
            // A stable cardinal digital line, no diagonal corner clipping.
            while(nx<ax||nz<az){
                const auto from=p;
                if(nx<ax&&(nz>=az||(2*nx+1)*az<=(2*nz+1)*ax)){p.x+=sx;++nx;}
                else {p.z+=sz;++nz;}
                bool floor=false;
                for(int dy:{0,-1,1})if(pass(p+V(0,dy,0))){
                    // A one-block step up still needs head clearance to jump.
                    if(dy==1&&at(from+V(0,2,0))!=B::Air)continue;
                    p.y+=dy;floor=true;break;
                }
                if(!floor){path=false;break;}
            }
            const auto at_feet=feet(p);
            if(!path||!within(s.street,at_feet,30.f,7.f)||
               distance_sq(at_feet,player)<16.f*16.f||distance_sq(at_feet,player)>31.f*31.f||
               (count&&distance_sq(at_feet,feet(out[0]))<4.f*4.f))continue;
            // Open approach, never inside a building or directly under its roof.
            for(int y=0;y<6&&path;++y)if(at(p+V(0,y,0))!=B::Air)path=false;
            if(!path||!accept(p))continue;
            out[count++]=p;
            if(count==out.size())return out;
        }
    }
    return {};
}
}
