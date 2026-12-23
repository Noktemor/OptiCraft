#include "rendering/Shore_Fireflies.h"
#include <cassert>
#include <iostream>
#include <optional>

using B=Block_Types;
namespace SF=Shore_Fireflies;
int main(){
    assert(!SF::dusk(.25f)&&!SF::dusk(.75f)&&!SF::dusk(.001f));
    assert(SF::dusk(.542f)>.98f&&SF::dusk(.600f)>0&&SF::dusk(.600f)<1);
    unsigned probes=0;
    bool vegetation=true, single_cell=false, open=true, fresh=true;
    auto map=[&](glm::ivec3 v)->std::optional<B>{
        ++probes;
        if(v.y==63&&v.x>=0&&v.x<2&&v.z>=0&&v.z<2&&(!single_cell||(v.x==0&&v.z==0)))return B::Water;
        if(vegetation&&v.y==64&&v.x==2&&v.z==0)return B::Reed;
        return B::Air;
    };
    auto exposed=[&](glm::ivec3){return open;};
    auto freshwater=[&](glm::ivec3){return fresh;};
    auto s=SF::survey({0,0},65,map,exposed,freshwater);
    assert(s&&s->plant==glm::ivec3(2,64,0)&&s->water==glm::ivec3(1,63,0));
    assert(probes<=16u*9u+35u);
    fresh=false;assert(!SF::survey({0,0},65,map,exposed,freshwater));fresh=true;
    open=false;assert(!SF::survey({0,0},65,map,exposed,freshwater));open=true;
    single_cell=true;assert(!SF::survey({0,0},65,map,exposed,freshwater));single_cell=false;
    vegetation=false;assert(!SF::survey({0,0},65,map,exposed,freshwater));vegetation=true;
    const auto a=SF::flight(*s,0,23.1,1), b=SF::flight(*s,0,23.1,1);
    const auto c=SF::flight(*s,0,23.7,1), d=SF::flight(*s,1,23.1,1);
    assert(a.center==b.center&&a.pulse==b.pulse&&a.center!=c.center&&a.pulse!=d.pulse);
    assert(glm::length(a.center-c.center)<1.0f);
    SF::Sampler sampler;
    SF::Frame frame;
    auto sky=[](glm::ivec3){return 15u;};
    unsigned seen=0; bool checked_step=false;
    for(uint64_t tick=0;tick<160;++tick){
        sampler.update(true,1.f,{2.5,65.5,4.5},42,tick,map,sky,exposed,freshwater,frame);
        seen+=frame.count;assert(frame.count<=SF::cap);
        if(frame.count&&!checked_step){
            const auto point=frame.flies[0].center;
            sampler.update(true,1.f,{3.25,65.5,4.5},42,tick,map,sky,exposed,freshwater,frame);
            assert(frame.count>0&&frame.flies[0].center==point);
            checked_step=true;
        }
    }
    assert(seen>3&&checked_step);
    vegetation=false;
    sampler.update(true,1.f,{2.5,65.5,4.5},42,160,map,sky,exposed,freshwater,frame);
    assert(frame.count==0);
    vegetation=true;
    sampler.update(false,1.f,{2.5,65.5,4.5},42,161,map,sky,exposed,freshwater,frame);
    assert(frame.count==0);
    open=false;
    sampler.update(true,1.f,{2.5,65.5,4.5},42,162,map,sky,exposed,freshwater,frame);
    assert(frame.count==0);
    std::cout<<"PASS: dusk-only deterministic flight, real shoreline, inland/ocean/roof rejection, fixed cap and up-to-date removal/gating.\n";
}
