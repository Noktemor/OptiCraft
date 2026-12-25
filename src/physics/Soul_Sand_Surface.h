#pragma once
#include "physics/Shallow_Contact.h"
#include <cmath>
#include <optional>
#include <glm/vec3.hpp>

namespace Soul_Sand_Surface {
// The rendered block is deliberately a full voxel; body contact sinks 2/16
// into the sand. Placement, raycast, light and block topology stay unchanged.
inline constexpr float height=Shallow_Contact::soul_height;
inline constexpr float epsilon=.001f;
inline constexpr bool overlaps(int y,float bottom,float top,float eps=.0001f) noexcept {
    return Shallow_Contact::overlaps(y,bottom,top,height,eps);
}
enum class Cell { Empty, Sand, Solid, Low_Soil };
inline constexpr float top(Cell c) noexcept {return c==Cell::Solid?1.f:c==Cell::Sand?height:c==Cell::Low_Soil?Shallow_Contact::soil_height:0.f;}
inline Cell classify(Block_Types b) {
    if(b==Block_Types::Soul_Sand)return Cell::Sand;
    if(Shallow_Contact::low_soil(b))return Cell::Low_Soil;
    return get_block_props(b).is_solid?Cell::Solid:Cell::Empty;
}
// Resident-only highest crossed shallow contact. A normal solid in the same
// footprint takes precedence; the existing full-block/bed resolver owns it.
template<class Read,class Fits>
std::optional<float> surface(float x,float z,float before,float after,float half,Read&& read,Fits&& fits){
    return Shallow_Contact::surface(x,z,before,after,half,[&](int bx,int by,int bz)->std::optional<float>{
        const auto c=read(bx,by,bz);
        if(!c)return {};
        return top(*c);
    },fits);
}

// Ground walkers use an integral planning grid and a physical foot pose.
// Never invent a support: only adjust a verified resident center surface;
// a mixed full-block footprint stays at the higher level.
template<class Read>
glm::vec3 ground_pose(glm::vec3 feet,float half,Read&& read){
    const float nominal=std::round(feet.y);
    const bool already_shallow=Shallow_Contact::shallow_pose(feet.y);
    if(!already_shallow&&std::abs(feet.y-nominal)>.02f)return feet;
    const int y=int(nominal)-1;
    const auto under=read(int(std::floor(feet.x)),y,int(std::floor(feet.z)));
    if(!under||*under==Cell::Empty)return feet;
    if(*under==Cell::Solid){if(already_shallow)feet.y=nominal;return feet;}
    const int x0=int(std::floor(feet.x-half+epsilon)),x1=int(std::floor(feet.x+half-epsilon));
    const int z0=int(std::floor(feet.z-half+epsilon)),z1=int(std::floor(feet.z+half-epsilon));
    float highest=top(*under);
    for(int x=x0;x<=x1;++x)for(int z=z0;z<=z1;++z){
        const auto b=read(x,y,z);
        if(!b)return feet;
        if(*b==Cell::Solid){feet.y=nominal;return feet;}
        highest=std::max(highest,top(*b));
    }
    feet.y=float(y)+highest+epsilon;return feet;
}
}
