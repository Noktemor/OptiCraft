// Compile the real recompute_sky_lighting body with compact mock world state.
#include "utils/configs/Config_World.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#define OC_ZONE(...) ((void)0)
#if __has_include("world/chunks/Sliced_Sky_Columns.h")
#include "world/chunks/Sliced_Sky_Columns.h"
#define SKY_SLICED 1
#endif
namespace glm {
struct ivec3{int x=0,y=0,z=0;bool operator==(const ivec3&)const=default;};
}
struct Chunk_Key_Hash{size_t operator()(glm::ivec3 p)const noexcept {return (uint64_t(uint32_t(p.x))*0x9e3779b1u) ^ (uint64_t(uint32_t(p.y))*0xc2b2ae35u) ^ uint32_t(p.z);}};
struct Block_Registry {
    static Block_Registry& get_instance(){static Block_Registry instance;return instance;}
    const bool* sky_transparent_table() const {return t.data();}
    std::array<bool,256> t{};
};
struct Chunk {
    std::array<uint8_t,32768> sky{};
    int dirty=0;
    static int index(int x,int y,int z){return (y*32+z)*32+x;}
    uint8_t get_sky_light(int x,int y,int z)const{return sky[index(x,y,z)];}
    void set_sky_light(int x,int y,int z,uint8_t value){sky[index(x,y,z)]=value;}
    bool set_all_sky_light(uint8_t value,std::array<bool,6>& changed_faces){
        bool changed=false;
        for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){
            auto& target=sky[index(x,y,z)];
            if(target==value)continue;
            target=value;changed=true;
            if(x==0)changed_faces[0]=true;if(x==31)changed_faces[1]=true;
            if(y==0)changed_faces[2]=true;if(y==31)changed_faces[3]=true;
            if(z==0)changed_faces[4]=true;if(z==31)changed_faces[5]=true;
        }
        return changed;
    }
    void compact_light(){};
    void mark_light_dirty(){++dirty;}
};
struct Generator {struct Dim{bool has_sky_light=true;}dim;const Dim& get_dimension() const {return dim;}};
static uint64_t column_key(int cx,int cz){return (uint64_t(uint32_t(cx))<<32)|uint32_t(cz);}
struct Chunk_Manager {
    std::unordered_map<glm::ivec3,std::unique_ptr<Chunk>,Chunk_Key_Hash> chunks;
    struct Sunlight_Height_Column {std::array<int16_t,32*32> top{};};
    std::unordered_map<uint64_t,Sunlight_Height_Column> m_sunlight_heightmap;
    Generator generator;Generator* m_world_generator=&generator;
    struct Sky_Invalidation_Stub {void residency_changed(std::initializer_list<int>) {}} m_local_sky_light;
    int height_refreshes=0;
    Chunk* get_chunk(int x,int y,int z){auto i=chunks.find({x,y,z});return i==chunks.end()?nullptr:i->second.get();}
    void refresh_sunlight_height_column(int cx,int cz){
        ++height_refreshes;
        auto& col=m_sunlight_heightmap[column_key(cx,cz)];
        for(int z=0;z<32;++z)for(int x=0;x<32;++x){
            col.top[z*32+x]=static_cast<int16_t>(30+((x*17+z*11)%48));
        }
    }
#if SKY_SLICED
    void recompute_sky_lighting(const std::unordered_set<uint64_t>&,int cy=std::numeric_limits<int>::max(),bool refresh=true);
#else
    void recompute_sky_lighting(const std::unordered_set<uint64_t>&);
#endif
};
#include "sky_recompute.inc"
static int total=0,passed=0;
static void check(bool b,const char* n){++total;passed+=b;std::cout<<(b?"PASS ":"FAIL ")<<n<<'\n';}
static Chunk_Manager make_world(){
    Chunk_Manager w;
    for(int cy=-8;cy<=15;++cy){
        w.chunks[{3,cy,-9}]=std::make_unique<Chunk>();
        auto* chunk=w.get_chunk(3,cy,-9);
        uint32_t state=uint32_t(cy+9)*1234567+1;
        for(uint8_t& v:chunk->sky){state=state*1664525u+1013904223u;v=static_cast<uint8_t>((state>>29u)&15u);}
    }
    return w;
}
static uint64_t fingerprint(Chunk_Manager& w){
    uint64_t h=1469598103934665603ull;
    for(int cy=-8;cy<=15;++cy)for(const uint8_t l:w.get_chunk(3,cy,-9)->sky)h=(h^l)*1099511628211ull;
    return h;
}
int main(){
    auto w=make_world();
    size_t first_chunks=0,total_chunks=0,steps=0;
    const auto begin=std::chrono::steady_clock::now();
#ifdef SKY_SLICED
    Sliced_Sky_Columns q;q.start(column_key(3,-9));
    do {
        const size_t processed=q.advance(2,std::chrono::steady_clock::now()+std::chrono::seconds(5),
           [&](uint64_t,int cy){return w.get_chunk(3,cy,-9)!=nullptr;},
           [&](uint64_t key,int cy,bool first){w.recompute_sky_lighting({key},cy,first);});
        if(!steps)first_chunks=processed;
        total_chunks+=processed;
        ++steps;
    }while(q.active()&&steps<100);
#else
    w.recompute_sky_lighting({column_key(3,-9)});
    first_chunks=24;total_chunks=24;steps=1;
#endif
    const double elapsed_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
    uint64_t hash=fingerprint(w);
    std::cout<<"LIGHT_HASH "<<hash<<" total_chunks="<<total_chunks<<" calls="<<steps
             <<" first_chunks="<<first_chunks<<" total_ms="<<std::fixed<<std::setprecision(3)<<elapsed_ms<<'\n';
    check(total_chunks==24,"all twenty-four loaded vertical chunks processed");
    check(hash==13811327873804062143ull,"direct skylight field matches certified baseline hash");
    check(first_chunks<=2,"per-call direct skylight work bounded");
    check(steps>=12,"unfinished columns resume across frames");
    check(w.height_refreshes==1,"heightmap computed once per column");
    std::cout<<"RESULT "<<passed<<"/"<<total<<'\n';return passed==total?0:1;
}
