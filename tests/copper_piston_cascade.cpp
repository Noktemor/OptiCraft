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
 int total=0, passed=0;
 constexpr int piston_count=96;
 World w;
 Logic_Manager logic;
 for(int i=0;i<piston_count;++i){
   const int x=i*12;
   const glm::ivec3 base{x,0,0},lever{x,1,0},front{x+1,0,0};
   w.loaded_chunks.insert(ck(base));w.loaded_chunks.insert(ck(lever));w.loaded_chunks.insert(ck(front));
   w.loaded_chunks.insert(ck({x+2,0,0}));
   w.set(base,Block_Types::Piston,1);
   w.set(lever,Block_Types::Lever_On);
   w.set(front,Block_Types::Stone);
   logic.track(base);logic.track(lever);
 }
 // Many resident wires deliberately live far away from the pistons.
 // The old unconditional post-piston solve rescans them needlessly.
 constexpr int remote_wires=384;
 for(int i=0;i<remote_wires;++i){
   const glm::ivec3 p{i,0,128};
   w.set(p,Block_Types::Copper_Wire);
   w.loaded_chunks.insert(ck(p));
   logic.track(p);
 }
 auto access=w.access();
 std::ostringstream digest;
 auto checksum=[](const std::string& s){uint64_t h=1469598103934665603ull;
    for(unsigned char c:s){h^=c;h*=1099511628211ull;}return h;};
 std::vector<double> micros;
 for(int tick=0;tick<8;++tick){
  if(tick==4){for(int i=0;i<piston_count;++i){
     const glm::ivec3 lever{i*12,1,0};w.set(lever,Block_Types::Lever);
     logic.notify_block_changed(lever,Block_Types::Lever,0);
  }}
  const auto before=std::chrono::steady_clock::now();
  logic.step(access);
  micros.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-before).count());
  const auto changes=logic.take_changed();
  if(tick==0){
     int heads=0,moved_stone=0;
     for(int i=0;i<piston_count;++i){
       const auto head=w.blocks.find({i*12+1,0,0});
       const auto stone=w.blocks.find({i*12+2,0,0});
       if(head!=w.blocks.end()&&head->second.first==Block_Types::Piston_Head)++heads;
       if(stone!=w.blocks.end()&&stone->second.first==Block_Types::Stone)++moved_stone;
     }
     std::cout<<"PISTON_HEADS "<<heads<<" MOVED_STONE "<<moved_stone<<"\n";
     check(heads==piston_count&&moved_stone==piston_count,
           "simultaneous pistons move their payload",total,passed);
  }
  digest<<tick<<":"<<changes.size()<<":"<<logic.pending_neighbor_deliveries()<<":"<<logic.moving_piston_count()<<":";
  for(const auto& changed:changes)digest<<changed.x<<","<<changed.y<<","<<changed.z<<";";
  for(int i=0;i<piston_count;++i){
     const auto a=w.blocks.find({i*12,0,0});
     const auto b=w.blocks.find({i*12+1,0,0});
     digest<<static_cast<unsigned>(a->second.first)<<","<<int(a->second.second)<<",";
     if(b!=w.blocks.end())digest<<static_cast<unsigned>(b->second.first)<<","<<int(b->second.second);
     digest<<";";
  }
#ifdef OPTICRAFT_NC_COMPACTION_V2
  if(tick==0){std::cout<<"PISTON_SOLVES_FIRST "<<logic.wire_solves_last_step()<<"\n";
    check(logic.wire_solves_last_step()==1,"no redundant full-wire solve after piston batch",total,passed);}
#endif
 }
 int extended=0, retracted=0;
 for(int i=0;i<piston_count;++i){
   const auto meta=w.blocks[{i*12,0,0}].second;
   if(meta&Block_Meta::active_bit)++extended;else ++retracted;
 }
 check(retracted>=48,"piston batch responds to power removal",total,passed);
 std::ostringstream persisted;logic.save(persisted);
 Logic_Manager restored;std::istringstream in(persisted.str());
 check(restored.load(in),"piston cascade state reloads",total,passed);
 std::ostringstream roundtrip;restored.save(roundtrip);
 check(roundtrip.str()==persisted.str(),"piston cascade state roundtrips",total,passed);
 const auto hash=checksum(digest.str());
 std::cout<<"PISTON_TRACE_HASH "<<hash<<"\n";
 std::cout<<"PISTON_STATE_HASH "<<checksum(persisted.str())<<"\n";
 std::cout<<"BENCH_PISTON_FIRST_US "<<micros[0]<<"\n";
 std::cout<<"RESULT_PISTON "<<passed<<"/"<<total<<"\n";
 // Bench the NC journal during continuous additions and consumptions while
 // dormant entries keep the index large. No event may disappear or reorder.
 {
  constexpr int sleeping=7000, repeats=26000;
  std::ostringstream snap;
  snap<<"OC_COPPER 8 "<<(sleeping+10)<<" 0 0\n";
  snap<<"N 1 0 0\n";
  for(int i=0;i<sleeping;++i)snap<<"N "<<(i+100)*32+2<<" 0 0\n";
  snap<<"I 1 0 0\n";
  for(int i=0;i<sleeping;++i)snap<<"I "<<(i+100)*32+2<<" 0 0\n";
  for(int i=0;i<sleeping;++i)snap<<"W "<<(i+100)*32+2<<" 0 0 "<<i<<"\n";
  for(int i=0;i<sleeping;++i)snap<<"E "<<(i+100)*32+2<<" 0 0 "<<(i+100)*32+1<<" 0 0 "<<i<<" 15\n";
  snap<<"END\n";
  Logic_Manager journal;std::istringstream input(snap.str());
  check(journal.load(input),"loads journal with sleeping recipients",total,passed);
  World world;world.loaded_chunks.insert({0,0,0});
  world.set({1,0,0},Block_Types::Repeater);
  world.set({0,0,0},Block_Types::Lever_On);
  auto handle=world.access();
  for(int i=0;i<repeats;++i)journal.notify_block_changed({0,0,0},Block_Types::Lever_On,0);
  check(journal.pending_neighbor_deliveries()==sleeping+repeats,"accepts repeated NC independently",total,passed);
  auto now=std::chrono::steady_clock::now();
  journal.step(handle);
  auto first_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-now).count();
  check(journal.pending_neighbor_deliveries()==sleeping,"consumes all active NC without touching sleeping",total,passed);
  std::ostringstream saved;journal.save(saved);
  const auto saved_hash=checksum(saved.str());
  std::cout<<"NC_SNAPSHOT_HASH "<<saved_hash<<"\n";
  std::cout<<"BENCH_NC_BATCH_US "<<first_us<<"\n";
#ifdef OPTICRAFT_NC_COMPACTION_V2
  check(journal.nc_compaction_scanned_last_step()<=512,"bounded physical NC copying on first tick",total,passed);
#endif
  size_t max_scanned=0;double max_maintenance_us=0;
  for(int tick=0;tick<160;++tick){
    // New entries while a previous generation is being copied must reach
    // the active recipient and must never disappear in the final swap.
    if(tick==5)for(int i=0;i<80;++i)
      journal.notify_block_changed({0,0,0},Block_Types::Lever_On,0);
    now=std::chrono::steady_clock::now();journal.step(handle);
    const double elapsed=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-now).count();
    max_maintenance_us=std::max(max_maintenance_us,elapsed);
#ifdef OPTICRAFT_NC_COMPACTION_V2
    max_scanned=std::max(max_scanned,journal.nc_compaction_scanned_last_step());
#endif
  }
  std::ostringstream final;journal.save(final);
  auto persisted_events=[](const std::string& snapshot){
    std::istringstream in(snapshot);std::string line,events;
    while(std::getline(in,line))if(line.starts_with("E ")||line.starts_with("W "))
      events+=line+"\n";
    return events;
  };
  check(persisted_events(final.str())==persisted_events(saved.str()),
        "same pending NC and wake order after incremental maintenance",total,passed);
  check(journal.pending_neighbor_deliveries()==sleeping,"pending NC count remains exact",total,passed);
  std::cout<<"NC_PHYSICAL_RETAINED "
#ifdef OPTICRAFT_NC_COMPACTION_V2
   <<journal.physical_neighbor_deliveries()
#else
   <<sleeping
#endif
   <<" MAX_COMPACTION_ROWS "<<max_scanned<<" MAX_MAINTENANCE_US "<<max_maintenance_us<<"\n";
#ifdef OPTICRAFT_NC_COMPACTION_V2
  check(max_scanned<=512,"each tick scans no more than 512 rows",total,passed);
  check(journal.physical_neighbor_deliveries()<=sleeping+1024,"old journal eventually physically reclaimed",total,passed);
#endif
  // Another active event after compacting and resuming, and reload a dormant
  // chunk to check that the original delivery retains its sequence.
  journal.notify_block_changed({0,0,0},Block_Types::Lever_On,0);
  journal.step(handle);
  check(journal.pending_neighbor_deliveries()==sleeping,"new NC still delivered after compaction",total,passed);
  glm::ivec3 recipient{100*32+2,0,0};world.loaded_chunks.insert(ck(recipient));
  world.set(recipient,Block_Types::Repeater);
  journal.step(handle);
  check(journal.pending_neighbor_deliveries()==sleeping-1,"sleeping event restored after journal compaction",total,passed);
  std::cout<<"RESULT "<<passed<<"/"<<total<<"\n";
 }
 // Consume a row AFTER it has already been copied to the scratch generation.
 // This must mark the scratch copy too, otherwise compaction resurrects NC.
 {
  constexpr int sleeping=600,repeat=3000;
  std::ostringstream snap;
  snap<<"OC_COPPER 8 "<<(sleeping+10)<<" 0 0\n";
  snap<<"N 1 0 0\nI 1 0 0\n";
  for(int i=0;i<sleeping;++i){
   const int x=(i+100)*32+2;
   snap<<"N "<<x<<" 0 0\nI "<<x<<" 0 0\n";
  }
  for(int i=0;i<sleeping;++i)snap<<"W "<<(i+100)*32+2<<" 0 0 "<<i<<"\n";
  for(int i=0;i<sleeping;++i)
   snap<<"E "<<(i+100)*32+2<<" 0 0 "<<(i+100)*32+1<<" 0 0 "<<i<<" 15\n";
  snap<<"END\n";
  Logic_Manager journal;std::istringstream in(snap.str());
  check(journal.load(in),"late consumption: restore dormant events",total,passed);
  World world;world.loaded_chunks.insert({0,0,0});
  world.set({1,0,0},Block_Types::Repeater);
  world.set({0,0,0},Block_Types::Lever_On);
  auto accessor=world.access();
  for(int i=0;i<repeat;++i)
    journal.notify_block_changed({0,0,0},Block_Types::Lever_On,0);
  journal.step(accessor);
  check(journal.pending_neighbor_deliveries()==sleeping,
        "late consumption: active burst drained",total,passed);
  const glm::ivec3 first{100*32+2,0,0};
  world.loaded_chunks.insert(ck(first));world.set(first,Block_Types::Repeater);
  journal.step(accessor);
  check(journal.pending_neighbor_deliveries()==sleeping-1,
        "late consumption: copied NC stays consumed",total,passed);
  world.loaded_chunks.erase(ck(first));
  for(int i=0;i<32;++i)journal.step(accessor);
  std::ostringstream save;journal.save(save);
  Logic_Manager restored;std::istringstream restore(save.str());
  const bool restored_ok=restored.load(restore);
  std::ostringstream round;
  if(restored_ok)restored.save(round);
  check(restored_ok&&round.str()==save.str()&&
        journal.pending_neighbor_deliveries()==sleeping-1,
        "late consumption: no resurrection after publishing new index",total,passed);
#ifdef OPTICRAFT_NC_COMPACTION_V2
  check(journal.physical_neighbor_deliveries()<=sleeping+1,
        "late consumption: most dead rows reclaimed",total,passed);
#endif
  std::cout<<"NC_LATE_SNAPSHOT_HASH "<<checksum(save.str())<<"\n";
 }

 // A rejected transactional writer must not publish movement, drops or
 // body displacement. Retry without changing the power source.
 for(bool fragile:{false,true}){
  World world;Logic_Manager logic;const glm::ivec3 base{31,0,0},lever{31,1,0},front{32,0,0},dst{33,0,0};
  world.loaded_chunks.insert(ck(base));world.loaded_chunks.insert(ck(front));
  world.set(base,Block_Types::Piston,1);world.set(lever,Block_Types::Lever_On);
  world.set(front,fragile?Block_Types::Copper_Wire:Block_Types::Stone,7);
  logic.track(base);logic.track(lever);auto handle=world.access();
  bool accept=false;int attempts=0,commits=0,drops=0;
  handle.write_batch=[&](const std::vector<Logic_Manager::Block_Edit>& edits){++attempts;if(!accept)return false;for(const auto& e:edits)world.set(e.pos,e.type,e.meta);return true;};
  handle.piston_entities=[&](const auto&,const auto&,glm::ivec3,bool,std::function<void()>& commit){commit=[&]{++commits;};return true;};
  handle.piston_drop=[&](const auto&){++drops;};
  logic.step(handle);auto changes=logic.take_changed();
  check(attempts==1&&world.blocks[key(base)].second==1&&world.blocks[key(front)].first==(fragile?Block_Types::Copper_Wire:Block_Types::Stone),"rejected piston batch leaves blocks unchanged",total,passed);
  check(logic.moving_piston_count()==0&&commits==0&&drops==0&&changes.empty(),"rejected piston batch has no side effects",total,passed);
  accept=true;logic.step(handle);changes=logic.take_changed();
  check(attempts==2&&logic.moving_piston_count()==1&&world.blocks[key(front)].first==Block_Types::Piston_Head,"piston retries after rejection",total,passed);
  check(commits==1&&drops==(fragile?1:0)&&!changes.empty()&&(fragile||world.blocks[key(dst)]==std::make_pair(Block_Types::Stone,uint8_t(7))),"accepted piston commits effects and metadata once",total,passed);
 }
 std::cout<<"RESULT_TOTAL "<<passed<<"/"<<total<<"\n";
 return passed==total?0:1;
}
