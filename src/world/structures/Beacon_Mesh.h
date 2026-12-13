#pragma once
#include "world/chunks/Chunk.h"
#include "world/structures/Beacon_Logic.h"

namespace Beacon_Mesh {
inline void append(std::vector<Chunk_Vertex>& out,glm::ivec3 cell) {
    const float h=float(std::min(64,Config::world_max_y-cell.y));
    if(h<=1.f)return;
    const auto uv=get_block_props(Beacon_Logic::block).uv_icon;
    const auto u=(uv.x+uv.z)*.5f,v=(uv.y+uv.w)*.5f;
    const glm::vec3 center=glm::vec3(cell)+glm::vec3(.5f,1.f,.5f);
    constexpr float w=.075f;
    constexpr glm::vec3 edge[]={{-w,0,-w},{-w,0,w},{w,0,w},{w,0,-w}};
    const glm::vec3 up{0,h,0};
    for(unsigned i=0;i<4;++i){
        const auto a=center+edge[i],b=center+edge[(i+1)&3u];
        const auto normal=glm::normalize(glm::cross(b-a,up));
        const auto vt=[&](glm::vec3 p){return Chunk_Vertex{p.x,p.y,p.z,u,v,normal.x,normal.y,normal.z,255.f};};
        out.insert(out.end(),{vt(a),vt(b+up),vt(a+up),vt(a),vt(b),vt(b+up)});
    }
}
}
