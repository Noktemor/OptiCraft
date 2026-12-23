#pragma once
#include "world/blocks/Block_Types.h"
#include <cmath>

namespace Rift_Advancement {
using B=Block_Types;
enum class Site { None, City_Treasury, Ship_Hold };
constexpr bool visit(bool survival,bool alive,bool spectator,bool in_rift,bool bound,
                     B chest,B deck,Site site) noexcept {
    if(!survival||!alive||spectator||!in_rift||!bound||chest!=B::Chest)return false;
    return (site==Site::City_Treasury&&deck==B::Purpur_Block)||
           (site==Site::Ship_Hold&&deck==B::End_Stone_Bricks);
}

// One continuous physically simulated trip. No credit for deploying a
// wing, teleporting, dropping down a wall or separate short hops.
struct Glide_Run {
    static constexpr float min_blocks=20.f,min_seconds=1.5f;
    void reset() noexcept {seconds=distance=0.f;}
    bool observe(bool active,float dt,float dx,float dz) noexcept {
        if(!active||!std::isfinite(dt)||dt<=0.f||dt>.125f||
           !std::isfinite(dx)||!std::isfinite(dz)){
            reset();return false;
        }
        const float stride=std::hypot(dx,dz);
        if(stride>60.f*dt+.125f){reset();return false;}
        seconds+=dt;distance+=stride;
        return seconds>=min_seconds&&distance>=min_blocks;
    }
    float seconds=0.f,distance=0.f;
};
}
