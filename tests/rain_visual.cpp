#include "rendering/weather/Rain_Visual.h"
#include <cassert>
#include <cmath>

int main(){
    using namespace Rain_Visual;
    Capture sampler;
    std::vector<Column> snapshot;
    glm::vec3 eye{2.f,72.f,4.f};
    unsigned calls=0;
    const auto query=[&](int x,int z,int lo,int hi)->std::optional<Floor>{
        ++calls;
        assert(x%2==0&&z%2==0&&hi-lo==23);
        if(x==0)return std::nullopt;   // unknown or blocked above the band
        return x<0?Floor{lo+7,true}:Floor{lo+1,false};        // solid roof at left, exposed ground at right
    };
    sampler.update(false,eye,17,0,query,snapshot);
    assert(calls==0&&snapshot.empty());
    sampler.update(true,eye,17,0,query,snapshot);
    assert(calls==sample_budget);
    sampler.update(true,eye,17,0,query,snapshot);
    assert(calls==sample_budget);
    for(uint64_t t=1;t<=14;++t)sampler.update(true,eye,17,t,query,snapshot);
    assert(calls==15*sample_budget&&snapshot.size()==72);
    for(auto c:snapshot)assert(c.x!=0&&(c.x<0?c.floor==69:c.floor==63)&&c.top==85);
    unsigned count=0,splashes=0;
    const auto render=[&](double time){
        count=0;
        weather(snapshot,eye,time,1.0f,[&](const Drop& d){
            assert(d.bottom.y>=63.f&&d.top.y<=85.f&&d.top.y>d.bottom.y);
            assert(d.top.x-d.bottom.x>=0.f&&d.top.x-d.bottom.x<.09f);
            assert(d.bottom.x>=0.f||d.bottom.y>=69.f);
            assert(d.alpha>0.f&&d.alpha<.72f);
            ++count;
        },[&](const Splash& s){
            assert(s.center.x<0.f&&std::abs(s.center.y-69.013f)<.001f);
            assert(s.age>=0.f&&s.age<=1.f&&s.alpha>=0.f&&s.alpha<=.76f);
            ++splashes;
        });
        assert(count>390&&count<=max_drops);
    };
    render(0.0);render(.30);render(31.2);
    assert(splashes>0&&splashes<=3*span);
    unsigned impacts=0;
    const Column on_rock{2,4,70,86,true}, in_free_air{2,4,70,86,false};
    for(unsigned t=0;t<40;++t){
        weather({on_rock},eye,t*.021,1.f,[](const Drop&){},[&](const Splash&){++impacts;});
        weather({in_free_air},eye,t*.021,1.f,[](const Drop&){},[](const Splash&){assert(false);});
    }
    assert(impacts>0&&impacts<=40);
    eye.x=145.f;
    sampler.update(true,eye,17,15,query,snapshot);
    assert(!snapshot.empty()&&snapshot.size()<=sample_budget);
    for(auto c:snapshot)assert(std::abs(float(c.x)-eye.x)<11.f);
    sampler.update(false,eye,17,16,query,snapshot);
    assert(snapshot.empty());
    auto b=calls;
    sampler.update(true,eye,18,0,[](int,int,int,int)->std::optional<Floor>{return std::nullopt;},snapshot);
    assert(snapshot.empty()&&calls==b);
    // Snow uses the same captured roof and never emits a water impact.
    Capture winter;std::vector<Column> snow;
    for(unsigned tick=0;tick<15;++tick)winter.update(true,{2,72,4},42,tick,
        [](int,int,int lo,int)->std::optional<Floor>{return Floor{lo+7,true,true};},snow);
    assert(snow.size()==span);
    for(const auto& c:snow)assert(c.snow&&c.floor==69);
    unsigned flakes=0;
    weather(snow,{2,72,4},.8,1.f,[&](const Drop& d){
        assert(d.snow&&d.top.y>d.bottom.y&&d.top.y-d.bottom.y<.09f);
        assert(d.bottom.y>=69.f&&d.top.y<=85.f&&d.width<.05f);
        ++flakes;
    },[](const Splash&){assert(false);});
    assert(flakes>300&&flakes<=span*11);
    struct Vertex{float x,y,z,u,v,nx,ny,nz,light;};
    std::vector<Vertex> mesh;
    append_mesh(mesh,snow,{2,72,4},{1,0,0},.8,1.f);
    assert(mesh.size()==flakes*6);
    for(auto v:mesh)assert(v.light==262.f);
}
