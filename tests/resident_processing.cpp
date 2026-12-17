// Limited test bench: real update_block_entities body, Block_Entity and Infusion,
#include "utils/logging/Logger.h"
// minimal world/recipe/GLM fixtures. Compare against the exact prior body.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <map>
#include <random>
#include <stdexcept>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "world/blocks/Block_Entity.h"
#include "world/blocks/Block_Entity_Admission.h"
#include "world/crafting/Smelting.h"
#include "world/crafting/Infusion.h"
#if __has_include("world/blocks/Record_Player.h")
#include "world/blocks/Record_Player.h"
#endif
#if __has_include("world/crafting/Furnace.h")
#include "world/crafting/Furnace.h"
#endif
#if __has_include("world/blocks/Resident_Tick_Index.h")
#include "world/blocks/Resident_Tick_Index.h"
#define NEW_INDEX 1
#else
#define NEW_INDEX 0
#endif
#define OC_ZONE(...) ((void)0)
#define OC_PLOT(...) ((void)0)
using B=Block_Types;
using K=std::array<int,3>;
using E=Block_Entity_Type;
Block_Registry::Block_Registry(){m_properties.resize(1024);}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
bool Block_Registry::is_reserved(Block_ID) const{return false;}
const Block_Properties& Block_Registry::get_properties(Block_Types t) const {return m_properties.at(static_cast<size_t>(t));}
Smelting_Registry::Smelting_Registry()=default;
Smelting_Registry& Smelting_Registry::get_instance(){static Smelting_Registry r;return r;}
const Smelting_Recipe* Smelting_Registry::find(B input) const {static const Smelting_Recipe r{B::Cobblestone,B::Stone,1,1.f};return input==r.input?&r:nullptr;}
float Smelting_Registry::get_fuel_time(B fuel) const {return fuel==B::Coal?8.f:0.f;}
struct Hash {size_t operator()(const glm::ivec3& p) const noexcept {size_t h=std::hash<int>{}(p.x);h^=std::hash<int>{}(p.y)+0x9e3779b9+(h<<6)+(h>>2);h^=std::hash<int>{}(p.z)+0x9e3779b9+(h<<6)+(h>>2);return h;}};
struct KeyHash {size_t operator()(const K& p) const noexcept {return Hash{}({p[0],p[1],p[2]});}};
static K key(glm::ivec3 p){return {p.x,p.y,p.z};}
static int floor32(int n){return n/32-(n%32<0);}
class Chunk_Manager {
public:
    std::unordered_map<glm::ivec3,Block_Entity,Hash> m_block_entities;
    std::set<K> m_hoppers,m_hoppers_resident;
    std::map<K,uint64_t> m_hopper_ready,m_hopper_paused_at;
    static B block_type(E t){switch(t){case E::Furnace:return B::Furnace;case E::Infusion_Station:return B::Alchemy_Station;case E::Chest:return B::Chest;default:return B::Air;}}
    void sync_block_entity(int,int,int,B,B);
    std::unordered_set<K,KeyHash> loaded;
    struct Arrival {bool pending()const{return false;} bool contains(glm::ivec3)const{return false;}} m_chunk_arrival;
    std::unordered_map<K,uint8_t,KeyHash> metadata;
    mutable size_t residency_queries=0;
    size_t metadata_queries=0;
#if NEW_INDEX
    Resident_Tick_Index<Block_Entity> m_processing_entities;
    void index_processing_entity(const glm::ivec3&,Block_Entity&);
#endif
    struct Furnace_Audio_Batch {struct Event{glm::ivec3 pos;bool completed;int record_track=-1;};std::array<Event,8> events{};size_t count=0;glm::vec3 listener{};};
    glm::ivec3 get_chunk_coords_for_world(int x,int y,int z) const {return {floor32(x),floor32(y),floor32(z)};}
    bool is_chunk_loaded(int x,int y,int z) const {++residency_queries;return loaded.contains({x,y,z});}
    uint8_t get_block_meta_world(int x,int y,int z){++metadata_queries;auto i=metadata.find({x,y,z});return i==metadata.end()?0:i->second;}
    bool set_block_meta_world(int x,int y,int z,uint8_t v){metadata[{x,y,z}]=v;return true;}
    void set_resident(K c,bool active){if(active)loaded.insert(c);else loaded.erase(c);
#if NEW_INDEX
        m_processing_entities.set_resident(c,active);
#endif
    }
    void erase(glm::ivec3 p){
        auto it=m_block_entities.find(p);if(it!=m_block_entities.end())sync_block_entity(p.x,p.y,p.z,block_type(it->second.type),B::Air);
        metadata.erase(key(p));
    }
    Block_Entity& put(glm::ivec3 p,E type){
        erase(p);sync_block_entity(p.x,p.y,p.z,B::Air,block_type(type));return m_block_entities.at(p);
    }
    void unload_all(){loaded.clear();
#if NEW_INDEX
        m_processing_entities.deactivate_all();
#endif
    }
    void reset(){unload_all();
#if NEW_INDEX
        m_processing_entities.clear();
#endif
        m_block_entities.clear();metadata.clear();
    }
    void update_block_entities(float,Furnace_Audio_Batch*);
    void tick(){update_block_entities(.05f,nullptr);}
};
#include "processing_sync.inc"
#include "processing_body.inc"
static int checks=0,passed=0;
void check(bool good,const char* msg){++checks;passed+=good;std::cout<<(good?"PASS ":"FAIL ")<<msg<<'\n';}
void fuel(Block_Entity& e){e.slots[0]={B::Cobblestone,8};e.slots[1]={B::Coal,2};}
int main(){
    Chunk_Manager w;
    auto& a=w.put({-1,0,0},E::Furnace);fuel(a);
    auto& b=w.put({-33,0,0},E::Infusion_Station);b.slots[0]={B::Alchemy_Base,2};b.slots[1]={B::Sugar,2};
    auto& c=w.put({32,0,0},E::Furnace);fuel(c);
    w.put({-2,0,0},E::Chest);
    w.set_resident({-1,0,0},true);w.set_resident({-2,0,0},true);
    Chunk_Manager::Furnace_Audio_Batch audio;
    w.update_block_entities(.05f,&audio);
    check(a.is_burning()&&a.slots[1].count==1,"resident furnace burns once");
    check(c.slots[1].count==2&&!c.is_burning(),"unloaded furnace sleeps");
    check(b.cook_progress>0,"negative-coordinate infusion activated");
    check(audio.count==1&&!audio.events[0].completed,"ignition audio");
    check((w.metadata[{-1,0,0}]&Block_Meta::active_bit)!=0,"burning metadata");
    auto progress=a.cook_progress;auto inf=b.cook_progress;
    w.set_resident({-1,0,0},false);w.set_resident({-2,0,0},false);
    for(int i=0;i<10;++i)w.tick();
    check(a.cook_progress==progress&&b.cook_progress==inf,"unload freezes processing");
    w.set_resident({-1,0,0},true);w.set_resident({-1,0,0},true);w.tick();
    check(std::abs(a.cook_progress-progress-.05f)<1e-5,"duplicate activation does not double tick");
    w.set_resident({-2,0,0},true);for(int i=0;i<80;++i)w.tick();
    check(a.slots[2].count>=3,"smelting output after resume");
    check(b.slots[2].type==B::Potion_Speed&&b.slots[2].count==1,"infusion output after resume");
    w.put({-1,0,0},E::Chest);w.tick();check(w.m_block_entities.at({-1,0,0}).type==E::Chest,"replace furnace with chest");
    w.erase({-33,0,0});w.tick();check(!w.m_block_entities.contains({-33,0,0}),"erase active station");
    w.unload_all();w.set_resident({1,0,0},true);w.tick();check(c.is_burning(),"reactivate after unload all");
    w.reset();w.tick();check(w.m_block_entities.empty(),"world reset clears active state");
    // Many insertions force unordered_map rehash; active pointers must remain valid.
    w.set_resident({0,0,0},true);
    auto& hot=w.put({0,0,0},E::Furnace);fuel(hot);
    for(int i=1;i<=100000;++i){auto& e=w.put({i*32,0,0},i%2?E::Furnace:E::Chest);if(e.type==E::Furnace)fuel(e);}
    w.residency_queries=0;w.metadata_queries=0;w.tick();
    check(hot.is_burning()&&w.metadata_queries==1,"rehash preserves active entity and exact tick count");
    check(w.residency_queries==0,"no per-tick residency searches");
    // Compare real tick body on identical populations. Idle furnaces retain slots,
    // recipes and metadata path; no GPU or disk involved in the benchmark.
    for(int active:{1,128,1024}){
        for(int i=1;i<active;++i)w.set_resident({i*2-1,0,0},true);
        std::vector<double> samples;
        for(int sample=0;sample<7;++sample){auto start=std::chrono::steady_clock::now();for(int i=0;i<100;++i)w.tick();samples.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/100);}
        std::sort(samples.begin(),samples.end());std::cout<<"BENCH active="<<active<<" stored="<<w.m_block_entities.size()<<" median_us="<<samples[3]<<" max_us="<<samples.back()<<'\n';
    }
    // Randomized lifecycle parity against a full scan oracle, with negatives and reactivation.
    w.reset();std::mt19937 rng(20261207);bool parity=true;
    for(int n=0;n<3000;++n){int x=int(rng()%9)-4,y=int(rng()%3)-1,z=int(rng()%9)-4;glm::ivec3 p{x*32+int(rng()%4),y*32,z*32};K ck{x,y,z};switch(rng()%5){case 0:w.set_resident(ck,true);break;case 1:w.set_resident(ck,false);break;case 2:w.put(p,E::Furnace);break;case 3:w.put(p,E::Chest);break;case 4:w.erase(p);break;}
        size_t expected=0;for(auto& [pos,e]:w.m_block_entities)if(e.type==E::Furnace&&w.loaded.contains(key(w.get_chunk_coords_for_world(pos.x,pos.y,pos.z))))++expected;
        w.metadata_queries=0;w.tick();parity&=w.metadata_queries==expected;
#if NEW_INDEX
        parity&=w.m_processing_entities.active_count()==expected;
#endif
    }
    check(parity,"3000 randomized streaming/placement operations match full scan");
    std::cout<<"RESULT "<<passed<<'/'<<checks<<'\n';return passed==checks?0:1;
}
