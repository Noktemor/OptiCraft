#pragma once
#include <algorithm>
#include <cmath>
#include <optional>
#include <glm/vec3.hpp>
#include "utils/configs/Config_Player.h"

namespace Mob_Fall {
enum class Support { Empty, Slime, Soft, Bed, Solid };
struct Contact {float surface;Support support;};
inline constexpr float epsilon=.001f;
inline constexpr float chicken_descent_limit=-3.2f;
// Highest crossed, fully known supporting row. Mixed support is resolved
// conservatively to its hardest material; unknown data proves no landing.
template<class Read,class Fits>
std::optional<Contact> contact(float x,float z,float before,float after,float half,Read&& read,Fits&& fits){
    if(after>=before)return {};
    const int x0=int(std::floor(x-half+epsilon)),x1=int(std::floor(x+half-epsilon));
    const int z0=int(std::floor(z-half+epsilon)),z1=int(std::floor(z+half-epsilon));
    for(int top=int(std::floor(before+epsilon));float(top)>after+epsilon;--top){
        Support support=Support::Empty;
        for(int bx=x0;bx<=x1;++bx)for(int bz=z0;bz<=z1;++bz){
            const auto cell=read(bx,top-1,bz);
            if(!cell)return {};
            support=std::max(support,*cell);
        }
        if(support!=Support::Empty)
            return fits(float(top)+epsilon)?std::optional<Contact>{Contact{float(top),support}}:std::nullopt;
    }
    return {};
}
struct State {
    std::optional<float> peak;
    std::optional<glm::ivec3> pending_farmland; // owner-only transient contact, never serialized
    std::optional<glm::ivec3> take_farmland() noexcept {auto at=pending_farmland;pending_farmland.reset();return at;}
    void observe(float y)noexcept{peak=peak?std::max(*peak,y):y;}
    void clear()noexcept{peak.reset();}
    int land(float surface,Support support,int feather=0)noexcept{
        const float distance=peak?std::max(0.f,*peak-surface):0.f;clear();
        const float scale=support==Support::Slime?0.f:support==Support::Soft?.2f:support==Support::Bed?.5f:1.f;
        const float reduction=1.f-.12f*std::clamp(feather,0,4);
        return int(std::floor(std::max(0.f,distance-Config::fall_damage_safe_height)*Config::fall_damage_per_block*scale*reduction+1e-4f));
    }
};
}
