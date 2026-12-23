#pragma once
#include "utils/profiling/Mesh_Trace.h"
#include "utils/configs/Config_World.h"
#include <cmath>
#include <algorithm>

// Sample the final player body even on an early return from Player::update.
// Match collides_at's epsilon, including on negative chunk boundaries.
namespace Orgasm_Trace {
template<class Vector,class World>
struct Contact {
    const Vector& feet;
    const Vector& size;
    const World& world;
    ~Contact() noexcept {
        if(!Mesh_Trace::on())return;
        constexpr float eps=.001f;
        const float r=size.x*.5f;
        const auto block=[](float x){return static_cast<int>(std::floor(x));};
        const int bottom=std::max(Config::world_min_y,block(feet.y+eps));
        const int top=std::min(Config::world_max_y,block(feet.y+size.y-eps));
        if(bottom>top){Mesh_Trace::event("org_outside");return;}
        const auto a=world.get_chunk_coords_for_world(block(feet.x-r+eps),bottom,block(feet.z-r+eps));
        const auto b=world.get_chunk_coords_for_world(block(feet.x+r-eps),top,block(feet.z+r-eps));
        Mesh_Trace::event("org_body",a.x,a.y,a.z,b.x,b.y,b.z);
    }
};
}
