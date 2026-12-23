#pragma once
#include "entities/effects/Festival_Light.h"
#include "world/chunks/Chunk.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/geometric.hpp>
#include <vector>

namespace Festival_Light_Visual {
// Existing item-batch emissive flag on both APIs, with no world light.
inline constexpr float emissive_light=256.f;
inline constexpr std::array<glm::vec3,9> velocities{{
    {-2.22f, .86f,-1.14f},{ 2.84f,1.20f, .37f},{ .63f,-.55f,-2.51f},
    { -.38f, .27f, 2.70f},{-1.52f,-.78f, 1.45f},{ 1.69f,.54f, 1.63f},
    {  .32f,1.52f,-1.03f},{-1.26f,.38f,-2.31f},{1.21f,-.28f,-1.47f}
}};
inline constexpr std::array<float,2> tail_delays{{.072f,.146f}};
inline constexpr std::array<float,2> tail_sizes{{.54f,.32f}};
inline constexpr float fall=.66f;
inline constexpr unsigned quad_cap=unsigned(velocities.size()*(tail_delays.size()+1));
inline constexpr glm::vec3 vertical{0,1,0};

inline bool finite(glm::vec3 p) noexcept{
    return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);
}
inline glm::vec3 path(glm::vec3 start,glm::vec3 velocity,float t) noexcept {
    return start+velocity*t-vertical*(fall*t*t);
}

inline void append(std::vector<Chunk_Vertex>& vertices,const Festival_Light::Flight& f,
                   uint64_t tick,float alpha,glm::vec3 camera,glm::vec3 right,glm::vec3 up){
    using namespace Festival_Light;
    if(tick<f.tick||tick-f.tick>=lifetime_ticks||!std::isfinite(alpha)||
       !finite(f.origin)||!finite(camera)||!finite(right)||!finite(up))return;
    const auto delta=f.origin-camera;
    if(glm::dot(delta,delta)>144.f*144.f)return;
    const float r2=glm::dot(right,right);
    if(!std::isfinite(r2)||r2<1.e-6f)return;
    right/=std::sqrt(r2);
    up-=right*glm::dot(up,right);
    const float u2=glm::dot(up,up);
    if(!std::isfinite(u2)||u2<1.e-6f)return;
    up/=std::sqrt(u2);
    auto normal=glm::cross(right,up);
    if(glm::dot(normal,camera-f.origin)<0.f){right=-right;normal=-normal;}

    const auto ink=[](int id){
        const auto uv=get_block_props(static_cast<Block_Types>(id)).uv_top;
        return glm::vec2((uv.x+uv.z)*.5f,(uv.y+uv.w)*.5f);
    };
    const bool amber=f.tone==Tone::Amber,azure=f.tone==Tone::Azure;
    const glm::vec2 tip=amber?ink(466):azure?ink(465):ink(262);
    const glm::vec2 wake=amber?ink(463):azure?ink(471):ink(468);
    const auto point=[&](glm::vec3 center,float size,glm::vec2 uv){
        const glm::vec3 to_eye=center-camera;
        const float d=std::sqrt(glm::dot(to_eye,to_eye));
        if(d<.70f||size<=0.f)return;
        // Roughly two pixels high at 720p and default FOV; tails are smaller.
        const float side=std::min(.073f,d*.00185f)*size;
        const auto u=up*side,r=right*side;
        const auto vert=[&](glm::vec3 p){return Chunk_Vertex{
            p.x,p.y,p.z,uv.x,uv.y,normal.x,normal.y,normal.z,emissive_light};};
        const auto a=vert(center-r-u),b=vert(center+r-u),c=vert(center+r+u),d2=vert(center-r+u);
        vertices.insert(vertices.end(),{a,b,c,a,c,d2});
    };

    const float age=float(tick-f.tick)+std::clamp(alpha,0.f,1.f);
    if(age>=float(lifetime_ticks))return;
    if(age<float(ascent_ticks)){
        const float a=age/float(ascent_ticks);
        point(f.origin+vertical*(rise_blocks*a*(1.17f-.17f*a)),1.f,tip);
        return;
    }

    const auto center=f.origin+vertical*rise_blocks;
    const float t=(age-float(ascent_ticks))*.05f;
    // Rotate the irregular field once per launch, without drawing a ring.
    const float turn=float(f.tick%19u)*.329f;
    const float x=std::cos(turn),z=std::sin(turn);
    for(unsigned i=0;i<velocities.size();++i){
        const auto v=velocities[i];
        const glm::vec3 speed{x*v.x-z*v.z,v.y,z*v.x+x*v.z};
        const float life=1.03f+.065f*float((3u*i+1u)%6u);
        const auto dot_at=[&](float time,float size,glm::vec2 color){
            if(time<0.f||time>=life)return;
            const float fade=std::clamp((life-time)/.54f,0.f,1.f);
            point(path(center,speed,time),size*fade,color);
        };
        // Older samples of the same ballistic path form a dotted tail.
        for(size_t j=tail_delays.size();j>0;--j)
            dot_at(t-tail_delays[j-1],tail_sizes[j-1],wake);
        dot_at(t,1.f,tip);
    }
}
}
