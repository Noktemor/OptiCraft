// Ограниченный тестовый стенд: реальный Logic_Manager::step и сериализация.
// Заглушки только для GLM, реестра блоков и памяти мира; нет GPU или физики.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <vector>
#include "world/logic/Logic_Manager.h"
#include "world/blocks/Block_Entity.h"
using K=std::array<int,3>;
Block_Entity_Type block_entity_type_for(Block_Types){return Block_Entity_Type::None;}
static K key(glm::ivec3 p){return {p.x,p.y,p.z};}
static int floor32(int x){return x/32-(x%32<0?1:0);}
static K ck(glm::ivec3 p){return {floor32(p.x),floor32(p.y),floor32(p.z)};}
Block_Registry::Block_Registry(){
 m_properties.resize(1024);
 for(auto& p:m_properties){p.is_solid=false;p.is_opaque=false;p.is_transparent=true;p.shape=Block_Shape::None;p.hardness=1;p.state=Block_State::Solid;}
 auto shape=[&](Block_Types t,Block_Shape s){m_properties[static_cast<unsigned>(t)].shape=s;};
 shape(Block_Types::Copper_Wire,Block_Shape::Wire);
 shape(Block_Types::Button,Block_Shape::Button);
 shape(Block_Types::Button_Pressed,Block_Shape::Button);
 shape(Block_Types::Repeater,Block_Shape::Plate);
 shape(Block_Types::Repeater_On,Block_Shape::Plate);
 shape(Block_Types::Copper_Meter,Block_Shape::Plate);
 shape(Block_Types::Lever,Block_Shape::LeverPost);
 shape(Block_Types::Lever_On,Block_Shape::LeverPost);
 m_properties[static_cast<unsigned>(Block_Types::Stone)].is_solid=true;
 m_properties[static_cast<unsigned>(Block_Types::Stone)].is_opaque=true;
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types t)const{return m_properties.at(static_cast<unsigned>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
struct World {
 std::map<K,std::pair<Block_Types,uint8_t>> blocks;
 std::set<K> loaded_chunks;
 mutable size_t load_calls=0,type_calls=0,write_calls=0;
 std::vector<K> writes;
 void set(glm::ivec3 p,Block_Types type,uint8_t meta=0){blocks[key(p)]={type,meta};}
 Logic_Manager::World_Access access(){
  Logic_Manager::World_Access a;
  a.type=[this](int x,int y,int z){++type_calls;auto it=blocks.find({x,y,z});return it==blocks.end()?Block_Types::Air:it->second.first;};
  a.meta=[this](int x,int y,int z){auto it=blocks.find({x,y,z});return it==blocks.end()?uint8_t(0):it->second.second;};
  a.loaded=[this](int x,int y,int z){++load_calls;return loaded_chunks.contains(ck({x,y,z}));};
  a.write=[this](int x,int y,int z,Block_Types t,uint8_t m){++write_calls;blocks[{x,y,z}]={t,m};writes.push_back({x,y,z});};
#if __has_include("world/logic/Copper_Resident_Node_Index.h")
  a.for_each_loaded_chunk=[this](const std::function<void(glm::ivec3)>& callback){for(const K& k:loaded_chunks)callback({k[0],k[1],k[2]});};
#endif
  return a;
 }
};
static bool check(bool ok,const char* name,int& total,int& passed){
 ++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';return ok;
}
int main(){
 int total=0,passed=0;
 constexpr int dormant=12000;
 std::ostringstream snapshot;
 snapshot<<"OC_COPPER 8 "<<(dormant+100)<<" 0 0\n";
 // Sleeping recipients of previously delivered NC events; every W is the
 // first E sequence. Same target has exactly one E in this scenario.
 snapshot<<"N 1 0 0\n";
 for(int i=0;i<dormant;++i) snapshot<<"N "<<(i+100)*32+2<<" 0 0\n";
 snapshot<<"I 1 0 0\n";
 for(int i=0;i<dormant;++i) snapshot<<"I "<<(i+100)*32+2<<" 0 0\n";
 for(int i=0;i<dormant;++i) snapshot<<"W "<<(i+100)*32+2<<" 0 0 "<<i<<"\n";
 for(int i=0;i<dormant;++i) snapshot<<"E "<<(i+100)*32+2<<" 0 0 "<<(i+100)*32+1<<" 0 0 "<<i<<" 15\n";
 snapshot<<"END\n";
 Logic_Manager logic;
 std::istringstream input(snapshot.str());
 check(logic.load(input),"load twelve thousand dormant NC deliveries",total,passed);
 World world;world.loaded_chunks.insert({0,0,0});world.set({1,0,0},Block_Types::Repeater);auto access=world.access();
 check(logic.pending_neighbor_deliveries()==dormant,"all sleeping deliveries preserved",total,passed);
 std::vector<double> elapsed;
 for(int i=0;i<12;++i){auto start=std::chrono::steady_clock::now();logic.step(access);
  elapsed.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count());}
 std::sort(elapsed.begin(),elapsed.end());
 std::cout<<"BENCH_NC_SLEEPING count="<<dormant<<" median_us="<<elapsed[6]<<" p95_us="<<elapsed.back()<<" loaded_calls="<<world.load_calls<<"\n";
 check(world.load_calls<1000,"dormant NCs do not trigger per-tick loaded queries",total,passed);
 check(logic.pending_neighbor_deliveries()==dormant,"sleeping delivery count stable across ticks",total,passed);
 std::ostringstream saved;logic.save(saved);
 Logic_Manager restored;std::istringstream saved_in(saved.str());
 check(restored.load(saved_in),"save and restore full dormant journal",total,passed);
 std::ostringstream roundtrip;restored.save(roundtrip);
 check(saved.str()==roundtrip.str(),"byte-identical snapshot roundtrip",total,passed);
 // Re-enable a sleeping recipient; it must consume exactly that event.
 glm::ivec3 receiver{100*32+2,0,0};
 world.loaded_chunks.insert(ck(receiver));world.set(receiver,Block_Types::Repeater);
 logic.step(access);
 check(logic.pending_neighbor_deliveries()<dormant,"reloaded NC is consumed",total,passed);
 std::ostringstream reactivated;logic.save(reactivated);
 check(reactivated.str().find("E 3202 0 0 ")==std::string::npos,"reactivated entry is absent from save",total,passed);
 check(logic.pending_neighbor_deliveries()>=dormant-2,"other sleeping deliveries survive",total,passed);
 // Verify a second pass and snapshot after physical cleanup.
 Logic_Manager replay;std::istringstream after(reactivated.str());
 check(replay.load(after),"snapshot with consumed delivery loads",total,passed);
 std::ostringstream replayed;replay.save(replayed);
 check(replayed.str()==reactivated.str(),"snapshot after consumption identical",total,passed);
 // 16k duplicate deliveries to an active repeater. The first wake is
 // coalesced but every E is recorded, consumed, and eventually compacted.
 world.set({1,0,0},Block_Types::Repeater);
 world.set({0,0,0},Block_Types::Lever_On);
 constexpr int repeats=16000;
 for(int i=0;i<repeats;++i)logic.notify_block_changed({0,0,0},Block_Types::Lever_On,0);
 const size_t before=logic.pending_neighbor_deliveries();
 check(before==dormant-1+repeats,"repeated NC deliveries are not silently coalesced",total,passed);
 logic.step(access);
 check(logic.pending_neighbor_deliveries()==dormant-1,"active NC drained without losing sleeping deliveries",total,passed);
 std::ostringstream compacted;logic.save(compacted);
 check(compacted.str().find("E 1 0 0 ")==std::string::npos,
       "consumed duplicates removed from persisted journal",total,passed);
 Logic_Manager after_compaction;
 std::istringstream compacted_input(compacted.str());
 check(after_compaction.load(compacted_input),"compacted NC journal snapshot loads",total,passed);
 uint64_t compacted_hash=1469598103934665603ull;
 for(unsigned char c:compacted.str()){compacted_hash^=c;compacted_hash*=1099511628211ull;}
 std::cout<<"COMPACTED_SNAPSHOT_HASH "<<compacted_hash<<"\n";
 std::ostringstream roundtrip2;after_compaction.save(roundtrip2);
 check(compacted.str()==roundtrip2.str(),"compacted snapshot roundtrip exact",total,passed);
 // Rebuilding indexes must preserve the next live notification as well.
 logic.notify_block_changed({0,0,0},Block_Types::Lever_On,0);
 check(logic.pending_neighbor_deliveries()==dormant,
       "new delivery accepted after compaction",total,passed);
 logic.step(access);
 check(logic.pending_neighbor_deliveries()==dormant-1,
       "new delivery consumed after compaction",total,passed);
 // A later sleeping chunk can still be restored with its exact pending E.
 glm::ivec3 second{101*32+2,0,0};
 world.loaded_chunks.insert(ck(second));world.set(second,Block_Types::Repeater);
 logic.step(access);
 check(logic.pending_neighbor_deliveries()==dormant-2,
       "unloaded journal index survives active churn",total,passed);
 std::ostringstream last;logic.save(last);
 uint64_t final_hash=1469598103934665603ull;
 for(unsigned char c:last.str()){final_hash^=c;final_hash*=1099511628211ull;}
 std::cout<<"FINAL_NC_HASH "<<final_hash<<"\n";
 std::cout<<"RESULT "<<passed<<"/"<<total<<"\n";
 return passed==total?0:1;
}
