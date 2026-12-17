// Limited stand: real Chunk_Manager integration and helper definitions, in source
// order. Mock only the world/GLM interface; do not supply missing declarations.
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include "world/lighting/Cooperative_Local_Sky_Light.h"
#include "utils/configs/Config_World.h"
#define OC_ZONE(...) ((void)0)
#define OC_PLOT(...) ((void)0)
namespace glm {
struct ivec3 { int x=0,y=0,z=0; ivec3()=default; explicit ivec3(int n):x(n),y(n),z(n){}; ivec3(int a,int b,int c):x(a),y(b),z(c){}; bool operator==(const ivec3&)const=default; };
}
struct Chunk_Key_Hash { size_t operator()(glm::ivec3 p)const noexcept {return uint32_t(p.x)*0x9e3779b1u ^ uint32_t(p.y)*0x85ebca6bu ^ uint32_t(p.z)*0xc2b2ae35u;} };
using Block_ID=uint8_t;
struct Chunk {
    std::array<uint8_t,32*32*32> sky{};
    int dirty=0,compact=0;
    uint8_t get_block(int,int,int)const{return 0;}
    static size_t index(int x,int y,int z){return (size_t(y)*32+z)*32+x;}
    uint8_t get_sky_light(int x,int y,int z)const{return sky.at(index(x,y,z));}
    void set_sky_light(int x,int y,int z,uint8_t l){sky.at(index(x,y,z))=l;}
    void mark_light_dirty(){++dirty;}
    void compact_light(){++compact;}
};
struct Block_Registry {
    bool table[256]{true};
    static Block_Registry& get_instance(){static Block_Registry instance;return instance;}
    const bool* sky_transparent_table()const{return table;}
};
struct Chunk_Manager {
    void note_light_checkpoint(glm::ivec3) noexcept {}
    std::unordered_map<glm::ivec3,Chunk,Chunk_Key_Hash> chunks;
    Cooperative_Local_Sky_Light m_local_sky_light;
    Chunk* get_chunk(int x,int y,int z){auto it=chunks.find({x,y,z});return it==chunks.end()?nullptr:&it->second;}
    int sunlight_height_at(int,int){return -1;}
    void process_local_sky_light();
};
#include "local_sky_integration.inc"
int main(){
    int passed=0,total=0;
    auto check=[&](bool ok,const char* label){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';};
    Chunk_Manager manager;
    auto& left=manager.chunks[{-1,0,0}];
    auto& right=manager.chunks[{0,0,0}];
    manager.process_local_sky_light();
    check(left.dirty==0 && right.dirty==0,"empty queue no-op");
    manager.m_local_sky_light.enqueue({-1,0,0},{-1,1,4,0,1,4});
    for(int i=0;i<10000&&!manager.m_local_sky_light.empty();++i) manager.process_local_sky_light();
    check(manager.m_local_sky_light.empty(),"actual integration completes");
    check(left.get_sky_light(31,1,4)==15,"negative coordinates receive skylight");
    check(right.get_sky_light(0,1,4)==15,"positive coordinates receive skylight");
    check(left.dirty>0&&right.dirty>0,"both adjacent chunks marked dirty");
    check(left.dirty==left.compact&&right.dirty==right.compact,"dirty chunks compacted");
    const int old=left.dirty+right.dirty;
    manager.process_local_sky_light();
    check(old==left.dirty+right.dirty,"completed queue no-op");
    manager.m_local_sky_light.enqueue({100,0,100},{3200,1,3200,3200,1,3200});
    for(int i=0;i<100&&!manager.m_local_sky_light.empty();++i) manager.process_local_sky_light();
    check(manager.m_local_sky_light.empty()&&old==left.dirty+right.dirty,"missing chunks safely skipped");
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
}
