#pragma once
#include "world/blocks/Sign_Text.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"

namespace Sign_Text {
inline void append_ink(std::vector<Chunk_Vertex>& out,const Visual& board,glm::vec3 eye){
    constexpr glm::vec3 normals[]{{0,0,-1},{1,0,0},{0,0,1},{-1,0,0}};
    const auto normal=normals[board.facing&3];
    const auto right=glm::cross(glm::vec3(0,1,0),normal);
    const auto center=glm::vec3(board.p)+glm::vec3(.5f,board.hanging?.5f:.6875f,.5f)+normal*.064f;
    if(glm::dot(eye-center,normal)<=0.f)return;
    static const auto ink=[] {
        std::array<glm::vec4,0x452> out{};
        const auto* atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");
        if(!atlas)return out;
        for(unsigned k=33;k<out.size();++k){
            if(!Utf8::is_supported_by_font(k))continue;
            const auto name="sign_ink_"+std::to_string(k);
            glm::vec4 info;
            if(!atlas->get_sprite_pixel_rect(name,info))continue;
            auto uv=atlas->get_uv_coords(name);
            uv.z=std::lerp(uv.x,uv.z,8.f/16);
            uv.y=std::lerp(uv.w,uv.y,9.f/16);
            out[k]=uv;
        }
        return out;
    }();
    constexpr float width=.054f,height=.086f,lineStep=.105f;
    for(unsigned row=0;row<board.lines.size();++row){
        const auto& text=board.lines[row];
        float x=-width*float(Utf8::length(text))*.5f;
        const float y=.205f-float(row)*lineStep;
        for(std::size_t i=0;i<text.size();x+=width){
            const auto k=Utf8::next(text,i);
            if(k>=ink.size()||ink[k]==glm::vec4(0))continue;
            const auto uv=ink[k];
            auto v=[&](float a,float b,float u,float w){
                const auto p=center+a*right+glm::vec3(0,b,0);
                return Chunk_Vertex{p.x,p.y,p.z,u,w,normal.x,normal.y,normal.z,board.packedLight};
            };
            const auto tl=v(x,y,uv.x,uv.w),tr=v(x+width,y,uv.z,uv.w);
            const auto bl=v(x,y-height,uv.x,uv.y),br=v(x+width,y-height,uv.z,uv.y);
            out.insert(out.end(),{tl,bl,br,tl,br,tr});
        }
    }
}
}
