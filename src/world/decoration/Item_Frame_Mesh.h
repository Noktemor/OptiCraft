#pragma once
#include "world/decoration/Item_Frame_Visual.h"
#include "world/decoration/Item_Frames.h"
#include "world/decoration/Wall_Map_Visual.h"
#include "world/chunks/Chunk.h"
#include "rendering/Item_Tint_Range.h"
#include <cmath>

namespace Item_Frame_Mesh {
inline void append(std::vector<Chunk_Vertex>& out,const Item_Frame_Visual& frame,std::vector<Item_Tint_Range>* tints=nullptr){
    const glm::vec3 r=glm::cross(glm::vec3(0,1,0),frame.normal),u{0,1,0};
    const auto quad=[&](float sx,float sy,float depth,float angle,glm::vec4 uv){
        const float c=std::cos(angle),s=std::sin(angle);
        const auto emit=[&](float x,float y,float U,float V){
            const auto p=frame.center+frame.normal*depth+r*(c*x-s*y)+u*(s*x+c*y);
            return Chunk_Vertex{p.x,p.y,p.z,U,V,frame.normal.x,frame.normal.y,frame.normal.z,frame.light};
        };
        const auto a=emit(-sx,-sy,uv.x,uv.y),b=emit(sx,-sy,uv.z,uv.y),
                   c0=emit(sx,sy,uv.z,uv.w),d=emit(-sx,sy,uv.x,uv.w);
        out.insert(out.end(),{a,b,c0,a,c0,d});
    };
    if(frame.art){
        const auto& p=get_block_props(Block_Types::Wall_Art);
        const auto motif=Item_Frames::art_motif(frame.art);
        auto uv=motif==1?p.uv_side:(motif==2?p.uv_top:p.uv_bottom);
        const float width=float(Item_Frames::art_width(frame.art)),height=float(Item_Frames::art_height(frame.art));
        if(width>height){
            const float center=(uv.y+uv.w)*.5f,half=(uv.w-uv.y)*.5f*height/width;uv.y=center-half;uv.w=center+half;
        }else if(height>width){
            const float center=(uv.x+uv.z)*.5f,half=(uv.z-uv.x)*.5f*width/height;uv.x=center-half;uv.z=center+half;
        }
        quad(Item_Frames::art_radius+.5f*float(Item_Frames::art_width(frame.art)-1),
             Item_Frames::art_radius+.5f*float(Item_Frames::art_height(frame.art)-1),0.f,0.f,uv);
        return;
    }
    if(frame.map_slot){
        // A full tile with the old frame interaction radius. The chart
        // rotates by quarter turns in its plane; the eight stored angles
        // (and resulting comparator levels) remain unchanged.
        constexpr std::array<glm::vec2,4> corner{{{-.5f,-.5f},{.5f,-.5f},{.5f,.5f},{-.5f,.5f}}};
        constexpr std::array<glm::vec2,4> texel{{{0,1},{1,1},{1,0},{0,0}}};
        constexpr std::array<unsigned,6> indices{0,1,2,0,2,3};
        const float light=float(Wall_Map_Visual::item_tag+unsigned(*frame.map_slot)*Wall_Map_Visual::light_values)+frame.light;
        for(const unsigned i:indices){
            const auto p=frame.center+frame.normal*.009f+r*corner[i].x+u*corner[i].y;
            const auto uv=texel[(i+4u-(unsigned(frame.angle)&3u))&3u];
            out.push_back({p.x,p.y,p.z,uv.x,uv.y,frame.normal.x,frame.normal.y,frame.normal.z,light});
        }
        return;
    }
    quad(Item_Frames::frame_radius,Item_Frames::frame_radius,0.f,0.f,get_block_props(Block_Types::Item_Frame).uv_icon);
    if(frame.item!=Block_Types::Air) {
        // The published snapshot owns the neutral UV proof; the geometry
        // builder never reads the GL atlas or needs a graphics context.
        const bool dyed=Item_Tint::explicit_rgb(frame.pigment);
        const bool tinted=tints&&dyed&&frame.item_uv.has_value();
        const glm::vec4 icon=(frame.item_uv&&(!dyed||tinted))?*frame.item_uv:get_block_props(frame.item).uv_icon;
        const auto start=out.size();
        quad(.172f,.172f,.009f,float(frame.angle)*.7853981634f,icon);
        if(tinted)Item_Tint::mark(tints,start,out.size(),frame.pigment);
    }
}
}
