#pragma once
#include "world/blocks/Chest_Visual.h"
#include "world/chunks/Chunk.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace Chest_Lid_Visual {
struct Neighbor { Block_Types type=Block_Types::Air; uint8_t meta=0; };
struct Pose {
    glm::ivec3 cell{};
    Block_Types type=Block_Types::Air;
    uint8_t meta=0;
    float previous=0.f,current=0.f;
    float brightness=1.f;
    std::array<Neighbor,6> neighbors{};
};
inline constexpr std::array<glm::ivec3,6> direction{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}};
inline float openness(const Pose& pose,float alpha) {
    return std::clamp(std::lerp(pose.previous,pose.current,std::clamp(alpha,0.f,1.f)),0.f,1.f);
}

inline bool append(std::vector<Chunk_Vertex>& out,const Pose& pose,float alpha) {
    const float open=openness(pose,alpha);
    if(!shared_chest_block(pose.type)||!(open>0.f))return false;
    const float a=open*1.22173048f, c=std::cos(a),s=std::sin(a); // 70 degrees
    // Converge onto the terrain cube as the phase reaches zero. This avoids
    // a footprint jump the moment the static representation is exchanged.
    const float margin=.045f*open,lid_top=1.f-margin;
    constexpr float body_top=.725f;
    const float lid_bottom=body_top+.008f*open;
    const unsigned facing=Chest_Visual::facing(pose.meta);
    constexpr int front_faces[]{Block_Face::neg_z,Block_Face::pos_x,Block_Face::pos_z,Block_Face::neg_x};
    const glm::vec3 front(direction[front_faces[facing]]),up(0,1,0),origin(pose.cell);
    const glm::vec3 hinge=glm::vec3(.5f,lid_top,.5f)-front*(.5f-margin);
    const bool along_x=Chest_Visual::along_x(facing);
    const int seam=!Chest_Visual::joined(pose.meta)?-1:
        (along_x?Block_Face::pos_x:Block_Face::pos_z)+Chest_Visual::half(pose.meta);
    const auto rotate=[&](glm::vec3 v) {
        const float d=glm::dot(v,front), h=v.y;
        return v + front*(d*c-h*s-d) + up*(d*s+h*c-h);
    };
    const auto quad=[&](glm::vec3 lo,glm::vec3 hi,const glm::vec3& block_origin,
                         Block_Types type,uint8_t meta,int face,bool hinged,bool crop_y,
                         bool interior=false,bool rim=false) {
        bool quarter=false;
        const glm::vec4 uv=get_block_props(type).resolve_face_uv(face,meta,quarter);
        const int axis=face/2,uaxis=axis==0?2:0,vaxis=axis==1?2:1;
        const glm::vec3 n(direction[face]), normal=hinged?rotate(n):n;
        std::array<Chunk_Vertex,4> vs{};
        for(int i=0;i<4;++i){
            const bool hi_u=(i&1)!=0, hi_v=(i&2)!=0;
            glm::vec3 p=lo;
            p[axis]=(face&1)?lo[axis]:hi[axis];
            p[uaxis]=hi_u?hi[uaxis]:lo[uaxis];
            p[vaxis]=hi_v?hi[vaxis]:lo[vaxis];
            float u=hi_u?1.f:0.f, v=axis==1?(hi_v?0.f:1.f):(crop_y?p.y:(hi_v?1.f:0.f));
            if(rim&&axis==1){u=p[uaxis];v=1.f-p[vaxis];}
            if(quarter){const float old=u;u=v;v=1.f-old;}
            const auto pos=block_origin+(hinged?hinge+rotate(p-hinge):p);
            const int packed=int(pose.brightness);
            const float light=interior?float((((packed>>4)*3/5)<<4)|((packed&15)*3/5)):pose.brightness;
            vs[i]={pos.x,pos.y,pos.z,std::lerp(uv.x,uv.z,u),std::lerp(uv.y,uv.w,v),
                   normal.x,normal.y,normal.z,light};
        }
        // Template order follows the atlas coordinates; flip triangles on the faces
        // whose texture axes oppose outward winding.
        if(face==Block_Face::neg_x||face==Block_Face::neg_y||face==Block_Face::pos_z)
            out.insert(out.end(),{vs[0],vs[1],vs[3],vs[0],vs[3],vs[2]});
        else out.insert(out.end(),{vs[0],vs[3],vs[1],vs[0],vs[2],vs[3]});
    };
    glm::vec3 lo(margin,.015f*open,margin),hi(1.f-margin,body_top,1.f-margin);
    if(seam>=0){
        if(seam&1)lo[seam/2]=0.f;
        else hi[seam/2]=1.f;
    }
    for(int face=0;face<6;++face) {
        if(face==seam)continue; // both lids rotate together across their shared edge
        if(face!=Block_Face::pos_y)quad(lo,hi,origin,pose.type,pose.meta,face,false,true);
        auto l=lo,h=hi;l.y=lid_bottom;h.y=lid_top;
        quad(l,h,origin,pose.type,pose.meta,face,true,true);
    }
    // The body is a box, not a second closed chest. Four narrow lip strips
    // surround a recessed floor and inward faces. A double chest omits those
    // strips/faces on the join so the two halves share one cavity.
    constexpr float wall=.0875f;
    glm::vec3 inner_lo=lo+glm::vec3(wall,0,wall),inner_hi=hi-glm::vec3(wall,0,wall);
    inner_lo.y=.12f*open+.20f*(1.f-open);
    if(seam>=0)((seam&1)?inner_lo:inner_hi)[seam/2]=((seam&1)?lo:hi)[seam/2];
    auto floor=inner_hi;
    floor.y=inner_lo.y;
    quad(inner_lo,floor,origin,pose.type,pose.meta,Block_Face::pos_y,false,true,true,true);
    for(const int face:{Block_Face::pos_x,Block_Face::neg_x,Block_Face::pos_z,Block_Face::neg_z}){
        if(face==seam)continue;
        const int axis=face/2;
        const bool negative=(face&1)!=0;
        auto l=inner_lo,h=inner_hi;
        l[axis]=h[axis]=negative?inner_lo[axis]:inner_hi[axis];
        quad(l,h,origin,pose.type,pose.meta,face^1,false,true,true);
        // X strips are full depth; Z strips occupy only the middle width.
        if(axis==0){l.z=lo.z;h.z=hi.z;}
        if(negative)l[axis]=lo[axis];else h[axis]=hi[axis];
        quad(l,h,origin,pose.type,pose.meta,Block_Face::pos_y,false,true,false,true);
    }
    for(int face=0;face<6;++face) {
        const auto& other=pose.neighbors[face];
        if(face==seam||other.type==Block_Types::Air)continue;
        const auto& p=get_block_props(other.type);
        if(!p.is_solid||p.is_transparent||p.mesh_type!=Block_Mesh_Type::Solid||p.shape!=Block_Shape::None)continue;
        // The stock mesher hid this face against the full chest cube. Pull the
        // restored face fractionally into its own block to avoid a duplicate
        // coplanar draw from an older, asynchronously published chunk mesh.
        const glm::vec3 d(direction[face]);
        quad(glm::vec3(0),glm::vec3(1),origin+d*1.001f,other.type,other.meta,face^1,false,false);
    }
    return true;
}
}
