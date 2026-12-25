#pragma once
#include "world/blocks/Block_Types.h"
#include "world/blocks/Snow_Layers.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <glm/vec3.hpp>

namespace Shallow_Contact {
inline constexpr float soul_height=7.f/8.f,soil_height=15.f/16.f,epsilon=.001f;
inline bool low_soil(Block_Types b) noexcept {
    // Existing tamped path uses the 15/16 shaped mesh. Cultivated soil can
    // share it when configured with that shape, not while it is a full cube.
    if(b==Block_Types::Tamped_Path)return true;
    return (b==Block_Types::Farmland||b==Block_Types::Farmland_Wet||b==Block_Types::Wild_Farmland)&&
        get_block_props(b).shape==Block_Shape::TampedPath;
}
inline bool layered(Block_Types b)noexcept {
    return b==Block_Types::Soul_Sand||b==Snow_Layers::block||low_soil(b);
}
inline bool shallow_pose(float y) noexcept {
    const float base=std::round(y);
    return std::abs(y-(base-1.f+soul_height+epsilon))<.025f||
           std::abs(y-(base-1.f+soil_height+epsilon))<.025f;
}
inline float height(Block_Types b,uint8_t meta){
    if(b==Block_Types::Soul_Sand)return soul_height;
    if(low_soil(b))return soil_height;
    if(b==Snow_Layers::block)return Snow_Layers::collision_height(meta);
    const auto& p=get_block_props(b);
    // The independent mattress resolver owns bed contact and bounce.
    if(p.shape==Block_Shape::Bed)return 0.f;
    return p.is_solid?1.f:0.f;
}
inline constexpr bool overlaps(int y,float bottom,float top,float h,float eps=.0001f)noexcept{
    return h>0.f&&bottom<float(y)+h-eps&&top>float(y)+eps;
}
// Coordinate-walking fauna have no vertical integrator. Keep their logical
// support row across horizontal movement; never round a seven-layer snow
// surface up to the next voxel. A missing cell is not evidence of snow.
template<class Read>
std::optional<float> snow_footprint(glm::vec3 p,int y,float half,Read&& read){
    float h=0.f;
    for(int x=int(std::floor(p.x-half+epsilon));x<=int(std::floor(p.x+half-epsilon));++x)
        for(int z=int(std::floor(p.z-half+epsilon));z<=int(std::floor(p.z+half-epsilon));++z){
            const auto cell=read(x,y,z);
            if(!cell)return {};
            h=std::max(h,*cell);
        }
    return h;
}
template<class Read>
std::optional<float> snow_logical_base(glm::vec3 from,Read&& read){
    const int row=int(std::floor(from.y));
    const float fractional=from.y-float(row);
    const float old_layer=std::round((fractional-epsilon)*8.f)*.125f;
    // A changed/removed snow layer still leaves an eighth-grid foot pose.
    // The center's negative marker identifies soul sand, whose logical row
    // is above the block rather than its own row.
    if(old_layer>=.25f&&old_layer<=.875f&&std::abs(fractional-old_layer-epsilon)<.008f){
        const auto center=read(int(std::floor(from.x)),row,int(std::floor(from.z)));
        if(center&&*center>=0.f)return float(row);
    }
    return {};
}
template<class Read>
glm::vec3 snow_walk_pose(glm::vec3 from,glm::vec3 target,float half,Read&& read){
    const auto snow_base=snow_logical_base(from,read);
    const bool on_snow=snow_base.has_value();
    const float base=snow_base.value_or(std::round(from.y));
    // Non-integral unsupported airborne poses are not teleported to ground.
    if(!on_snow&&std::abs(from.y-base)>.025f&&
       !shallow_pose(from.y))return target;
    const float delta=target.y-from.y;
    if(std::abs(delta-std::round(delta))>.025f)return target;
    const int next=int(base+std::round(delta));
    const auto h=snow_footprint(target,next,half,read);
    if(!h)return target;
    if(*h>0.f){target.y=float(next)+*h+epsilon;return target;}
    if(on_snow)target.y=float(next);
    return target;
}
// Highest crossed shallow surface in a fully resident footprint. A full
// block in the same row takes precedence in the ordinary landing resolver.
// A single snow dusting has zero physical height, not a floating platform.
template<class Read,class Fits>
std::optional<float> surface(float x,float z,float before,float after,float half,Read&& read,Fits&& fits){
    if(after>=before)return {};
    const int x0=int(std::floor(x-half+epsilon)),x1=int(std::floor(x+half-epsilon));
    const int z0=int(std::floor(z-half+epsilon)),z1=int(std::floor(z+half-epsilon));
    for(int y=int(std::floor(before+epsilon));float(y)+soil_height>after-epsilon;--y){
        if(float(y)+.125f>before+epsilon)continue;
        float h=0.f;
        for(int bx=x0;bx<=x1;++bx)for(int bz=z0;bz<=z1;++bz){
            const auto cell=read(bx,y,bz);
            if(!cell||*cell>=1.f)return {};
            h=std::max(h,*cell);
        }
        const float top=float(y)+h;
        if(h>0.f&&top<=before+epsilon&&top>after-epsilon)
            return fits(top+epsilon)?std::optional<float>{top}:std::nullopt;
    }
    return {};
}
}
