#pragma once
#include "world/blocks/Torch_Flame.h"
#include "world/chunks/Chunk.h"
#include <cmath>

// Camera-facing pixel embers share the existing dynamic item draw on both
// backends. A stateless cycle avoids entities, world reads and lifetime lists.
namespace Torch_Particles {
inline void append(std::vector<Chunk_Vertex>& verts,const Torch_Flame::Emitter& emitter,
                   glm::vec3 right,glm::vec3 up,float seconds) {
    const auto tip=emitter.tip();
    const auto normal=glm::cross(right,up);
    const auto p=emitter.cell;
    uint32_t seed=uint32_t(p.x)*0x9e3779b9u^uint32_t(p.y)*0x85ebca6bu^uint32_t(p.z)*0xc2b2ae35u;
    seed^=seed>>16u;
    const float offset=float(seed&1023u)/1024.f;
    for(int i=0;i<4;++i){
        const bool smoke=i>=2;
        const float t=seconds*(smoke?.80f:1.85f)+offset+float(i)*.43f;
        const float phase=t-std::floor(t);
        const float angle=float((seed>>10u)&1023u)*.006135923f+float(i)*2.39996f+phase;
        const float spread=(smoke?.04f:.025f)+(smoke?.15f:.07f)*phase;
        const glm::vec3 center=tip+glm::vec3(std::cos(angle)*spread,
            .026f+phase*(smoke?.61f:.31f)+(smoke?.09f:0.f),std::sin(angle)*spread);
        const float half=smoke?.011f+.036f*std::sin(phase*3.14159265f):.014f+.021f*(1.f-phase);
        const auto r=right*half,u=up*half;
        const uint16_t id=smoke?(phase>.57f?470u:469u):
            emitter.copper?(phase>.46f?262u:463u):(phase>.46f?463u:466u);
        const auto uv=get_block_props(static_cast<Block_Types>(id)).uv_top;
        const float s=(uv.x+uv.z)*.5f,v=(uv.y+uv.w)*.5f;
        const float light=smoke?204.f:255.f;
        const auto vertex=[&](glm::vec3 a){return Chunk_Vertex{a.x,a.y,a.z,s,v,normal.x,normal.y,normal.z,light};};
        const auto a=vertex(center-r-u),b=vertex(center+r-u),c=vertex(center+r+u),d=vertex(center-r+u);
        verts.insert(verts.end(),{a,b,c,a,c,d});
    }
}
}
