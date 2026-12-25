#pragma once
#include <cmath>
#include <optional>
#include <algorithm>

namespace Bed_Landing {
inline constexpr float height=9.f/16.f;
inline constexpr float pillow_height=11.f/16.f;
inline constexpr float damage_scale=.5f;
inline constexpr float restitution=.66f;
inline constexpr float epsilon=.001f;
inline constexpr float min_rebound_speed=1.25f;
enum class Kind {Empty,Bed,OtherSolid};
struct Cell {Kind kind;float height=0.f;};
constexpr float rebound(float down)noexcept{
    const float up=-down*restitution;
    return up>=min_rebound_speed?up:0.f;
}
// The mattress covers the cell at 9/16; the existing pillow box is 11/16.
// A swept actual-body clearance proof rejects higher solid geometry.
template<class Read,class Fits>
std::optional<float> surface(float x,float z,float before,float after,float half,Read&& read,Fits&& fits){
    if(after>=before)return {};
    const int x0=int(std::floor(x-half+epsilon)),x1=int(std::floor(x+half-epsilon));
    const int z0=int(std::floor(z-half+epsilon)),z1=int(std::floor(z+half-epsilon));
    for(int y=int(std::floor(before+epsilon));float(y)+pillow_height>after-epsilon;--y){
        if(float(y)+height>before+epsilon)continue;
        float top=0.f;
        for(int bz=z0;bz<=z1;++bz)for(int bx=x0;bx<=x1;++bx){
            const auto cell=read(bx,y,bz);
            if(!cell)return {};
            if(cell->kind==Kind::OtherSolid)return {};
            if(cell->kind==Kind::Bed)top=std::max(top,cell->height);
        }
        if(top>0.f&&float(y)+top<=before+epsilon&&float(y)+top>after-epsilon){const float feet=float(y)+top+epsilon;return fits(feet)?std::optional<float>{feet}:std::nullopt;}
    }
    return {};
}
}
