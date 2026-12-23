#include "entities/effects/Festival_Light_Visual.h"
#include <array>
#include <cassert>
#include <limits>
#include <iostream>

using B=Block_Types;
Block_Registry::Block_Registry(){
    m_properties.resize(600);
    for(size_t i=0;i<m_properties.size();++i)m_properties[i].uv_top={float(i)/600.f,0.f,float(i+1)/600.f,1.f};
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<Block_ID>(t));}

int main(){
    namespace L=Festival_Light;
    namespace V=Festival_Light_Visual;
    L::Flight f{{0,63,0},123,L::Tone::Amber};
    std::vector<Chunk_Vertex> geometry;
    const glm::vec3 camera{0,63,0},right{1,0,0},up{0,0,1};
    const auto add=[&](uint64_t tick,float alpha){
        geometry.clear();V::append(geometry,f,tick,alpha,camera,right,up);
    };
    const auto xyz=[](const Chunk_Vertex& c){return glm::vec3{c.x,c.y,c.z};};
    const auto center=[&](size_t i){return .5f*(xyz(geometry[i*6])+xyz(geometry[i*6+2]));};
    const auto width=[&](size_t i){return glm::length(xyz(geometry[i*6+1])-xyz(geometry[i*6]));};

    add(f.tick-1,0.f);assert(geometry.empty());
    add(f.tick+L::lifetime_ticks,0.f);assert(geometry.empty());
    add(f.tick,std::numeric_limits<float>::quiet_NaN());assert(geometry.empty());
    add(f.tick+4,.5f);assert(geometry.size()==6);const auto lower=center(0);
    add(f.tick+12,.5f);assert(geometry.size()==6);
    assert(center(0).x==lower.x&&center(0).z==lower.z&&center(0).y>lower.y);

    const float a=.45f;
    const float phase=float(f.tick%19u)*.329f;
    const float x=std::cos(phase),z=std::sin(phase);
    const auto blast=f.origin+V::vertical*L::rise_blocks;
    std::array<float,3> ink{};
    for(unsigned i=0;i<3;++i){
        f.tone=static_cast<L::Tone>(i);
        add(f.tick+L::ascent_ticks+9,0.f);
        assert(geometry.size()==V::quad_cap*6);
        ink[i]=geometry[12].u;
        for(const auto& v:geometry)assert(v.light==V::emissive_light&&V::finite(xyz(v)));
        for(size_t j=0;j<V::velocities.size();++j){
            const auto q=V::velocities[j];
            const glm::vec3 v{x*q.x-z*q.z,q.y,z*q.x+x*q.z};
            const auto at=j*3;
            assert(glm::length(center(at)-V::path(blast,v,a-V::tail_delays[1]))<.0001f);
            assert(glm::length(center(at+1)-V::path(blast,v,a-V::tail_delays[0]))<.0001f);
            assert(glm::length(center(at+2)-V::path(blast,v,a))<.0001f);
            assert(width(at)<width(at+1)&&width(at+1)<width(at+2)&&width(at+2)<.045f);
        }
        add(f.tick+L::lifetime_ticks-1,.9f);assert(geometry.empty());
    }
    assert(ink[0]!=ink[1]&&ink[1]!=ink[2]&&ink[0]!=ink[2]);
    std::cout<<"PASS one rising dot, nine tiny heads, smaller path tails, three colors and expiry\n";
}
