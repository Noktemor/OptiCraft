#pragma once
#include "world/decoration/Armor_Stand_Visual.h"
#include "world/chunks/Chunk.h"
#include "world/blocks/Chainmail_Armor.h"
#include "world/decoration/Headwear_Rules.h"
#include <array>
#include "rendering/atlas/Atlas_Registry.h"
#include "rendering/Leather_Visual.h"

namespace Armor_Stand_Mesh {
inline void append(std::vector<Chunk_Vertex>& out,const Armor_Stand_Visual& stand,std::vector<Item_Tint_Range>* tints=nullptr){
    const auto f=stand.forward;
    const glm::vec3 r{-f.z,0,f.x};
    const auto transform=[&](glm::vec3 p){return r*p.x+glm::vec3(0,p.y,0)-f*p.z;};
    const auto box=[&](glm::vec3 lo,glm::vec3 hi,glm::vec4 uniform,const std::array<glm::vec4,6>* faces=nullptr){
        unsigned face=0;
        const auto P=[&](float x,float y,float z){return stand.base+transform({x,y,z});};
        const auto quad=[&](glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d,glm::vec3 n){
            n=transform(n);const float l=stand.packed_light;
            const glm::vec4 uv=faces?(*faces)[face]:uniform;++face;
            const Chunk_Vertex v0{a.x,a.y,a.z,uv.x,uv.y,n.x,n.y,n.z,l},
              v1{b.x,b.y,b.z,uv.z,uv.y,n.x,n.y,n.z,l},
              v2{c.x,c.y,c.z,uv.z,uv.w,n.x,n.y,n.z,l},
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
    const auto wood=get_block_props(Block_Types::Spruce_Planks).uv_top;
    const auto grip=get_block_props(Block_Types::Birch_Log).uv_top;
    const auto stone=get_block_props(Block_Types::Stone).uv_top;
    const auto dyed=[&](unsigned part){return Leather_Visual::icon(stand.gear[part],stand.pigments[part],"oc_leather_neutral_surface");};
    const auto material=[&](Block_Types type){
        const auto& props=get_block_props(type);
        const auto& name=props.name;
        if(Chainmail_Armor::is(type))if(const auto* atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");atlas&&atlas->has_sprite("oc_chainmail_weave"))return atlas->get_uv_coords("oc_chainmail_weave");
        if(name.starts_with("Leather"))return get_block_props(static_cast<Block_Types>(764)).uv_top;
        if(name.starts_with("Gold"))return get_block_props(static_cast<Block_Types>(258)).uv_top;
        if(name.starts_with("Diamond"))return get_block_props(static_cast<Block_Types>(745)).uv_top;
        if(type==Block_Types::Rift_Airfoil)return get_block_props(static_cast<Block_Types>(746)).uv_top;
        return get_block_props(static_cast<Block_Types>(257)).uv_top;
    };
    box({-.34f,0,-.29f},{.34f,.09f,.29f},stone);
    box({-.17f,.09f,-.055f},{-.085f,.84f,.055f},wood);
    box({.085f,.09f,-.055f},{.17f,.84f,.055f},wood);
    box({-.21f,.70f,-.085f},{.21f,.80f,.085f},grip);
    box({-.055f,.79f,-.055f},{.055f,1.65f,.055f},wood);
    box({-.31f,1.26f,-.082f},{.31f,1.35f,.082f},wood);
    box({-.060f,1.63f,-.060f},{.060f,1.76f,.060f},grip);
    if(const auto helm=stand.gear[0];helm!=Block_Types::Air){
        if(Headwear_Rules::cosmetic(helm)){
            // The stand transform already supplies the facing. Read the
            // block's local faces at direction zero, retaining all six
            // original pixel textures instead of the generic iron helmet.
            const auto& props=get_block_props(helm);
            std::array<glm::vec4,6> faces{};
            constexpr int local[6]={Block_Face::pos_z,Block_Face::neg_z,
                Block_Face::pos_x,Block_Face::neg_x,Block_Face::pos_y,Block_Face::neg_y};
            for(unsigned i=0;i<6;++i){bool rotated=false;faces[i]=props.resolve_face_uv(local[i],0,rotated);}
            const float radius=helm==Block_Types::Carved_Pumpkin?.25f:.205f;
            box({-radius,1.65f-radius,-radius},{radius,1.65f+radius,radius},faces[0],&faces);
        }else{
            const auto start=out.size();const auto tintUV=tints?dyed(0):std::nullopt;const auto t=tintUV?*tintUV:material(helm);
            box({-.18f,1.65f,-.176f},{.18f,1.79f,.17f},t);
            box({-.18f,1.49f,-.17f},{-.133f,1.65f,.18f},t);
            box({.133f,1.49f,-.17f},{.18f,1.65f,.18f},t);
            box({-.133f,1.52f,.125f},{.133f,1.65f,.18f},t);
            if(tintUV)Item_Tint::mark(tints,start,out.size(),stand.pigments[0]);
        }
    }
    if(const auto chest=stand.gear[1];chest!=Block_Types::Air){
        const auto start=out.size();const auto tintUV=tints?dyed(1):std::nullopt;const auto t=tintUV?*tintUV:material(chest);
        if(chest==Block_Types::Rift_Airfoil){
            box({-.27f,.77f,.08f},{-.028f,1.28f,.19f},t);
            box({.028f,.77f,.08f},{.27f,1.28f,.19f},t);
        }else{
            box({-.21f,.88f,-.15f},{.21f,1.30f,.15f},t);
            box({-.32f,1.15f,-.126f},{-.21f,1.35f,.12f},t);
            box({.21f,1.15f,-.126f},{.32f,1.35f,.12f},t);
        }
        if(tintUV)Item_Tint::mark(tints,start,out.size(),stand.pigments[1]);
    }
    if(stand.gear[2]!=Block_Types::Air){
        const auto start=out.size();const auto tintUV=tints?dyed(2):std::nullopt;const auto t=tintUV?*tintUV:material(stand.gear[2]);
        box({-.19f,.68f,-.12f},{.19f,.85f,.12f},t);
        box({-.19f,.33f,-.105f},{-.07f,.68f,.105f},t);
        box({.07f,.33f,-.105f},{.19f,.68f,.105f},t);
        if(tintUV)Item_Tint::mark(tints,start,out.size(),stand.pigments[2]);
    }
    if(stand.gear[3]!=Block_Types::Air){
        const auto start=out.size();const auto tintUV=tints?dyed(3):std::nullopt;const auto t=tintUV?*tintUV:material(stand.gear[3]);
        box({-.191f,.091f,-.19f},{-.06f,.31f,.08f},t);
        box({.06f,.091f,-.19f},{.191f,.31f,.08f},t);
        if(tintUV)Item_Tint::mark(tints,start,out.size(),stand.pigments[3]);
    }
}
}
