#pragma once
#include "world/transport/Rail_Cart_Visual.h"
#include "world/chunks/Chunk.h"
#include <cmath>

namespace Rail_Cart_Mesh {
inline void append(std::vector<Chunk_Vertex>& out,const Rail_Cart_Visual& cart,float alpha,bool boat=false){
    const auto centre=glm::mix(cart.previous,cart.position,alpha);
    auto f=cart.forward;
    if(boat){
        const float yaw=cart.previous_heading+alpha*std::remainder(cart.heading-cart.previous_heading,6.2831853f);
        f={std::sin(yaw),0,-std::cos(yaw)};
    }
    const auto r=glm::normalize(glm::cross(f,glm::vec3(0,1,0)));
    const auto u=glm::cross(r,f);
    // Local frame uses -Z as the forward axis, matching the camera/mob model convention.
    const auto dir=[&](glm::vec3 d){return r*d.x+u*d.y-f*d.z;};
    const auto box=[&](glm::vec3 lo,glm::vec3 hi,glm::vec4 uv){
        const auto P=[&](float x,float y,float z){return centre+dir(glm::vec3(x,y,z));};
        const auto quad=[&](glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d,glm::vec3 n){
            n=dir(n);const float l=cart.packed_light;
            const Chunk_Vertex v0{a.x,a.y,a.z,uv.x,uv.y,n.x,n.y,n.z,l},
                v1{b.x,b.y,b.z,uv.z,uv.y,n.x,n.y,n.z,l},v2{c.x,c.y,c.z,uv.z,uv.w,n.x,n.y,n.z,l},
                v3{d.x,d.y,d.z,uv.x,uv.w,n.x,n.y,n.z,l};
            out.insert(out.end(),{v0,v1,v2,v0,v2,v3});
        };
        const float x=lo.x,y=lo.y,z=lo.z,X=hi.x,Y=hi.y,Z=hi.z;
        quad(P(x,y,Z),P(X,y,Z),P(X,Y,Z),P(x,Y,Z),{0,0,1});
        quad(P(X,y,z),P(x,y,z),P(x,Y,z),P(X,Y,z),{0,0,-1});
        quad(P(X,y,Z),P(X,y,z),P(X,Y,z),P(X,Y,Z),{1,0,0});
        quad(P(x,y,z),P(x,y,Z),P(x,Y,Z),P(x,Y,z),{-1,0,0});
        quad(P(x,Y,Z),P(X,Y,Z),P(X,Y,z),P(x,Y,z),{0,1,0});
        quad(P(x,y,z),P(X,y,z),P(X,y,Z),P(x,y,Z),{0,-1,0});
    };
    if(boat){
        const auto wood=get_block_props(Block_Types::Spruce_Planks).uv_top;
        const auto trim=get_block_props(Block_Types::Birch_Log).uv_top;
        const auto dark=get_block_props(Block_Types::Spruce_Log).uv_top;
        box({-.37f,-.13f,-.51f},{.37f,.025f,.54f},wood);
        for(float x:{-.44f,.36f}){
            box({x,-.07f,-.52f},{x+.08f,.23f,.51f},wood);
            box({x-.02f,.21f,-.53f},{x+.10f,.28f,.52f},trim);
        }
        box({-.36f,-.06f,-.55f},{.36f,.25f,-.48f},wood);
        box({-.24f,-.035f,-.65f},{.24f,.25f,-.53f},trim);
        box({-.13f,-.035f,-.72f},{.13f,.24f,-.65f},dark);
        box({-.36f,-.07f,.51f},{.36f,.24f,.59f},wood);
        box({-.35f,.12f,-.10f},{.35f,.19f,.095f},trim);
        // Short oars held alongside the boat, separate from hull collisions.
        for(float sx:{-1.f,1.f}){
            float x=sx*.44f;
            box({x-.022f,.21f,-.08f},{x+.022f,.255f,.34f},dark);
            box({x-.046f,.20f,.32f},{x+.046f,.265f,.51f},trim);
        }
        return;
    }
    const auto iron=get_block_props(Block_Types::Anvil).uv_top;
    const auto dark=get_block_props(Block_Types::Deep_Stone).uv_top;
    const auto wood=get_block_props(Block_Types::Spruce_Planks).uv_top;
    box({-.43f,.05f,-.46f},{.43f,.16f,.46f},wood);
    box({-.45f,.13f,-.48f},{-.36f,.52f,.48f},iron);
    box({.36f,.13f,-.48f},{.45f,.52f,.48f},iron);
    box({-.36f,.13f,-.48f},{.36f,.52f,-.38f},iron);
    box({-.36f,.13f,.38f},{.36f,.52f,.48f},iron);
    if(cart.blast){
        const auto& block=get_block_props(Block_Types::Dynamite);
        const auto flash=get_block_props(Block_Types::Snow_Block).uv_top;
        box({-.31f,.14f,-.32f},{.31f,.73f,.32f},cart.blast_flash?flash:block.uv_side);
        box({-.312f,.73f,-.322f},{.312f,.755f,.322f},cart.blast_flash?flash:block.uv_top);
    }
    if(cart.engine){
        const auto& furnace=get_block_props(Block_Types::Furnace);
        box({-.30f,.14f,-.31f},{.30f,.68f,.31f},furnace.uv_side);
        box({-.305f,.68f,-.315f},{.305f,.72f,.315f},furnace.uv_top);
        const auto face=cart.fired?furnace.active_textures.front:furnace.uv_icon;
        box({-.29f,.17f,.312f},{.29f,.66f,.327f},face);
    }
    if(cart.hopper){
        // A recessed funnel with a hollow opening, not the closed freight chest.
        box({-.13f,.18f,-.13f},{.13f,.38f,.13f},dark);
        box({-.22f,.31f,-.22f},{.22f,.43f,.22f},iron);
        for(float x:{-.30f,.22f})box({x,.40f,-.30f},{x+.08f,.66f,.30f},iron);
        for(float z:{-.30f,.22f})box({-.22f,.40f,z},{.22f,.66f,z+.08f},iron);
    }
    if(cart.freight&&!cart.hopper){
        const auto& chest=get_block_props(Block_Types::Chest);
        box({-.30f,.14f,-.32f},{.30f,.64f,.32f},chest.uv_side);
        box({-.312f,.64f,-.332f},{.312f,.72f,.332f},chest.uv_top);
        const auto buckle=get_block_props(Block_Types::Gold_Ingot).uv_top;
        box({-.055f,.56f,.32f},{.055f,.69f,.345f},buckle);
    }
    for(float x:{-.34f,.34f})for(float z:{-.30f,.30f})
        box({x-.095f,-.05f,z-.105f},{x+.095f,.10f,z+.105f},dark);
}
}
