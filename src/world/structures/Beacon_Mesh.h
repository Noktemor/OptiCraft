#pragma once
#include "world/chunks/Chunk.h"
#include "world/structures/Beacon_Logic.h"
#include "world/structures/Beacon_Beam.h"
#include "rendering/Item_Tint_Range.h"

namespace Beacon_Mesh {
inline void append(std::vector<Chunk_Vertex>& out,const Beacon_Beam::Segment& segment,std::vector<Item_Tint_Range>* tints=nullptr) {
    const float h=float(segment.height);
    if(h<=0.f)return;
    const auto first=out.size();
    const auto uv=get_block_props(Block_Types::White_Wool).uv_icon;
    const auto u=(uv.x+uv.z)*.5f,v=(uv.y+uv.w)*.5f;
    const glm::vec3 center=glm::vec3(segment.bottom)+glm::vec3(.5f,0.f,.5f);
    constexpr float w=.075f;
    constexpr glm::vec3 edge[]={{-w,0,-w},{-w,0,w},{w,0,w},{w,0,-w}};
    const glm::vec3 up{0,h,0};
    for(unsigned i=0;i<4;++i){
        const auto a=center+edge[i],b=center+edge[(i+1)&3u];
        const auto normal=glm::normalize(glm::cross(b-a,up));
        const auto vt=[&](glm::vec3 p){return Chunk_Vertex{p.x,p.y,p.z,u,v,normal.x,normal.y,normal.z,255.f};};
        out.insert(out.end(),{vt(a),vt(b+up),vt(a+up),vt(a),vt(b),vt(b+up)});
    }
    Item_Tint::mark(tints,first,out.size(),segment.pigment);
}
}
