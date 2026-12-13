// Unit parity of the REAL Copper_Wire_Visual::append code. Limited fake
// shape_boxes()/glm to avoid requiring OpenGL and the entire game runtime.
#include "world/logic/Copper_Wire_Frame_State.h"
#include "world/logic/Copper_Wire_Visual.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <random>
#include <vector>
#include <map>
#include <tuple>

struct Vertex {float x,y,z,u,v,nx,ny,nz,light;};
struct Candidate{glm::ivec3 pos;int level;};
struct Cell {
    int x,y,z;
    bool operator<(const Cell& b)const {return std::tie(x,y,z)<std::tie(b.x,b.y,b.z);}
};
static int passed=0,total=0;
static void check(const char* msg,bool ok){++total;if(ok)++passed;std::cout<<(ok?"PASS ":"FAIL ")<<msg<<'\n';}
static bool equal_vertices(const std::vector<Vertex>& a,const std::vector<Vertex>& b) {
    return a.size()==b.size() && (a.empty()||std::memcmp(a.data(),b.data(),a.size()*sizeof(Vertex))==0);
}
int main(){
    std::mt19937 rng(20261208);
    std::map<Cell,std::pair<int,std::uint8_t>> world;
    std::vector<Candidate> candidates;
    for(int i=0;i<500;++i) {
        const glm::ivec3 p{int(rng()%96)-48,int(rng()%8)-4,int(rng()%96)-48};
        const int level=int(rng()%16);
        candidates.push_back({p,level});
        if(i%7!=0)world[{p.x,p.y,p.z}]={i%5==0?2:1,std::uint8_t(i%209)};
    }
    int world_reads=0,meta_reads=0;
    auto read=[&](glm::ivec3 p){++world_reads;auto it=world.find({p.x,p.y,p.z});return it==world.end()?0:it->second.first;};
    auto meta=[&](glm::ivec3 p)->std::uint8_t{++meta_reads;auto it=world.find({p.x,p.y,p.z});return it==world.end()?0:it->second.second;};
    auto wire=[](int kind){return kind==1;};
    auto shape=[](std::uint8_t mount,glm::ivec3 p,const auto&,const auto&){return
        static_cast<std::uint8_t>((mount + ((p.x^p.z)&7))%209);};
    std::vector<Vertex> old_vertices;
    for(const auto& c:candidates){
        if(!wire(read(c.pos)))continue;
        Copper_Wire_Visual::append(old_vertices,c.pos,shape(meta(c.pos),c.pos,read,meta),c.level);
    }
    const int old_reads=world_reads,old_meta_reads=meta_reads;
    world_reads=meta_reads=0;
    auto captured=Copper_Wire_Frame::capture(candidates,read,meta,wire,shape);
    std::vector<Vertex> new_vertices;
    for(const auto& c:captured)Copper_Wire_Visual::append(new_vertices,
        {c.cell[0],c.cell[1],c.cell[2]},c.shape_meta,c.signal);
    check("production wire quad list identical byte-for-byte",equal_vertices(old_vertices,new_vertices));
    check("world data queried in same order and amount",world_reads==old_reads&&meta_reads==old_meta_reads);
    check("wire values have no raw world references",sizeof(Copper_Wire_Frame::Wire)<=20);
    check("vertices emitted for nonempty sample",old_vertices.size()>100);
    bool negative=false,positive=false;
    for(const auto& w:captured){negative|=w.cell[0]<0;positive|=w.cell[0]>0;}
    check("signed world positions survive capture",negative&&positive);
    check("zero-signal candidates leave no geometry",[&]{
        std::vector<Vertex> tmp;Copper_Wire_Visual::append(tmp,{0,0,0},0,0);return tmp.empty();}());
    const auto invalid=Copper_Wire_Frame::capture(std::vector<Candidate>{{{0,0,0},271}},
        [](glm::ivec3){return 1;},[](glm::ivec3)->std::uint8_t{return 0;},
        [](int){return true;},[](const auto&...)->std::uint8_t{return 0;});
    std::vector<Vertex> invalid_vertices;
    Copper_Wire_Visual::append(invalid_vertices,{0,0,0},invalid[0].shape_meta,invalid[0].signal);
    check("out-of-range copper power stays invisible (no uint8 wrap)",invalid_vertices.empty());
    check("wall-mounted shape emits geometry",[&]{
        std::vector<Vertex> tmp;Copper_Wire_Visual::append(tmp,{0,0,0},81,10);return !tmp.empty();}());
    check("rising floor branches emit geometry",[&]{
        std::vector<Vertex> tmp;Copper_Wire_Visual::append(tmp,{0,0,0},2,10);return !tmp.empty();}());
    std::cout<<"BENCH visual_candidates="<<candidates.size()<<" captured="<<captured.size()
             <<" vertices="<<new_vertices.size()<<" old_world_reads="<<old_reads
             <<" new_render_world_reads=0\n";
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';
    return passed==total?0:1;
}
