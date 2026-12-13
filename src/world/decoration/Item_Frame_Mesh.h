#pragma once
#include "world/decoration/Item_Frame_Visual.h"
#include "world/chunks/Chunk.h"
#include <cmath>

namespace Item_Frame_Mesh {
inline void append(std::vector<Chunk_Vertex>& out,const Item_Frame_Visual& frame){
    const glm::vec3 r=glm::cross(glm::vec3(0,1,0),frame.normal),u{0,1,0};
    const auto quad=[&](float size,float depth,float angle,glm::vec4 uv){
        const float c=std::cos(angle),s=std::sin(angle);
        const auto emit=[&](float x,float y,float U,float V){
            const auto p=frame.center+frame.normal*depth+r*(c*x-s*y)+u*(s*x+c*y);
            return Chunk_Vertex{p.x,p.y,p.z,U,V,frame.normal.x,frame.normal.y,frame.normal.z,frame.light};
        };
        const auto a=emit(-size,-size,uv.x,uv.y),b=emit(size,-size,uv.z,uv.y),
                   c0=emit(size,size,uv.z,uv.w),d=emit(-size,size,uv.x,uv.w);
        out.insert(out.end(),{a,b,c0,a,c0,d});
    };
    quad(.352f,0.f,0.f,get_block_props(Block_Types::Item_Frame).uv_icon);
    if(frame.item!=Block_Types::Air)
        quad(.172f,.009f,float(frame.angle)*.7853981634f,get_block_props(frame.item).uv_icon);
}
}
