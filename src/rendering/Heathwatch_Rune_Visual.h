#pragma once

#include "entities/hostile/Heathwatch_Weaver.h"
#include "world/chunks/Chunk.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace Heathwatch_Rune_Visual {
// Shared item batch on both renderers. Brackets enclose the true hit radius.
inline constexpr unsigned budget=8;
inline constexpr unsigned quad_cap=18;
inline void append(std::vector<Chunk_Vertex>& out,glm::vec3 center,float progress,
                   Heathwatch_Weaver::Mark phase,glm::vec3 eye,float seconds,float radius=Heathwatch_Weaver::radius) {
    using Heathwatch_Weaver::Mark;
    if(phase==Mark::None||!std::isfinite(progress)||!(radius>0.f&&radius<=8.f))return;
    const auto d=eye-center;
    if(glm::dot(d,d)>46.f*46.f)return;
    const bool impact=phase==Mark::Impact;
    const float alpha=std::clamp(progress,0.f,1.f);
    const float edge=radius+.025f;
    const float width=impact?.055f+alpha*.059f:.048f+alpha*.031f;
    const float length=impact?.39f+.45f*alpha:.30f+.31f*alpha;
    const auto ink=[](Block_Types id){
        const auto uv=get_block_props(id).uv_top;
        return glm::vec2((uv.x+uv.z)*.5f,(uv.y+uv.w)*.5f);
    };
    // Warm existing voxel palette; fixed emissive detail, no world illumination.
    const auto amber=ink(static_cast<Block_Types>(alpha>.5f||impact?466:463));
    const auto pale=ink(Block_Types::White_Wool);
    const auto quad=[&](float x0,float z0,float x1,float z1,float y,glm::vec2 uv){
        const auto vertex=[&](float x,float z){return Chunk_Vertex{
            center.x+x,center.y+y,center.z+z,uv.x,uv.y,0.f,1.f,0.f,256.f};};
        const auto a=vertex(x0,z0),b=vertex(x0,z1),c=vertex(x1,z1),dd=vertex(x1,z0);
        out.insert(out.end(),{a,b,c,a,c,dd});
    };
    for(int x:{-1,1})for(int z:{-1,1}){
        const float xx=float(x)*edge,zz=float(z)*edge;
        quad(std::min(xx,xx-x*length)-width*.5f,zz-width*.5f,
             std::max(xx,xx-x*length)+width*.5f,zz+width*.5f,.033f,amber);
        quad(xx-width*.5f,std::min(zz,zz-z*length)-width*.5f,
             xx+width*.5f,std::max(zz,zz-z*length)+width*.5f,.039f,amber);
        const float b=.042f+(impact?.075f*alpha:.027f*alpha);
        const float y=.10f+(.11f+.04f*std::cos(seconds*9.f+float(x-z)))*alpha;
        quad(xx-x*.16f-b,zz-z*.16f-b,xx-x*.16f+b,zz-z*.16f+b,y,pale);
    }
    // A level first-person camera cannot see a marker directly below its
    // feet. Four lifted keys at the edges are also readable without looking down.
    static constexpr std::array<glm::vec2,4> directions{{{-1,0},{1,0},{0,-1},{0,1}}};
    for(const auto step:directions){
        const glm::vec3 pos=center+glm::vec3(step.x*edge,.82f+.20f*alpha,step.y*edge);
        glm::vec3 normal{eye.x-pos.x,0.f,eye.z-pos.z};
        const float len=glm::dot(normal,normal);
        normal=len>.0001f?normal/std::sqrt(len):glm::vec3(0.f,0.f,1.f);
        const glm::vec3 side{normal.z,0.f,-normal.x};
        const glm::vec3 r=side*(impact?.062f+.029f*alpha:.046f+.016f*alpha);
        const glm::vec3 u{0,.054f+.051f*alpha,0};
        const auto vertex=[&](glm::vec3 p){return Chunk_Vertex{
            p.x,p.y,p.z,pale.x,pale.y,normal.x,0.f,normal.z,256.f};};
        const auto a=vertex(pos-r-u),b=vertex(pos+r-u),c=vertex(pos+r+u),dd=vertex(pos-r+u);
        out.insert(out.end(),{a,b,c,a,c,dd});
    }
    const float c=impact?.40f+.19f*alpha:.15f+.16f*alpha;
    quad(-c,-width*.5f,c,width*.5f,.045f,pale);
    quad(-width*.5f,-c,width*.5f,c,.051f,pale);
}
}
