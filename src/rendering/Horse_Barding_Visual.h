#pragma once
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/animals/Horse_Barding.h"
#include "utils/configs/Config_Mobs.h"
#include "world/chunks/Chunk.h"
#include "world/blocks/Wool_Carpet.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace Horse_Barding_Visual {
struct Pose {
    glm::vec3 before{},now{};
    float yaw=0.f;
    Block_Types armor=Block_Types::Air;
    float light=15.f;
    float roll=0.f; // degrees, matching Mob::make_model_matrix
    bool panniers=false;
    bool llama=false;
    Block_Types carpet=Block_Types::Air;
    bool saddle=false;
};
inline void append(std::vector<Chunk_Vertex>& out,const Pose& pose,float alpha) {
    const char* tile=nullptr;
    const bool draped=pose.llama&&Wool_Carpet::is(pose.carpet);
    const bool saddle=pose.saddle&&!pose.llama;
    if(pose.panniers)tile="oc_pack_donkey_bag";
    else if(draped)tile=nullptr;
    else switch(pose.armor){
        case Horse_Barding::iron: tile="oc_barding_iron_plate"; break;
        case Horse_Barding::gilded: tile="oc_barding_gilded_plate"; break;
        case Horse_Barding::diamond: tile="oc_barding_diamond_plate"; break;
        default:if(!saddle)return; break;
    }
    const auto* atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");
    if(!atlas)return;
    auto rect=draped?get_block_props(pose.carpet).uv_top:atlas->get_uv_coords(tile?tile:"oc_equine_saddle_leather");
    if(rect.x==rect.z||rect.y==rect.w)return;
    const auto origin=glm::mix(pose.before,pose.now,std::clamp(alpha,0.f,1.f));
    const float rad=glm::radians(pose.yaw),s=std::sin(rad),c=std::cos(rad);
    const float roll=glm::radians(pose.roll),rs=std::sin(roll),rc=std::cos(roll);
    const auto rotate=[&](const glm::vec3& in){
        const glm::vec3 p(rc*in.x-rs*in.y,rs*in.x+rc*in.y,in.z);
        return glm::vec3(c*p.x+s*p.z,p.y,-s*p.x+c*p.z);
    };
    const glm::vec3 pivot(0.f,Config::horse_height*.5f,0.f);
    constexpr std::array<glm::vec3,6> normals{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}};
    const auto box=[&](glm::vec3 lo,glm::vec3 hi) {
        for(int f=0;f<6;++f){
            const int axis=f/2,u=axis==0?2:0,v=axis==1?2:1;
            const auto n=rotate(normals[f]);
            std::array<Chunk_Vertex,4> q{};
            for(int i=0;i<4;++i){
                glm::vec3 p=lo;
                p[axis]=(f&1)?lo[axis]:hi[axis];p[u]=(i&1)?hi[u]:lo[u];p[v]=(i&2)?hi[v]:lo[v];
                p=origin+pivot+rotate(p-pivot);
                q[i]={p.x,p.y,p.z,(i&1)?rect.z:rect.x,(i&2)?rect.w:rect.y,n.x,n.y,n.z,pose.light};
            }
            if(f==1||f==3||f==4)out.insert(out.end(),{q[0],q[1],q[3],q[0],q[3],q[2]});
            else out.insert(out.end(),{q[0],q[3],q[1],q[0],q[2],q[3]});
        }
    };
    if(saddle){
        const auto gear_rect=rect;
        rect=atlas->get_uv_coords("oc_equine_saddle_leather");
        if(rect.x!=rect.z&&rect.y!=rect.w){
            box({-.255f,1.16f,-.255f},{.255f,1.282f,.255f});
            box({-.22f,1.282f,-.25f},{.22f,1.335f,-.13f});
            box({-.215f,1.282f,.14f},{.215f,1.322f,.25f});
            box({-.307f,1.03f,-.21f},{-.24f,1.21f,.20f});
            box({.24f,1.03f,-.21f},{.307f,1.21f,.20f});
        }
        rect=atlas->get_uv_coords("oc_equine_saddle_strap");
        if(rect.x!=rect.z&&rect.y!=rect.w){
            box({-.317f,.80f,-.065f},{-.278f,1.16f,.065f});
            box({.278f,.80f,-.065f},{.317f,1.16f,.065f});
        }
        rect=gear_rect;
        if(!tile&&!draped)return;
    }
    if(draped){
        box({-.385f,1.254f,-.36f},{.385f,1.282f,.31f});
        box({-.397f,.80f,-.36f},{-.374f,1.26f,.31f});
        box({ .374f,.80f,-.36f},{ .397f,1.26f,.31f});
        if(!pose.panniers)return;
        rect=atlas->get_uv_coords("oc_pack_donkey_bag");
        if(rect.x==rect.z||rect.y==rect.w)return;
    }
    if(pose.panniers&&pose.llama){
        box({-.57f,.68f,-.38f},{-.347f,1.17f,.38f});
        box({ .347f,.68f,-.38f},{ .57f,1.17f,.38f});
        box({-.38f,draped?1.284f:1.255f,-.31f},{.38f,draped?1.31f:1.28f,.31f});
        return;
    }
    if(pose.panniers){
        box({-.414f,.76f,-.465f},{-.237f,1.14f,.225f});
        box({ .237f,.76f,-.465f},{ .414f,1.14f,.225f});
        return;
    }
    // Adult in model coordinates (feet y=0, head +Z). Thin flank shells float
    // just outside +/-0.278; the ridge plate sits above the rear torso line.
    // Avoid the head and legs completely; breast trim stops below the neck.
    box({-.318f,.946f,-.62f},{-.262f,1.174f,.41f});
    box({ .262f,.946f,-.62f},{ .318f,1.174f,.41f});
    box({-.257f,1.168f,-.62f},{ .257f,1.221f,.20f});
    box({-.214f,.970f,.48f},{ .214f,1.164f,.568f});
}
}
