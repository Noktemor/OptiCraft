#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <random>
#include <glm/glm.hpp>
#include "utils/configs/Config_Items.h"
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_World.h"
#include "math/Math_Helpers.h"
#include "core/game/Tick.h"
constexpr float k_half=Config::dropped_item_size*.5f;
enum class Block_Types { Air, Rock, Water };
enum class Block_State { Solid, Liquid, Other };
struct Props { bool is_solid; Block_State state; };
Props get_block_props(Block_Types t){return {t==Block_Types::Rock,t==Block_Types::Water?Block_State::Liquid:Block_State::Other};}
struct Chunk {
    int x=0,y=0,z=0;uint64_t id=1,version=1;
    int get_chunk_x()const{return x;}int get_chunk_y()const{return y;}int get_chunk_z()const{return z;}
    uint64_t get_instance_id()const{return id;}uint64_t get_blocks_version()const{return version;}
};
struct Dropped_Item {glm::vec3 position{},velocity{};bool on_ground=false;uint64_t rest_instance=0,rest_blocks_version=0;};
using Key=std::array<int,3>;
struct Chunk_Manager {
    std::map<Key,Block_Types> edits;std::map<Key,Chunk> chunks;mutable size_t reads=0;
    uint64_t next=1;
    Chunk& get(glm::vec3 p){Key k{Math_Helpers::floor_div(int(std::floor(p.x)),32),Math_Helpers::floor_div(int(std::floor(p.y)),32),Math_Helpers::floor_div(int(std::floor(p.z)),32)};auto [i,b]=chunks.try_emplace(k,Chunk{k[0],k[1],k[2],next,1});if(b)++next;return i->second;}
    Block_Types get_block_world(int x,int y,int z)const{++reads;auto it=edits.find({x,y,z});return it==edits.end()?(y<=0?Block_Types::Rock:Block_Types::Air):it->second;}
    void edit(int x,int y,int z,Block_Types b){edits[{x,y,z}]=b;++get(glm::vec3(x,y,z)).version;}
};
struct Dropped_Item_Manager {
    bool collides_at(const glm::vec3&,const Chunk_Manager&)const;
    void simulate(Dropped_Item&,float,const Chunk_Manager&,const Chunk&);
    void reference(Dropped_Item&,float,const Chunk_Manager&);
};
// ACTUAL_METHODS
static size_t checks=0;
void check(bool b,const char* label){++checks;if(!b){std::cerr<<"FAIL "<<label<<" at "<<checks<<'\n';std::exit(1);}}
int main(){
    Dropped_Item_Manager m;Chunk_Manager w;
    auto step=[&](Dropped_Item& a,Dropped_Item& b,float dt=Tick::SECONDS){m.reference(a,dt,w);m.simulate(b,dt,w,w.get(b.position));check(a.position==b.position && a.velocity==b.velocity && a.on_ground==b.on_ground,"exact physics");};
    Dropped_Item a{{5.5f,1.f,5.5f},{},true},b=a;
    step(a,b);check(b.rest_instance!=0,"rest proof");
    w.reads=0;for(int i=0;i<10000;++i)m.reference(a,Tick::SECONDS,w);size_t old=w.reads;
    w.reads=0;for(int i=0;i<10000;++i)m.simulate(b,Tick::SECONDS,w,w.get(b.position));size_t now=w.reads;
    check(a.position==b.position&&a.velocity==b.velocity&&a.on_ground==b.on_ground,"idle equivalence");check(now==0 && old>0,"no repeated probes");
    std::cout<<"10000 warm resting steps: voxel reads "<<old<<" -> "<<now<<'\n';
    w.edit(5,0,5,Block_Types::Air);step(a,b);check(b.velocity.y<0 && b.rest_instance==0,"support removed");
    w.edit(5,0,5,Block_Types::Rock);for(int i=0;i<10;++i)step(a,b);check(b.rest_instance!=0,"restored support");
    w.edit(5,1,5,Block_Types::Water);step(a,b);check(b.velocity.y>0&&b.rest_instance==0,"liquid");
    w.edit(5,1,5,Block_Types::Rock);step(a,b);check(b.rest_instance==0,"embedded");w.edit(5,1,5,Block_Types::Air);
    a=b=Dropped_Item{{7.5f,1.f,5.5f},{},true};step(a,b);check(b.rest_instance!=0,"rest before reload");auto& chunk=w.get(b.position);chunk.id=w.next++;chunk.version=1;w.edits[{7,0,5}]=Block_Types::Air;step(a,b);check(b.velocity.y<0,"reload invalidates");
    a=b=Dropped_Item{{8.5f,1.f,5.5f},{},true};step(a,b);step(a,b,0.1f);check(b.rest_instance==0,"variable step");step(a,b);check(b.rest_instance!=0,"fixed step again");
    a.position.x+=1;b.position.x+=1;a.on_ground=b.on_ground=false;b.rest_instance=b.rest_blocks_version=0;step(a,b);check(b.rest_instance==0,"piston invalidates");
    for(float x:{-32.f,-0.04f,0.04f,31.96f,32.f}){a=b=Dropped_Item{{x,1.f,5.5f},{},true};step(a,b);check(b.rest_instance==0,"cross-chunk footprint");}
    a=b=Dropped_Item{{5.5f,32.f,5.5f},{},true};w.edit(5,31,5,Block_Types::Rock);step(a,b);check(b.rest_instance==0,"vertical chunk edge");
    a=b=Dropped_Item{{-5.5f,1.f,-5.5f},{},true};step(a,b);check(b.rest_instance!=0,"negative resident coordinates");
    // Same world edits, identical initial states and exact state comparison each step.
    std::mt19937 rng(20261210);std::uniform_real_distribution<float> pos(-65.f,65.f),vel(-4.f,4.f);
    for(int k=0;k<160;++k){a=b=Dropped_Item{{pos(rng),1.f+float(k%4),pos(rng)},{vel(rng),vel(rng),vel(rng)},false};for(int t=0;t<120;++t){
        if(t%13==0){int x=int(std::floor(b.position.x)),y=int(std::floor(b.position.y)),z=int(std::floor(b.position.z));w.edit(x,y-1,z,Block_Types(rng()%3));}
        if(t%23==0){auto& c=w.get(b.position);c.id=w.next++;c.version=1;}
        step(a,b,t%17==0?.02f:Tick::SECONDS);
    }}
    std::cout<<"PASS "<<checks<<"/"<<checks<<" exact state and invalidation checks\n";
}
