
#include "rendering/Cave_Dust.h"
#include <cassert>
#include <iostream>

struct Vertex {float x,y,z,u,v,nx,ny,nz,light;};
int main(){
    using namespace Cave_Dust;
    std::array<Torch_Flame::Emitter,32> sources{};
    for(unsigned i=0;i<sources.size();++i)sources[i].cell={int(i)*5,49,0};
    auto lit=[](glm::ivec3){return 14u;};
    auto airy=[](glm::ivec3){return true;};
    auto blocked=[](glm::ivec3 p){return p.x<1;};
    auto outside=[](glm::ivec3){return 254u;};
    auto darkness=[](glm::ivec3){return 0u;};
    Frame a,b;
    capture(sources,1.25,lit,airy,a);
    capture(sources,1.25,lit,airy,b);
    assert(a.count==mote_cap&&b.count==a.count);
    for(unsigned i=0;i<a.count;++i){
        assert(a.motes[i].center==b.motes[i].center&&a.motes[i].opacity==b.motes[i].opacity);
        assert(a.motes[i].center.x<27.f&&a.motes[i].half<.035f);
    }
    capture(sources,2.25,lit,airy,b);
    assert(b.count==mote_cap&&b.motes[0].center!=a.motes[0].center);
    std::vector<Vertex> vertices;
    append(vertices,a,{.5f,50.f,4.f},{1,0,0},{0,1,0});
    assert(!vertices.empty()&&vertices.size()<=mote_cap*6&&vertices.size()%6==0);
    for(const auto& v:vertices){assert(v.light==material&&v.nx>0.f&&v.ny>0.f);}
    assert(open_path({.5f,49.8f,.5f},{-.4f,50.15f,1.8f},blocked));
    assert(!open_path({.5f,49.8f,.5f},{1.6f,50.15f,.8f},blocked));
    auto glass=[](glm::ivec3 p){return p.x!=1;};
    assert(!open_path({.5f,49.8f,.5f},{2.4f,49.8f,.5f},glass));
    bool wall_rejects=false;
    for(int t=0;t<=12;++t){
        capture(std::span(sources).first(1),t,lit,airy,a);
        capture(std::span(sources).first(1),t,lit,glass,b);
        wall_rejects|=a.count>b.count;
        for(unsigned i=0;i<b.count;++i)assert(b.motes[i].center.x<1.f);
    }
    assert(wall_rejects);
    capture(sources,1.25,outside,airy,a);assert(a.count==0);
    capture(sources,1.25,darkness,airy,a);assert(a.count==0);
    capture(sources,1.25,lit,[](glm::ivec3){return false;},a);assert(a.count==0);
    capture({},1.25,lit,airy,b);assert(b.count==0);
    std::cout<<"PASS deterministic halo drift, fixed emission cap, air/voxel light gates, wall/glass, exterior, removal.\n";
}

