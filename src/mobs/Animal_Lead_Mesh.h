#pragma once
#include "mobs/Animal_Lead.h"
#include "world/chunks/Chunk.h"

namespace Animal_Lead {
inline void append(std::vector<Chunk_Vertex>& out,const Visual& line){
    constexpr int segments=6;
    const auto d=line.anchor-line.animal;
    const float length2=glm::dot(d,d);
    if(length2<.04f||length2>225.f)return;
    const auto uv=get_block_props(Block_Types::Spruce_Log).uv_top;
    const auto side0=glm::cross(d,glm::vec3(0,1,0));
    const auto a=glm::dot(side0,side0)>.001f?glm::normalize(side0):glm::vec3(1,0,0);
    const auto b=glm::normalize(glm::cross(d,a));
    const auto curve=[&](float t){return glm::mix(line.animal,line.anchor,t)-glm::vec3(0,.42f*t*(1-t),0);};
    const auto put=[&](glm::vec3 from,glm::vec3 to,glm::vec3 across,glm::vec3 normal){
        constexpr float half=.016f;
        const auto v=[&](glm::vec3 p,float u,float t){return Chunk_Vertex{p.x,p.y,p.z,u,t,normal.x,normal.y,normal.z,line.light};};
        const auto diff=across*half;
        const auto p=v(from-diff,uv.x,uv.y),q=v(from+diff,uv.z,uv.y);
        const auto r=v(to+diff,uv.z,uv.w),s=v(to-diff,uv.x,uv.w);
        out.insert(out.end(),{p,q,r,p,r,s,p,r,q,p,s,r});
    };
    for(int k=0;k<segments;++k){
        const auto from=curve(float(k)/segments),to=curve(float(k+1)/segments);
        put(from,to,a,b);put(from,to,b,a);
    }
}
}
