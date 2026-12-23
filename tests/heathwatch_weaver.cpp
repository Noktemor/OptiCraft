#include "entities/hostile/Heathwatch_Weaver.h"
#include "rendering/Heathwatch_Rune_Visual.h"
#include <cassert>
#include <iostream>

using B=Block_Types;
Block_Registry::Block_Registry(){
    m_properties.resize(600);
    for(size_t i=0;i<m_properties.size();++i)m_properties[i].uv_top={float(i)/600.f,0.f,float(i+1)/600.f,1.f};
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<Block_ID>(t));}

using namespace Heathwatch_Weaver;
int main(){
    const glm::vec3 center{72.6f,66.f,-30.1f};
    assert(cast_distance(center,center+glm::vec3(9,0,0))&&!cast_distance(center,center+glm::vec3(9.1f,0,0)));
    assert(!cast_distance(center,center+glm::vec3(0,3.0f,0)));
    const auto start=[&](Cast& c) {
        assert(c.tick(true,center,true,true,center)==Event::Marked);
        assert(c.remaining==windup_ticks&&c.mark()==Mark::Warning&&c.progress()==0.f);
        for(unsigned tick=1;tick<windup_ticks;++tick){
            assert(c.tick(true,center+glm::vec3(3.f,0.f,0.f),true,true,center)==Event::None);
            assert(c.mark()==Mark::Warning&&c.remaining==windup_ticks-tick);
            assert(c.center==center); // sidestepping cannot drag the mark under the player.
        }
    };
    for(unsigned mode=0;mode<5;++mode){
        Cast c;
        start(c);
        const bool floor=mode!=1, visible=mode!=2;
        const auto p=center+glm::vec3(mode==3?1.31f:0.f,mode==4?.86f:0.f,0);
        assert(c.tick(true,std::nullopt,floor,visible,p)==(mode==0?Event::Hit:Event::Missed));
        assert(c.mark()==(floor?Mark::Impact:Mark::None));
        for(unsigned tick=1;tick<recovery_ticks;++tick){
            assert(c.tick(true,center,true,true,center)==Event::None);
            if(tick>=impact_ticks)assert(c.mark()==Mark::None);
        }
        assert(c.tick(true,center,true,true,center)==Event::Marked);
    }
    Cast intermission;
    start(intermission);
    assert(intermission.tick(false,center,true,true,center)==Event::None&&intermission.mark()==Mark::None);
    assert(intermission.recovery==recovery_ticks);

    namespace R=Heathwatch_Rune_Visual;
    std::vector<Chunk_Vertex> draw;
    R::append(draw,center,.7f,Mark::None,center+glm::vec3(3.f),2.f);
    assert(draw.empty());
    R::append(draw,center,.7f,Mark::Warning,center+glm::vec3(47,0,0),2.f);
    assert(draw.empty());
    R::append(draw,center,.7f,Mark::Warning,center+glm::vec3(3.f),2.f);
    assert(draw.size()==R::quad_cap*6);
    unsigned lifted=0,ground=0;
    for(const auto& v:draw){
        assert(v.y>center.y&&v.y<center.y+1.15f&&v.light==256.f);
        if(v.ny==0.f){assert(v.y>center.y+.70f);++lifted;}
        else {assert(v.ny==1.f&&v.y<center.y+.5f);++ground;}
    }
    assert(lifted==24&&ground==84);
    for(size_t i=0;i<draw.size();i+=3){
        const auto& a=draw[i];const auto& b=draw[i+1];const auto& c=draw[i+2];
        const auto cross=glm::cross(glm::vec3(b.x-a.x,b.y-a.y,b.z-a.z),glm::vec3(c.x-a.x,c.y-a.y,c.z-a.z));
        assert(glm::dot(cross,glm::vec3(a.nx,a.ny,a.nz))>0.f);
    }
    std::cout<<"PASS 19-tick locked ground warning, once-only hit, recovery, sidestep/height/cover/floor guards, bounded geometry\n";
}
