#pragma once
#include "world/chunks/Chunk.h"
#include <array>
#include <cmath>
#include <algorithm>

namespace Mob_Fire_Visual {
inline constexpr unsigned frames=6, max_layers=12, budget=56;
inline constexpr float period=.30f;
inline constexpr float emissive=256.f; // item pipeline sentinel above packed-light byte
inline constexpr std::array<const char*,frames> names{
    "oc_fire","oc_mob_fire_1","oc_mob_fire_2","oc_mob_fire_3",
    "oc_mob_fire_4","oc_mob_fire_5"};
inline unsigned frame_at(float seconds) noexcept {
    if(!std::isfinite(seconds))return 0;
    float elapsed=std::fmod(seconds,period);
    if(elapsed<0.f)elapsed+=period;
    return std::min(frames-1,unsigned(elapsed*(float(frames)/period)));
}
// Java 1.12.2 stacks a decreasing column of overlapping vertical sprites.
// Match that layout using the OptiCraft fire tile instead of the vanilla artwork.
inline unsigned layer_count(float height,float width) noexcept {
    if(!(height>0.f&&width>0.f)||!std::isfinite(height)||!std::isfinite(width))return 0;
    const float step=width*1.4f*.45f;
    if(!(step>0.f))return 0;
    return unsigned(std::clamp(std::ceil(height/step),1.f,float(max_layers)));
}
inline void append(std::vector<Chunk_Vertex>& verts,glm::vec3 feet,float height,float width,
                   glm::vec3 eye,glm::vec3 camera_right,float seconds,
                   const std::array<glm::vec4,frames>& tiles){
    const auto count=layer_count(height,width);
    if(!count)return;
    const auto to_eye=eye-feet;
    if(glm::dot(to_eye,to_eye)>64.f*64.f)return;
    glm::vec3 right{camera_right.x,0.f,camera_right.z};
    const float right2=glm::dot(right,right);
    right=right2>1.e-6f?right/std::sqrt(right2):glm::vec3(1,0,0);
    const auto toward_view=glm::cross(right,glm::vec3(0,1,0));
    const float scale=width*1.4f;
    const float depth=scale*(.30f-std::floor(height/scale)*.02f);
    const float step=scale*.45f;
    const glm::vec3 up{0.f,scale*1.4f,0.f};
    float half_width=.5f*scale;
    for(unsigned i=0;i<count;++i,half_width*=.9f){
        const auto uv=tiles[(frame_at(seconds)+((i&1u)?frames/2u:0u))%frames];
        if(uv.z<=uv.x||uv.w<=uv.y)continue;
        const auto r=right*half_width;
        const auto p=feet+glm::vec3(0.f,step*float(i),0.f)+toward_view*(depth-float(i)*.03f*scale);
        const auto v=[&](glm::vec3 pos,float u,float t){
            return Chunk_Vertex{pos.x,pos.y,pos.z,u,t,toward_view.x,0.f,toward_view.z,emissive};
        };
        const bool flip=((i/2u)&1u)==0u;
        const float u0=flip?uv.z:uv.x,u1=flip?uv.x:uv.z;
        const auto a=v(p-r,u0,uv.y),b=v(p+r,u1,uv.y);
        const auto c=v(p+r+up,u1,uv.w),d=v(p-r+up,u0,uv.w);
        verts.insert(verts.end(),{a,b,c,a,c,d});
    }
}
}
