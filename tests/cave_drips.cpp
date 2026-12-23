#include "rendering/Cave_Drips.h"
#include <cassert>
#include <iostream>
#include <limits>
namespace Drip=Cave_Drips;
using B=Block_Types;
constexpr B glass_block=static_cast<B>(260); // asset-defined clear glass

int main(){
    const glm::ivec3 ceiling(1,55,1);
    B ceiling_material=B::Stone, source=B::Water;
    bool glass=false,unknown=false,dark=false,day=false;
    auto map=[&](glm::ivec3 c)->std::optional<B>{
        if(c==ceiling)return ceiling_material;
        if(c==ceiling+Drip::up)return source;
        if(c==ceiling-2*Drip::up){
            if(glass)return glass_block;
            if(unknown)return {};
        }
        if(c.y<=48)return B::Stone;
        return B::Air;
    };
    auto light=[&](glm::ivec3){return day?255u:dark?0u:13u;};
    const auto t=Drip::timing(ceiling);
    const double start=t.period-t.delay;
    const auto high=Drip::fall(ceiling,start+.20,map,light);
    const auto low=Drip::fall(ceiling,start+.68,map,light);
    assert(high&&low&&high->center.y>low->center.y+2.0f);
    assert(high->center.x==low->center.x&&high->center.z==low->center.z);
    assert(high->half_height<low->half_height);
    assert(!Drip::fall(ceiling,start+2,map,light));
    assert(!Drip::fall(ceiling,start+1.04,map,light)); // existing floor, no traversal/contact FX
    auto q=Drip::survey({0,0},50,map,light);
    assert(q&&*q==ceiling);
    glass=true; assert(Drip::fall(ceiling,start+.20,map,light));
    assert(!Drip::fall(ceiling,start+.68,map,light)); glass=false;
    unknown=true; assert(!Drip::fall(ceiling,start+.68,map,light)); unknown=false;
    source=B::Air;
    assert(!Drip::survey({0,0},50,map,light)&&!Drip::fall(ceiling,start+.68,map,light));
    source=B::Water;ceiling_material=glass_block;assert(!Drip::fall(ceiling,start+.20,map,light));
    ceiling_material=B::Stone;dark=true;assert(!Drip::fall(ceiling,start+.20,map,light));dark=false;
    day=true;assert(!Drip::fall(ceiling,start+.20,map,light));day=false;

    Drip::Sampler sampler;Drip::Frame frame;
    unsigned count=0;
    for(uint64_t tick=0;tick<550;++tick){
        sampler.update(true,{1.5f,50.5f,4.5f},42,tick,map,light,frame);
        count+=frame.count; assert(frame.count<=Drip::cap);
    }
    assert(count>=10&&count<95);
    sampler.update(false,{1.5f,50.5f,4.5f},42,550,map,light,frame);
    assert(frame.count==0);
    std::cout<<"PASS: rare deterministic falls, gravity, wet stone, cave light, dry/glass/unloaded/source-removed controls, hard frame cap.\n";
}
