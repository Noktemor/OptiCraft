#pragma once
#include "rendering/weather/Rain_Visual.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace Wet_Surface {
constexpr int side=16;
constexpr int depth=side*side;
constexpr int scans_per_tick=8;
constexpr int encoded_height_bias=2048;

// Shared immutable GPU data: origin X/Z, wet amount (1/1024 units), padding;
// followed by packed top height and per-cell confidence fade (0..255).
struct alignas(16) Frame {
    std::array<int32_t,4> params{};
    std::array<int32_t,depth> tops{};
};
static_assert(sizeof(Frame)==1040);

class Capture {
    struct Entry {
        int x=0,z=0,band=std::numeric_limits<int>::min();
        std::optional<Rain_Visual::Floor> floor;
        uint64_t confirmed=0;
    };
    std::array<Entry,depth> cache_{};
    uint64_t world_=0,tick_=0;
    int cursor_=0;
    float strength_=0.f;
    bool initialized_=false;

    static constexpr int index(int x,int z) noexcept {
        return int(unsigned(x)&(side-1))+side*int(unsigned(z)&(side-1));
    }
    static const std::array<glm::ivec2,depth>& near_first() {
        static const auto cells=[]{
            std::array<glm::ivec2,depth> result{};
            for(int i=0;i<depth;++i)result[i]={i%side-side/2,i/side-side/2};
            std::stable_sort(result.begin(),result.end(),[](auto a,auto b){
                return std::abs(a.x)+std::abs(a.y)<std::abs(b.x)+std::abs(b.y);
            });
            return result;
        }();
        return cells;
    }
public:
    template<class Sample>
    void update(bool enabled,bool raining,glm::vec3 eye,uint64_t world,uint64_t tick,Sample&& sample,Frame& out){
        out.params={};
        if(!enabled){initialized_=false;return;}
        if(!initialized_||world!=world_||tick<tick_){
            cache_={};cursor_=0;strength_=0.f;world_=world;tick_=tick;initialized_=true;
        }
        const int cx=int(std::floor(eye.x)),cz=int(std::floor(eye.z));
        const int band=int(std::floor(eye.y*.25f))*4;
        const auto owns=[&](const Entry& e,int x,int z){
            // Previously proven exposed tops also remain authoritative after
            // a small vertical move, as long as they are still in scan reach.
            return e.x==x&&e.z==z&&(e.band==band||
                (e.floor&&e.floor->solid&&e.floor->height>band-15&&e.floor->height<band+12));
        };
        if(tick!=tick_){
            const float seconds=float(std::min(tick-tick_,uint64_t(20)))*.05f;
            const float before=strength_;
            strength_=std::clamp(strength_+(raining?seconds/3.f:-seconds/22.f),0.f,1.f);
            if(before<=0.f&&strength_>0.f){cache_={};cursor_=0;}
            tick_=tick;
            if(strength_>0.f){
                const auto scan=[&](int x,int z){
                    auto& e=cache_[index(x,z)];
                    auto floor=sample(x,z,band-15,band+13);
                    if(!owns(e,x,z)||!floor||!e.floor||floor->height!=e.floor->height||floor->solid!=e.floor->solid)
                        e.confirmed=tick;
                    e.x=x;e.z=z;e.band=band;e.floor=floor;
                };
                // First resolve up to two new cells close to the player; the
                // rest of the strictly bounded quota refreshes existing roofs.
                int scanned=0;
                for(const auto d:near_first()){
                    if(scanned==2)break;
                    const int x=cx+d.x,z=cz+d.y;
                    if(!owns(cache_[index(x,z)],x,z)){scan(x,z);++scanned;}
                }
                for(;scanned<scans_per_tick;++scanned){
                    const int i=(cursor_*73)&(depth-1);
                    cursor_=(cursor_+1)&(depth-1);
                    scan(cx+i%side-side/2,cz+i/side-side/2);
                }
            }
        }
        if(strength_<=0.f)return;
        out.params={cx-side/2,cz-side/2,int32_t(std::round(strength_*1024.f)),0};
        for(int iz=0;iz<side;++iz)for(int ix=0;ix<side;++ix){
            const int x=out.params[0]+ix,z=out.params[1]+iz;
            const auto& e=cache_[index(x,z)];
            int value=0;
            if(owns(e,x,z)&&e.floor&&e.floor->solid){
                const int fade=int(std::min(tick-e.confirmed,uint64_t(7)))*255/7;
                value=(e.floor->height+encoded_height_bias)*256+fade;
            }
            out.tops[ix+iz*side]=value;
        }
    }
};
}
