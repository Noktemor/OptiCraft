#include "rendering/Chest_Lid_Visual.h"
#include <cassert>
#include <cmath>
#include <iostream>

using namespace Chest_Lid_Visual;
using B=Block_Types;

Block_Registry::Block_Registry() {
    m_properties.resize(1024);
    for(B b:{B::Chest,B::Signal_Chest,B::Stone}){
        auto& p=m_properties[unsigned(b)];
        p.is_solid=true;p.is_transparent=false;p.mesh_type=Block_Mesh_Type::Solid;
    }
    auto& g=m_properties[unsigned(B::Water)];
    g.is_solid=true;g.is_transparent=true;g.mesh_type=Block_Mesh_Type::Solid;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return get_properties(static_cast<Block_ID>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID id)const{return m_properties.at(id);}
const glm::vec4& Block_Properties::resolve_face_uv(int face,uint8_t,bool& quarter)const {
    static const glm::vec4 rects[6]={{.1f,.1f,.2f,.2f},{.2f,.2f,.3f,.3f},
        {.3f,.3f,.4f,.4f},{.4f,.4f,.5f,.5f},{.5f,.5f,.6f,.6f},{.6f,.6f,.7f,.7f}};
    quarter=false;return rects[face];
}
static glm::vec3 pos(Chunk_Vertex v){return {v.x,v.y,v.z};}
int main(){
    std::vector<Chunk_Vertex> v;
    const int front_faces[]={5,0,4,1};
    for(unsigned facing=0;facing<4;++facing){
        Pose p{{-3,4,7},B::Chest,uint8_t(facing),0,0,240.f};
        assert(!append(v,p,1)&&v.empty());
        p.current=1;assert(!append(v,p,0)&&v.empty());
        assert(append(v,p,1)&&v.size()==120);
        const auto n=glm::vec3(direction[front_faces[facing]]);
        const glm::vec3 ref=glm::vec3(p.cell)+glm::vec3(.5f,.955f,.5f)-n*.455f;
        float max_y=0, min_d=1;
        for(auto q:v){max_y=std::max(max_y,q.y);min_d=std::min(min_d,glm::dot(pos(q)-ref,n));
            assert(q.light==p.brightness||q.light==144.f);
            assert(std::abs(glm::length(glm::vec3(q.nx,q.ny,q.nz))-1)<.00001f);}
        assert(max_y>5.8f&&max_y<5.9f&&min_d>-.00001f);
        for(size_t i=0;i<v.size();i+=3){
            const auto q=v[i];
            assert(glm::dot(glm::cross(pos(v[i+1])-pos(q),pos(v[i+2])-pos(q)),glm::vec3(q.nx,q.ny,q.nz))>0);
        }
        v.clear();p.previous=1;p.current=0;assert(!append(v,p,1));
        p.neighbors[0]={B::Stone,0};p.neighbors[1]={B::Water,0};
        assert(append(v,p,0)&&v.size()==126&&std::abs(v.back().x-(p.cell.x+1.001f))<.00001f);
        v.clear();
        p.neighbors[1]={B::Signal_Chest,0};
        assert(append(v,p,0)&&v.size()==132); // disconnected neighbor, restore both faces
        v.clear();
        p.neighbors[1]={};
        const bool along_x=Chest_Visual::along_x(facing);
        p.meta=Chest_Visual::pair(p.meta,facing,along_x,false);
        assert(append(v,p,0)&&v.size()==(along_x?96u:102u)); // omitted hidden seam + restored stone
        const size_t before=v.size();const auto delta=glm::ivec3(along_x?1:0,0,along_x?0:1);
        p.cell+=delta;p.meta=Chest_Visual::pair(p.meta,facing,along_x,true);
        p.neighbors={};
        assert(append(v,p,0)&&v.size()==before+96);
        size_t matched=0;
        const auto plane=along_x?p.cell.x:p.cell.z;
        for(size_t i=0;i<96;++i){
            const glm::vec3 at=pos(v[i]);
            if(std::abs(at[along_x?0:2]-plane)>.00001f)continue;
            bool found=false;for(size_t k=before;k<v.size();++k)found|=glm::length(pos(v[k])-at)<.00001f;
            assert(found);++matched;
        }
        assert(matched>=10);
        v.clear();
    }
    std::cout<<"PASS: chest lid travel, normals/winding, restored neighbor face, double-chest seam in four orientations.\n";
}
