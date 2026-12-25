#include "world/logic/Lectern.h"
#include "world/blocks/Glazed_Tiles.h"
#include "world/blocks/Record_Player.h"
#include "world/logic/Cauldron_Logic.h"
// Ограниченный тестовый стенд: реальный Logic_Manager::step и сериализация.
// Заглушки только для GLM, реестра блоков и памяти мира; нет GPU или физики.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <vector>
#include "world/logic/Logic_Manager.h"
#include "world/logic/Copper_Automation.h"
#include "world/logic/Copper_Meter.h"
#include "world/logic/Dispenser_Flask.h"
#include "world/logic/Dispenser_Exchange.h"
#include "world/fluids/Liquid_Bucket.h"
#include "world/logic/Copper_Resonator.h"
#include "world/logic/Memory_Lantern.h"
#include "world/logic/Signal_Target.h"
#include "world/logic/Echo_Sensor.h"
#include "world/logic/Copper_Assembler.h"
#include "world/logic/Copper_Gates.h"
#include "world/logic/Copper_Tripwire.h"
#include "world/logic/Rift_Sensor_Sky.h"
#include "world/logic/Hopper.h"
#include "world/logic/Copper_Wire_Topology.h"
#include "world/blocks/Block_Entity.h"
#include "world/blocks/Record_Player.h"
using K=std::array<int,3>;
Block_Entity_Type block_entity_type_for(Block_Types){return Block_Entity_Type::None;}
static K key(glm::ivec3 p){return {p.x,p.y,p.z};}
static int floor32(int x){return x/32-(x%32<0?1:0);}
static K ck(glm::ivec3 p){return {floor32(p.x),floor32(p.y),floor32(p.z)};}
Block_Registry::Block_Registry(){
 m_properties.resize(1400);
 for(auto& p:m_properties){p.is_solid=false;p.is_opaque=false;p.is_transparent=true;p.shape=Block_Shape::None;p.hardness=1;p.state=Block_State::Solid;}
 auto shape=[&](Block_Types t,Block_Shape s){m_properties[static_cast<unsigned>(t)].shape=s;};
 shape(Block_Types::Copper_Wire,Block_Shape::Wire);
 shape(Block_Types::Button,Block_Shape::Button);
 shape(static_cast<Block_Types>(298),Block_Shape::FenceGate);
 shape(static_cast<Block_Types>(300),Block_Shape::Trapdoor);
 shape(static_cast<Block_Types>(429),Block_Shape::Trapdoor);
 shape(static_cast<Block_Types>(299),Block_Shape::Door);
 shape(static_cast<Block_Types>(430),Block_Shape::Door);
 shape(static_cast<Block_Types>(302),Block_Shape::Button);
 shape(Block_Types::Button_Pressed,Block_Shape::Button);
 shape(Block_Types::Repeater,Block_Shape::Plate);
 shape(Block_Types::Repeater_On,Block_Shape::Plate);
 shape(Block_Types::Copper_Meter,Block_Shape::Plate);
 shape(Block_Types::Lever,Block_Shape::LeverPost);
 shape(Block_Types::Lever_On,Block_Shape::LeverPost);
 for(unsigned id=Glazed_Tiles::first;id<=Glazed_Tiles::last;++id){m_properties[id].is_solid=true;m_properties[id].is_opaque=true;}
 m_properties[static_cast<unsigned>(Block_Types::Stone)].is_solid=true;
 m_properties[static_cast<unsigned>(Block_Types::Stone)].is_opaque=true;
 m_properties[static_cast<unsigned>(Block_Types::Observer)].is_solid=true;
 m_properties[static_cast<unsigned>(Block_Types::Observer)].is_opaque=true;
 for(const unsigned id:{301u,405u,407u,428u,432u,436u})m_properties[id].shape=Block_Shape::PressurePlate;
 for(const auto sticky:{Block_Types::Slime_Block,Block_Types::Amber_Resin,Block_Types::Sticky_Piston,Block_Types::Piston})
  m_properties[static_cast<unsigned>(sticky)].is_solid=true;
 for(const unsigned id:{512u,513u,681u,682u,982u,965u,259u,975u,976u,978u,979u,980u}){
  m_properties[id].is_solid=true;
  m_properties[id].is_opaque=true;
 }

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
#include "copper_circuits.inl"
#include "copper_commands.inl"
int main(){
 int total=0,passed=0;
 {
  // Admission occurs in the arriving section before publication. It may be
  // replayed by the arrival journal, but may not fire or duplicate a device.
  World w;Logic_Manager l;
  const glm::ivec3 p{48,7,8},source{47,7,8};
  w.set(p,Block_Types::Copper_Dispenser,1);
  w.set(source,Block_Types::Copper_Cell);
  auto a=w.access();unsigned fired=0;
  a.fire_actuator=[&](glm::ivec3 q,Block_Types t,uint8_t)->Logic_Manager::Actuator_Result{
   if(q==p&&t==Block_Types::Copper_Dispenser)++fired;
   return true;
  };
  l.discover_resident_block(p,Block_Types::Copper_Dispenser,1);
  l.discover_resident_block(p,Block_Types::Copper_Dispenser,1);
  for(int i=0;i<8;++i)l.step(a);
  check(l.tracked_count()==1&&fired==0,"arrival replay is idempotent; private section never fires",total,passed);
  w.loaded_chunks.insert({1,0,0});
  for(int i=0;i<12;++i)l.step(a);
  check(fired==1,"saved powered dispenser wakes on publication without nearby scan",total,passed);
  l.discover_resident_block(p,Block_Types::Copper_Dispenser,1|Copper_Automation::latched);
  for(int i=0;i<12;++i)l.step(a);
  check(fired==1,"re-admission of latched device does not replay pulse",total,passed);
 }
 test_circuits(total,passed);
 test_copper_commands(total,passed);
 World world;world.loaded_chunks.insert({0,0,0});world.loaded_chunks.insert({-1,0,0});
 Logic_Manager logic;
 const std::vector<std::pair<glm::ivec3,Block_Types>> circuit={
  {{-2,0,0},Block_Types::Lever_On},{{-1,0,0},Block_Types::Copper_Wire},
  {{0,0,0},Block_Types::Copper_Wire},{{1,0,0},Block_Types::Repeater},
  {{3,0,0},Block_Types::Copper_Lamp},{{4,0,0},Block_Types::Copper_Daylight},
  {{5,0,0},Block_Types::Copper_Meter},{{-3,0,0},Block_Types::Observer},
  {{-4,0,0},Block_Types::Piston}
 };
 for(auto [p,t]:circuit){world.set(p,t);logic.track(p);}
 // Preserved unloaded nodes (not simulated), including negative chunk bounds.
 for(int i=0;i<30000;++i)logic.track({(i+200)*32,0,0});
 for(int i=0;i<8;++i)logic.track({-(i+201)*32,0,0});
 check(logic.tracked_count()==circuit.size()+30008,"tracked-node persistence",total,passed);
 auto w=world.access();
 std::ostringstream trace;
 for(int tick=0;tick<21;++tick){
  if(tick==5){world.set({-2,0,0},Block_Types::Lever);logic.notify_block_changed({-2,0,0},Block_Types::Lever,0);}
  if(tick==11){world.set({-2,0,0},Block_Types::Lever_On);logic.notify_block_changed({-2,0,0},Block_Types::Lever_On,0);}
  if(tick==14){world.loaded_chunks.erase({-1,0,0});}
  if(tick==17){world.loaded_chunks.insert({-1,0,0});}
  logic.step(w);
  auto changes=logic.take_changed();auto triggers=logic.take_triggered();
  trace<<tick<<":"<<changes.size()<<":"<<triggers.size()<<":"<<logic.pending_neighbor_deliveries()<<":";
  for(auto [p,t]:circuit){auto it=world.blocks.find(key(p));trace<<static_cast<int>(it->second.first)<<","<<int(it->second.second)<<",";}
  trace<<"wire:"<<logic.wire_signal({-1,0,0}).value_or(-1)<<","<<logic.wire_signal({0,0,0}).value_or(-1)<<";\n";
 }
 std::stringstream snap;logic.save(snap);
 uint64_t state_hash=1469598103934665603ULL;
 for(unsigned char c:snap.str()){state_hash^=c;state_hash*=1099511628211ULL;}
 std::cout<<"STATE_HASH "<<state_hash<<"\n";
 Logic_Manager restored;check(restored.load(snap),"restore copper snapshot",total,passed);
 check(restored.tracked_count()==logic.tracked_count(),"snapshot retains unloaded nodes",total,passed);
 check(restored.pending_neighbor_deliveries()==logic.pending_neighbor_deliveries(),"snapshot retains ordered NC deliveries",total,passed);
 // New step replay after load must use exactly the same derived index.
 std::ostringstream before,after;logic.save(before);restored.save(after);
 check(before.str()==after.str(),"snapshot roundtrip exact",total,passed);
 // Replay a restored state on an independent world after sleeping chunks return.
 World replay=world;
 auto replay_access=replay.access();
 for(int i=0;i<5;++i){logic.step(w);restored.step(replay_access);}
 check(world.blocks==replay.blocks,"restored world block parity",total,passed);
 std::ostringstream original_after,replay_after;
 logic.save(original_after);restored.save(replay_after);
 check(original_after.str()==replay_after.str(),"restored timer and NC ordering parity",total,passed);
#if __has_include("world/logic/Copper_Resident_Node_Index.h")
 // Source-of-truth sorted set vs chunk index under random insert/erase/unload.
 Copper_Resident_Node_Index spatial;std::set<K> oracle,live;
 std::mt19937 rng(20261207);bool spatial_parity=true;
 for(int i=0;i<3000;++i){
  int x=int(rng()%240)-120,y=int(rng()%15)-7,z=int(rng()%80)-40;
  K pos{x*32+int(rng()%32),y*32+int(rng()%32),z*32+int(rng()%32)};
  if(rng()%3==0){oracle.erase(pos);spatial.erase(pos);}else{oracle.insert(pos);spatial.insert(pos);}
  if(i%100==0){
   K chunk=Copper_Resident_Node_Index::chunk_of(pos);live.insert(chunk);
   std::vector<K> got;
   spatial.gather([&](const auto& cb){for(const K& c:live)cb(c);cb(chunk);},
     [&](const K& k){return live.count(Copper_Resident_Node_Index::chunk_of(k))!=0;},got);
   std::vector<K> expected;for(const K& k:oracle)
     if(live.count(Copper_Resident_Node_Index::chunk_of(k)))expected.push_back(k);
   spatial_parity&=(got==expected);
  }
 }
 check(spatial_parity,"random node index exactly matches ordered set",total,passed);
 check(Copper_Resident_Node_Index::chunk_of(K{-1,-32,-33})==K{-1,-1,-2},"floor division for negative chunks",total,passed);
 spatial.rebuild(oracle);std::vector<K> post_rebuild;
 spatial.gather([&](const auto& cb){for(const K& c:live)cb(c);},
   [&](const K& k){return live.contains(Copper_Resident_Node_Index::chunk_of(k));},post_rebuild);
 std::vector<K> expected;for(const K& k:oracle)
   if(live.contains(Copper_Resident_Node_Index::chunk_of(k)))expected.push_back(k);
 check(post_rebuild==expected,"rebuild retains exactly the same resident nodes",total,passed);
#endif
 const auto trace_text=trace.str();
 uint64_t hash=1469598103934665603ULL;for(unsigned char c:trace_text){hash^=c;hash*=1099511628211ULL;}
 std::cout<<"TRACE_HASH "<<hash<<"\n";

 // Stress restored, sleeping timers and ordered neighbor wakes. Neither
 // should be polled every tick while their chunks are not resident.
 {
  constexpr int sleeping=12000;
  constexpr int live_buttons=24;
  std::ostringstream persisted;
  persisted<<"OC_COPPER 8 "<<(2*sleeping+live_buttons+32)<<" 0 0\n";
  for(int i=0;i<sleeping;++i) persisted<<"N "<<((i+10)*32+2)<<" 0 0\n";
  for(int i=0;i<live_buttons;++i) persisted<<"N "<<i<<" 0 8\n";
  for(int i=0;i<sleeping;++i) persisted<<"B "<<((i+10)*32+2)<<" 0 0 2 "<<i<<"\n";
  for(int i=0;i<live_buttons;++i) persisted<<"B "<<i<<" 0 8 2 "<<(sleeping+i)<<"\n";
  for(int i=0;i<sleeping;++i) persisted<<"W "<<((i+10)*32+2)<<" 0 0 "<<(sleeping+live_buttons+i)<<"\n";
  persisted<<"END\n";
  Logic_Manager sleeping_logic;
  std::istringstream snapshot_input(persisted.str());
  const bool loaded=sleeping_logic.load(snapshot_input);
  check(loaded,"restores 12k unloaded timed buttons and ordered wakes",total,passed);
  if(loaded){
   World active_world;active_world.loaded_chunks.insert({0,0,0});
   for(int i=0;i<live_buttons;++i)active_world.set({i,0,8},Block_Types::Button_Pressed);
   auto accessor=active_world.access();
   const auto begin_queries=active_world.load_calls;
   const auto start=std::chrono::steady_clock::now();
   sleeping_logic.step(accessor);
   const auto elapsed=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
   const auto queries=active_world.load_calls-begin_queries;
   std::ostringstream checkpoint;sleeping_logic.save(checkpoint);
   const std::string recorded=checkpoint.str();
   uint64_t sleeping_hash=1469598103934665603ULL;
   for(unsigned char c:recorded){sleeping_hash^=c;sleeping_hash*=1099511628211ULL;}
   std::cout<<"DORMANT_SNAPSHOT_HASH "<<sleeping_hash<<"\n";
   std::cout<<"BENCH_SLEEPING_TIMERS dormant="<<sleeping<<" active="<<live_buttons
            <<" us="<<elapsed<<" loaded_queries="<<queries<<"\n";
   check(recorded.find("B 322 0 0 2 0\n")!=std::string::npos,
         "unloaded button timer stays paused",total,passed);
   check(recorded.find("W 322 0 0 ")!=std::string::npos,
         "unloaded wake retains its sequence",total,passed);
   check(recorded.find("B 0 0 8 1 ")!=std::string::npos,
         "resident button timer advances once",total,passed);
   check(queries<1500,"unloaded timers avoid per-tick world.loaded scans",total,passed);
   // Reactivate one sleeping timer; its remaining time and corresponding NC
   // must still be intact after the long unloaded interval.
   active_world.loaded_chunks.insert(ck({322,0,0}));
   active_world.set({322,0,0},Block_Types::Button_Pressed);
   sleeping_logic.step(accessor);
   sleeping_logic.step(accessor);
   check(active_world.blocks[key({322,0,0})].first==Block_Types::Button,
         "reloaded sleeping button resumes and releases",total,passed);
   std::ostringstream after_revival;sleeping_logic.save(after_revival);
   check(after_revival.str().find("B 322 0 0 ")==std::string::npos,
         "finished timer removed from persisted state",total,passed);
  }
 }

 // Cross-type scheduled tick FIFO: with equal priority an older button tick,
 // observer transition, and newer button tick must execute in sequence order.
 {
  std::stringstream fifo_snapshot;
  fifo_snapshot<<"OC_COPPER 8 20 0 0\n"
               <<"N 1 0 0\nN 3 0 0\nN 5 0 0\n"
               <<"B 1 0 0 1 9\nB 3 0 0 1 7\nO 5 0 0 1 8\nEND\n";
  World fifo_world;fifo_world.loaded_chunks.insert({0,0,0});
  fifo_world.set({1,0,0},Block_Types::Button_Pressed);
  fifo_world.set({3,0,0},Block_Types::Button_Pressed);
  fifo_world.set({5,0,0},Block_Types::Observer);
  Logic_Manager fifo_logic;
  check(fifo_logic.load(fifo_snapshot),"loads interleaved FIFO scheduled ticks",total,passed);
  fifo_logic.step(fifo_world.access());
  check(fifo_world.writes==std::vector<K>{{3,0,0},{5,0,0},{1,0,0}},
        "buttons and observer keep cross-type FIFO sequence",total,passed);
 }
 // Same active selection for sleeping observer transitions, including
 // restoring a delayed pulse after its chunk becomes resident again.
 {
  constexpr int sleeping=8000;
  std::ostringstream snapshot;
  snapshot<<"OC_COPPER 8 10000 0 0\n";
  for(int i=0;i<sleeping;++i)snapshot<<"N "<<((i+100)*32+4)<<" 0 0\n";
  for(int i=0;i<3;++i)snapshot<<"N "<<(i+2)<<" 0 4\n";
  for(int i=0;i<sleeping;++i)snapshot<<"O "<<((i+100)*32+4)<<" 0 0 2 "<<i<<"\n";
  for(int i=0;i<3;++i)snapshot<<"O "<<(i+2)<<" 0 4 2 "<<(sleeping+i)<<"\n";
  snapshot<<"END\n";
  Logic_Manager observer_logic;
  std::istringstream in(snapshot.str());
  const bool restored=observer_logic.load(in);
  check(restored,"restore 8k sleeping observer pulses",total,passed);
  if(restored){
   World observer_world;observer_world.loaded_chunks.insert({0,0,0});
   for(int i=0;i<3;++i)observer_world.set({i+2,0,4},Block_Types::Observer);
   auto accessor=observer_world.access();
   const size_t initial_queries=observer_world.load_calls;
   const auto begin=std::chrono::steady_clock::now();
   observer_logic.step(accessor);
   const double microseconds=std::chrono::duration<double,std::micro>(
       std::chrono::steady_clock::now()-begin).count();
   const size_t queries=observer_world.load_calls-initial_queries;
   std::ostringstream after;observer_logic.save(after);
   const auto data=after.str();
   uint64_t state=1469598103934665603ULL;
   for(unsigned char c:data){state^=c;state*=1099511628211ULL;}
   std::cout<<"OBSERVER_SLEEPING_HASH "<<state<<"\n";
   std::cout<<"BENCH_SLEEPING_OBSERVERS dormant="<<sleeping<<" active=3 us="
            <<microseconds<<" loaded_queries="<<queries<<"\n";
   check(data.find("O 3204 0 0 2 0\n")!=std::string::npos,
         "unloaded observer retains pending transition",total,passed);
   check(data.find("O 2 0 4 1 8000\n")!=std::string::npos,
         "active observer pulse decrements exactly once",total,passed);
   check(queries<500,"unloaded observer timers avoid loaded checks",total,passed);
   observer_world.loaded_chunks.insert(ck({3204,0,0}));
   observer_world.set({3204,0,0},Block_Types::Observer);
   observer_logic.step(accessor);
   observer_logic.step(accessor);
   check((observer_world.blocks[key({3204,0,0})].second&Block_Meta::active_bit)!=0u,
         "reloaded observer executes saved transition",total,passed);
  }
 }
 {
  using B=Block_Types;
  const glm::ivec3 up{0,1,0},base{31,31,31};
  for(const auto d:Copper_Wire_Topology::cardinal)for(auto lo:{base,glm::ivec3(0,-1,0)}) {
    World w;Logic_Manager logic;
    for(int x=-2;x<=2;++x)for(int y=-2;y<=2;++y)for(int z=-2;z<=2;++z)w.loaded_chunks.insert({x,y,z});
    const auto led=lo-d,high=lo+d+up,end=high+d;
    for(auto p:{lo-up,led-up,high-up,end-up})w.set(p,B::Stone);
    w.set(led,B::Lever_On);w.set(lo,B::Copper_Wire);w.set(high,B::Copper_Wire);w.set(end,B::Copper_Wire);
    for(auto p:{led,lo,high,end})logic.track(p);
    auto a=w.access();
    for(int i=0;i<3;++i)logic.step(a);
    auto signal=[&](glm::ivec3 p){return logic.wire_signal(p).value_or(0);};
    const auto trace=[&](const char* label){std::cout<<label<<' '<<lo.x<<','<<lo.y<<','<<lo.z<<" d="<<d.x<<','<<d.z<<" -> "<<signal(lo)<<','<<signal(high)<<','<<signal(end)<<'\n';};
    trace("on");
    check(signal(lo)==15&&signal(high)==14&&signal(end)==13,"step wire exact attenuation",total,passed);
    w.set(lo+up,B::Stone);logic.notify_block_changed(lo+up,B::Stone,0);
    for(int i=0;i<3;++i)logic.step(a);
    trace("lid");
    check(signal(lo)==15&&signal(high)==0&&signal(end)==0,"solid overhead breaks step signal",total,passed);
    w.set(lo+up,B::Air);logic.notify_block_changed(lo+up,B::Air,0);
    for(int i=0;i<3;++i)logic.step(a);
    trace("relit");
    check(signal(lo)==15&&signal(high)==14&&signal(end)==13,"removing overhead relights",total,passed);
  }
 }
 {
  using B=Block_Types;
  const glm::ivec3 low{31,5,8},high{32,6,8},base{32,5,8};
  for(auto material:{B::Stone,B(260),B(784),B(799)}){
   World w;w.loaded_chunks={ck(low),ck(high)};
   Logic_Manager logic;auto a=w.access();
   auto set=[&](glm::ivec3 p,B b){w.set(p,b);logic.notify_block_changed(p,b,0);};
   set(base,material);set(low,B::Copper_Wire);set(high,B::Copper_Wire);
   logic.track(low);logic.track(high);
   set({30,5,8},B::Copper_Cell);logic.step(a);
   check(logic.wire_signal(high).value_or(0)==14,"step carries power upwards across seam",total,passed);
   set({30,5,8},B::Air);set({33,6,8},B::Copper_Cell);logic.step(a);
   check(logic.wire_signal(low).value_or(0)==(material==B::Stone?14:0),"only opaque step carries power down",total,passed);
   set({30,5,8},B::Copper_Cell);set({33,6,8},B::Air);set({31,6,8},B::Stone);logic.step(a);
   check(logic.wire_signal(high).value_or(0)==0,"ceiling cuts rising wire",total,passed);
  }
 }
 {
  using B=Block_Types;
  // A meter facing south has its rear at z=31. A container at z=30
  // may be read through that one solid block, but not through glass, air
  // or another full block. A direct inventory retains priority at level 0.
  World w;
  w.loaded_chunks={{0,0,0},{0,0,1}};
  Logic_Manager logic;
  const glm::ivec3 meter{8,5,32},rear{8,5,31},far{8,5,30},side{9,5,32},power{9,5,31};
  auto set=[&](glm::ivec3 p,B b,uint8_t m=0){w.set(p,b,m);logic.notify_block_changed(p,b,m);};
  auto access=w.access();
  std::map<K,int> container;
  access.container_signal=[&](glm::ivec3 p)->std::optional<int>{
   auto it=container.find(key(p));return it==container.end()?std::nullopt:std::optional<int>{it->second};
  };
  auto step=[&](){logic.step(access);return w.blocks.at(key(meter)).second>>4u;};
  const auto facing=Block_Meta::facing_south;
  set(meter,B::Copper_Meter,facing);logic.track(meter);
  for(bool indirect:{false,true}){
   const auto target=indirect?far:rear;
   if(indirect)set(rear,B::Stone);
   for(int bites=0;bites<7;++bites){
    set(target,B::Cake,bites);step();step();
    check(step()==14-2*bites,"cake signal tracks remaining slices",total,passed);
   }
   set(target,B::End_Portal_Frame_Filled);step();step();
   check(step()==15,"filled portal frame reads full",total,passed);
   set(target,B::End_Portal_Frame);step();step();
   check(step()==0,"empty portal frame resets meter",total,passed);
  }
  set(rear,B::Stone);set(far,B::Chest);container[key(far)]=7;
  std::vector<int> trace{step(),step(),step()};
  check(trace==std::vector<int>{0,0,7},"meter reads inventory through one full block after two ticks",total,passed);
  container[key(far)]=11;
  trace={step(),step(),step()};
  check(trace==std::vector<int>{7,7,11},"through-block meter updates on inventory-only change",total,passed);
  set(rear,B::Air);step();step();
  check(step()==0,"meter does not read inventory through air",total,passed);
  set(rear,B::Stone);
  set(power,B::Repeater_On,Block_Meta::facing_west);w.set(power+glm::ivec3(1,0,0),B::Lever_On);
  step();step();
  check(step()==15,"strong rear input overrides farther inventory",total,passed);
  set(power,B::Air);set(rear,B::Chest);container[key(rear)]=0;
  step();step();
  check(step()==0,"direct empty container does not fall through",total,passed);
  set(rear,B::Stone);container.erase(key(rear));w.loaded_chunks.erase(ck(rear));
  step();step();
  check(step()==0,"unloaded rear is not read",total,passed);
  w.loaded_chunks.insert(ck(rear));step();step();
  check(step()==11,"reloaded rear refreshes through-block meter",total,passed);
  set(meter,B::Copper_Meter,uint8_t(facing|4u|(11u<<4u)));
  set(side,B::Repeater_On,Block_Meta::facing_west);w.set(side+glm::ivec3(1,0,0),B::Lever_On);
  step();step();
  check(step()==0,"meter subtracts a directed side input",total,passed);
 }
 {
  using B=Block_Types;
  for(int delay=1;delay<=4;++delay){
   World w;w.loaded_chunks={{0,0,0}};
   Logic_Manager logic;
   const glm::ivec3 q{10,5,10},in{10,5,9};
   const uint8_t meta=uint8_t(Block_Meta::facing_south|((delay-1)<<2));
   w.set(q,B::Repeater,meta);logic.track(q);
   w.set(in,B::Lever);
   auto a=w.access();
   logic.step(a);
   w.set(in,B::Lever_On);logic.notify_block_changed(in,B::Lever_On,0);
   std::vector<int> actual,expected;
   for(int t=0;t<=2*delay;++t){
    logic.step(a);actual.push_back(w.blocks.at(key(q)).first==B::Repeater_On);
    expected.push_back(t==2*delay);
   }
   check(actual==expected,"repeater rising delay 1..4 redstone ticks",total,passed);
   w.set(in,B::Lever);logic.notify_block_changed(in,B::Lever,0);
   actual.clear();
   for(int t=0;t<=2*delay;++t){
    logic.step(a);actual.push_back(w.blocks.at(key(q)).first==B::Repeater_On);
   }
   for(auto& b:expected)b=1-b;
   check(actual==expected,"repeater falling delay 1..4 redstone ticks",total,passed);
  }
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  const glm::ivec3 pos{8,5,8},watched{8,5,7};
  w.set(pos,B::Observer,0);logic.track(pos);
  auto access=w.access();
  logic.step(access);
  w.set(watched,B::Stone);logic.notify_block_changed(watched,B::Stone,0);
  std::vector<int> trace;
  for(int t=0;t<5;++t){
   logic.step(access);trace.push_back((w.blocks.at(key(pos)).second&Block_Meta::active_bit)!=0u);
  }
  check(trace==std::vector<int>{0,0,1,1,0},"observer rear pulse delay and width are two game ticks",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{0,0,1}};
  Logic_Manager logic;
  const glm::ivec3 meter{8,5,33},rear{8,5,32},far{8,5,31};
  w.set(meter,B::Copper_Meter,Block_Meta::facing_south);logic.track(meter);
  w.set(rear,B::Stone);
  unsigned calls=0;
  bool correct_side=true;
  int level=0;
  auto a=w.access();
  // The same test source also compiles against the baseline World_Access.
  const auto install=[](auto& access,auto callback){
   if constexpr(requires{access.item_frame_signal=callback;})access.item_frame_signal=callback;
  };
  install(a,[&](glm::ivec3 support,glm::ivec3 outward)->std::optional<int>{
   ++calls;
   if(support!=rear||outward!=glm::ivec3(0,0,-1)||!correct_side)return std::nullopt;
   return level;
  });
  auto step=[&](){logic.step(a);return w.blocks.at(key(meter)).second>>4u;};
  auto settle=[&](){step();step();return step();};
  check(settle()==0,"empty frame emits zero",total,passed);
  for(level=1;level<=8;++level){
   const std::vector<int> got{step(),step(),step()};
   check(got==std::vector<int>{level-1,level-1,level},"frame rotation level arrives after two ticks",total,passed);
  }
  level=8;
  w.loaded_chunks.erase(ck(far));calls=0;
  check(settle()==0&&calls==0,"frame beyond unloaded seam is not queried",total,passed);
  w.loaded_chunks.insert(ck(far));
  check(settle()==8,"reloaded frame restores rotation level",total,passed);
  correct_side=false;
  check(settle()==0,"wrong-facing frame is ignored",total,passed);
  correct_side=true;w.set(far,B::Stone);calls=0;
  check(settle()==0&&calls==0,"frame is ignored if its air cell becomes occupied",total,passed);
  w.set(far,B::Air);
  const auto p=rear+glm::ivec3(1,0,0);
  w.set(p,B::Repeater_On,Block_Meta::facing_west);w.set(p+glm::ivec3(1,0,0),B::Lever_On);
  calls=0;
  check(settle()==15&&calls==0,"rear strength 15 takes priority over a frame",total,passed);
 }
 {
  using B=Block_Types;
  // Stable asset ID also permits compiling this test against the prior build.
  const auto cell=static_cast<B>(965);
  const glm::ivec3 origin{8,5,8},dirs[6]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  for(const auto d:dirs){w.set(origin+d,B::Copper_Lamp);logic.track(origin+d);}
  auto a=w.access();
  w.set(origin,cell);logic.notify_block_changed(origin,cell,0);
  for(int i=0;i<4;++i)logic.step(a);
  for(const auto d:dirs)
   check(w.blocks[key(origin+d)].first==B::Copper_Lamp_On,"constant source powers one of six faces",total,passed);
  check(logic.tracked_count()==6,"static source is not a scheduled node",total,passed);
  w.set(origin,static_cast<B>(259));logic.notify_block_changed(origin,static_cast<B>(259),0);
  for(int i=0;i<5;++i)logic.step(a);
  for(const auto d:dirs)
   check(w.blocks[key(origin+d)].first==B::Copper_Lamp,"decorative copper block stays inert",total,passed);
 }
 {
  using B=Block_Types;
  const auto cell=static_cast<B>(965);
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;
  const glm::ivec3 src{31,5,8},q{32,5,8},r{33,5,8},other{36,5,8};
  auto a=w.access();
  for(auto p:{q,r,other}){
   w.set(p+glm::ivec3(0,-1,0),B::Stone);
   w.set(p,B::Copper_Wire);logic.track(p);
  }
  w.set(src,cell);w.set({34,5,8},cell);w.set({35,5,8},B::Stone);
  auto level=[&](glm::ivec3 p){return logic.wire_signal(p).value_or(0);};
  logic.step(a);
  check(level(q)==15&&level(r)==15,"sources seed wire at full strength across chunk seam",total,passed);
  check(level(other)==0,"cell does not transmit through one solid block in Java 26.4",total,passed);
  w.set({34,5,8},B::Repeater_On,Block_Meta::facing_east);
  logic.track({34,5,8});logic.step(a);
  check(level(other)==15,"proper strong directional repeater still powers through solid block",total,passed);
  w.set({34,5,8},B::Air);logic.notify_block_changed({34,5,8},B::Air,0);
  logic.step(a);
  check(level(q)==15&&level(r)==14&&level(other)==0,"removed source clears its branch; remaining wire attenuates",total,passed);
  w.loaded_chunks.erase(ck(src));logic.step(a);
  check(level(q)==0&&level(r)==0,"unloaded source does not power a loaded wire",total,passed);
  w.loaded_chunks.insert(ck(src));logic.step(a);
  check(level(q)==15&&level(r)==14,"reloaded static source powers without re-registration",total,passed);
 }
 {
  using B=Block_Types;
  const auto cell=static_cast<B>(965);
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  const glm::ivec3 meter{10,5,10},rep{13,5,10};
  w.set(meter,B::Copper_Meter,Block_Meta::facing_south);
  w.set(meter+glm::ivec3(0,0,-1),B::Chest);
  w.set(meter+glm::ivec3(1,0,0),cell);
  w.set(rep,B::Repeater,Block_Meta::facing_south);
  w.set(rep+glm::ivec3(0,0,-1),B::Lever_On);
  w.set(rep+glm::ivec3(1,0,0),cell);
  logic.track(meter);logic.track(rep);
  auto a=w.access();
  a.container_signal=[&](glm::ivec3 p)->std::optional<int>{
   return p==meter+glm::ivec3(0,0,-1)?std::optional<int>{9}:std::nullopt;
  };
  for(int i=0;i<4;++i)logic.step(a);
  check((w.blocks[key(meter)].second>>4u)==0,"constant source blocks compare mode from the side",total,passed);
  check(w.blocks[key(rep)].first==B::Repeater_On,"constant source cannot lock repeater from the side",total,passed);
  w.set(meter+glm::ivec3(1,0,0),static_cast<B>(259));
  logic.step(a);logic.step(a);logic.step(a);
  check((w.blocks[key(meter)].second>>4u)==9,"removing side power reopens comparator",total,passed);
 }
 {
  using B=Block_Types;
  const glm::ivec3 src{31,5,8},lamp{32,5,8};
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;logic.track(lamp);
  w.set(lamp,B::Copper_Lamp);w.set(src,B::Lever_On);
  auto a=w.access();
  auto source=[&](bool on){
   const auto t=on?B::Lever_On:B::Lever;
   w.set(src,t);logic.notify_block_changed(src,t,0);
  };
  auto step=[&](){logic.step(a);return w.blocks[key(lamp)].first==B::Copper_Lamp_On;};
  check(step(),"lamp turns on in the first powered step",total,passed);
  source(false);
  const std::vector<int> actual{step(),step(),step(),step(),step()};
  check(actual==std::vector<int>{1,1,1,1,0},"lamp turns off four game ticks after losing power",total,passed);
  source(true);step();source(false);const bool armed=step();step();
  std::ostringstream saved;logic.save(saved);
  check(armed&&saved.str().starts_with("OC_COPPER 20 "),"pending lamp uses an extended power snapshot",total,passed);
  Logic_Manager restored;std::istringstream snapshot(saved.str());
  World replay=w;auto b=replay.access();
  check(restored.load(snapshot),"load lamp off deadline",total,passed);
  replay.loaded_chunks.erase(ck(lamp));
  for(int i=0;i<7;++i)restored.step(b);
  replay.loaded_chunks.insert(ck(lamp));
  auto sample=[&](){restored.step(b);return replay.blocks[key(lamp)].first==B::Copper_Lamp_On;};
  const std::vector<int> resumed{sample(),sample(),sample()};
  check(resumed==std::vector<int>{1,1,0},"delayed lamp timer resumes after unload and save",total,passed);

  source(true);
  for(int i=0;i<5;++i)step();
  source(false);const bool a0=step();const bool a1=step();
  source(true);const bool a2=step();const bool a3=step();const bool a4=step();
  check(a0&&a1&&a2&&a3&&a4,"power returning before deadline prevents a flicker",total,passed);
  source(false);const bool t0=step();source(true);const bool t1=step();
  source(false);const bool t2=step(),t3=step(),t4=step();
  check(t0&&t1&&t2&&t3&&!t4,"late power loss uses the existing deadline",total,passed);
 }
 {
  using B=Block_Types;
  const auto detector=static_cast<B>(966),active=static_cast<B>(967);
  const glm::ivec3 rail{31,6,8},wire{32,6,8},lamp{30,6,8},meter{31,6,9};
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;
  w.set(rail,detector,1);w.set(wire,B::Copper_Wire);w.set(lamp,B::Copper_Lamp);
  w.set(meter,B::Copper_Meter,Block_Meta::facing_south);
  for(auto p:{rail,wire,lamp,meter}){w.set(p+glm::ivec3(0,-1,0),B::Stone);logic.track(p);}
  std::optional<int> cargo;
  auto a=w.access();
  const auto install=[](auto& access,auto callback){
   if constexpr(requires{access.detector_cart_signal=callback;})access.detector_cart_signal=callback;
  };
  install(a,[&](glm::ivec3 p){return p==rail?cargo:std::nullopt;});
  auto level=[&](){return logic.wire_signal(wire).value_or(0);};
  auto compare=[&](){return w.blocks[key(meter)].second>>4u;};
  logic.step(a);
  check(level()==0&&compare()==0,"empty detector has no output",total,passed);
  cargo=0;logic.step(a);
  check(w.blocks[key(rail)]==std::pair<B,uint8_t>{active,1}&&level()==15&&
        w.blocks[key(lamp)].first==B::Copper_Lamp_On,
        "occupied detector activates before wire pass and retains orientation",total,passed);
  logic.step(a);logic.step(a);
  check(compare()==0,"empty cart activates rail without analog cargo signal",total,passed);
  cargo=7;
  logic.step(a);logic.step(a);logic.step(a);
  check(compare()==0,"inventory changes do not bypass the detector's next sample",total,passed);
  for(int i=0;i<18;++i)logic.step(a);
  check(compare()==7&&w.blocks[key(rail)].second==0x71,
        "cargo sample updates the analog output without losing the rail axis",total,passed);
  cargo.reset();
  for(int i=0;i<5;++i)logic.step(a);
  check(compare()==7&&level()==15,"digital and sampled cargo stay latched while awaiting recheck",total,passed);
  std::ostringstream saved;logic.save(saved);
  check(saved.str().find("\nY 31 6 8 12\n")!=std::string::npos,
        "detector countdown is saved alongside lamp input state",total,passed);
  std::istringstream data(saved.str());
  Logic_Manager restored;check(restored.load(data),"detector expiry reloads",total,passed);
  w.loaded_chunks.erase(ck(rail));
  for(int i=0;i<32;++i)restored.step(a);
  check(restored.wire_signal(wire).value_or(0)==0,"unloaded detector cannot power resident wire",total,passed);
  w.loaded_chunks.insert(ck(rail));
  for(int i=0;i<11;++i)restored.step(a);
  check(w.blocks[key(rail)].first==active,"detector countdown paused while unloaded",total,passed);
  restored.step(a);
  check(w.blocks[key(rail)].first==detector&&restored.wire_signal(wire).value_or(0)==0,
        "vacant contact clears on the scheduled recheck",total,passed);
  restored.step(a);restored.step(a);
  check(compare()==0,"vacancy propagates to the comparator after its ordinary delay",total,passed);
 }
 {
  using B=Block_Types;
  for(bool through:{false,true}){
   World w;w.loaded_chunks={{0,0,0}};
   Logic_Manager logic;
   const glm::ivec3 rail{8,10,8},meter=rail+glm::ivec3(through?2:1,0,0);
   w.set(rail,B::Detector_Rail,1);w.set(meter,B::Copper_Meter,Block_Meta::facing_east);
   w.set(rail-glm::ivec3(0,1,0),B::Stone);w.set(meter-glm::ivec3(0,1,0),B::Stone);
   if(through)w.set(rail+glm::ivec3(1,0,0),B::Stone);
   for(auto p:{rail,meter})logic.track(p);
   int cargo=0;
   auto a=w.access();
   a.detector_cart_signal=[&](glm::ivec3 p)->std::optional<int>{return p==rail?std::optional(cargo):std::nullopt;};
   // This phase aligns the detector's 20-tick check with Java's fixture t2, t22, t42.
   for(int i=0;i<18;++i)logic.step(a);
   bool exact=true;
   for(int t=0;t<48;++t){
    if(t==4)cargo=1;
    if(t==26)cargo=0;
    logic.step(a);
    if(t==30){
        std::stringstream save;logic.save(save);Logic_Manager restored;
        if(!restored.load(save))exact=false;else logic=std::move(restored);
    }
    const auto out=w.blocks[key(meter)].second>>4u;
    std::cout<<"DETCARGO "<<through<<' '<<t<<' '<<cargo<<' '<<(w.blocks[key(rail)].first==B::Detector_Rail_On)<<' '<<out<<'\n';
    exact=exact&&out==(t>=24&&t<44);
   }
   check(exact,through?"Java detector cargo clock through conductor":"Java detector cargo clock direct",total,passed);
  }
 }
 {
  using B=Block_Types;
  const auto rail=static_cast<B>(968),on=static_cast<B>(969);
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;
  constexpr int y=6,z=8;
  for(int x=31;x<=42;++x){
   w.set({x,y,z},rail,1);w.set({x,y-1,z},B::Stone);logic.track({x,y,z});
  }
  const glm::ivec3 side{34,y,z+1};
  w.set(side,rail,0);w.set(side+glm::ivec3(0,-1,0),B::Stone);logic.track(side);
  w.set({30,y,z},static_cast<B>(965));
  auto a=w.access();
  auto active=[&](int x){return w.blocks[key({x,y,z})].first==on;};
  logic.step(a);
  bool boundary=true;
  for(int x=31;x<=42;++x)boundary&=active(x)==(x<=39);
  check(boundary,"powered rail reaches eight neighbors, including a chunk seam",total,passed);
  check(w.blocks[key(side)].first==rail,"powered rail never turns a perpendicular corner",total,passed);
  w.set({36,y,z},B::Mine_Rail);logic.notify_block_changed({36,y,z},B::Mine_Rail,0);
  logic.step(a);
  check(active(35)&&!active(37),"normal rail breaks electrical propagation",total,passed);
  w.loaded_chunks.erase({0,0,0});logic.step(a);
  check(!active(32)&&!active(35),"remote power is not read from an unloaded origin",total,passed);
  w.loaded_chunks.insert({0,0,0});logic.step(a);
  check(active(32)&&active(35)&&!active(37),"resident track restores only connected power",total,passed);
 }
 {
  using B=Block_Types;
  const auto rail=static_cast<B>(968),on=static_cast<B>(969),battery=static_cast<B>(965);
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  w.set({8,5,8},rail,1);w.set({9,6,8},rail,1);w.set({10,6,8},rail,1);
  for(auto p:{glm::ivec3(8,5,8),glm::ivec3(9,6,8),glm::ivec3(10,6,8)}){
   w.set(p+glm::ivec3(0,-1,0),B::Stone);logic.track(p);
  }
  w.set({7,5,8},battery);
  auto a=w.access();logic.step(a);
  check(w.blocks[key({9,6,8})].first==on&&w.blocks[key({10,6,8})].first==on,
        "aligned powered rails conduct up a clear slope",total,passed);
  w.set({8,6,8},B::Stone);
  // Move the source to the far end: the blocking stone must not be powered
  // by the source via the directly adjacent bottom rail.
  w.set({7,5,8},B::Air);w.set({11,6,8},battery);logic.step(a);
  check(w.blocks[key({8,5,8})].first==rail&&w.blocks[key({9,6,8})].first==on,
        "solid overhang splits a diagonal power line",total,passed);
 }
 {
  using B=Block_Types;
  constexpr auto cell=static_cast<B>(965);
  const std::array<B,4> cargo{B::Mine_Rail,B::Detector_Rail,B::Powered_Rail,B::Torch};
  for(const auto block:cargo)for(bool destination_floor:{false,true}){
   World w;w.loaded_chunks={{0,0,0}};
   Logic_Manager logic;
   const glm::ivec3 base{8,5,8},front{9,5,8},dst{10,5,8};
   w.set(base,B::Piston,1);w.set(front,block,1);w.set({9,4,8},B::Stone);
   if(destination_floor)w.set({10,4,8},B::Stone);
   logic.track(base);
   if(Logic_Manager::is_node(block))logic.track(front);
   auto a=w.access();
   std::vector<Logic_Manager::Block_Edit> drops;
   a.piston_drop=[&](const auto& e){drops.push_back(e);};
   const glm::ivec3 source{7,5,8};
   w.set(source,cell);logic.notify_block_changed(source,cell,0);
   for(int i=0;i<6;++i)logic.step(a);
   const bool remains=destination_floor&&block!=B::Torch;
   check(w.blocks[key(front)].first==B::Piston_Head&&
         w.blocks[key(dst)].first==(remains?block:B::Air),
         "piston pushes rails with support and breaks torch",total,passed);
   check(remains?drops.empty():
         drops.size()==1&&drops[0].type==block&&drops[0].pos==(block==B::Torch?front:dst),
         "supported rail keeps metadata; unsupported or fragile block drops exactly once",total,passed);
   if(remains)check(w.blocks[key(dst)].second==1,"moved rail preserves axis metadata",total,passed);
  }
 }
 {
  using B=Block_Types;
  for(bool hold_at_deadline:{false,true}){
   World w;w.loaded_chunks={{0,0,0}};
   Logic_Manager logic;
   const glm::ivec3 torch{8,6,8},lever{7,5,8};
   w.set({8,5,8},B::Stone);
   w.set(torch,B::Signal_Clamp,3);logic.track(torch);
   w.set(lever,B::Lever,0);logic.track(lever);
   auto a=w.access();logic.step(a);
   std::vector<int> falling;
   bool prior=true;
   bool on_at_release=false,after_reload=false,on_before_release=false,loaded=false;
   std::unique_ptr<Logic_Manager> replay;
   for(int t=0;t<=211;++t){
    const auto set=[&](B b,Logic_Manager& manager){
     w.set(lever,b,0);manager.notify_block_changed(lever,b,0);
    };
    auto& manager=replay?*replay:logic;
    if(t<48&&t%6==0)set(B::Lever_On,manager);
    if(t<48&&t%6==3)set(B::Lever,manager);
    if(hold_at_deadline&&t==203)set(B::Lever_On,manager);
    if(hold_at_deadline&&t==207)set(B::Lever,manager);
    manager.step(a);
    const bool on=w.blocks[key(torch)].first==B::Signal_Clamp;
    if(!on&&prior)falling.push_back(t);
    prior=on;
    if(t==202){
     std::stringstream state;manager.save(state);
     replay=std::make_unique<Logic_Manager>();
     loaded=replay->load(state);
    }
    if(t==203)on_before_release=on;
    if(t==204)on_at_release=on;
    if(t==209)after_reload=on;
   }
   check(falling==std::vector<int>{2,8,14,20,26,32,38,44},"torch burns out on eighth rapid falling edge",total,passed);
   check(loaded&&!on_before_release,"burnout deadline survives precise save and reload",total,passed);
   check(on_at_release!=hold_at_deadline,"torch reevaluates at exactly 160 ticks, including restored supply",total,passed);
   check(after_reload,"torch not permanently stuck off after restored power drops",total,passed);
  }
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  const glm::ivec3 wire{8,6,8},east{9,6,8},north{8,6,7};
  w.set({8,5,8},static_cast<B>(965));w.set(wire,B::Copper_Wire);w.set(east,B::Copper_Lamp);
  logic.track(wire);logic.track(east);
  auto a=w.access();
  logic.step(a);
  check(w.blocks[key(east)].first==B::Copper_Lamp_On&&logic.wire_signal(wire)==15,
        "isolated cross powers the side while preserving strength",total,passed);
  check(logic.interact(a,wire)&&(w.blocks[key(wire)].second&0x40u),
        "right click toggles isolated floor wire to dot",total,passed);
  for(int n=0;n<6;++n)logic.step(a);
  check(w.blocks[key(east)].first==B::Copper_Lamp&&logic.wire_signal(wire)==15,
        "dot remains powered but no longer feeds side receiver",total,passed);
  w.set(north,B::Copper_Wire);logic.track(north);logic.step(a);
  check(logic.wire_signal(north)==14&&!logic.interact(a,wire)&&(w.blocks[key(wire)].second&0x40u),
        "real junction overrides dot and cannot be changed accidentally",total,passed);
  w.set(north,B::Air);
  check(logic.interact(a,wire)&&!(w.blocks[key(wire)].second&0x40u),"isolated dot restores cross",total,passed);
  logic.step(a);
  check(w.blocks[key(east)].first==B::Copper_Lamp_On,"restored cross powers east again",total,passed);
  const glm::ivec3 seam{31,6,8};w.set(seam,B::Copper_Wire);
  check(!logic.interact(a,seam),"unloaded neighbor cannot be mistaken for isolated cross",total,passed);
  w.set(wire,B::Copper_Wire,1);
  check(!logic.interact(a,wire),"wall wire retains its original mount independently",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  const std::array<B,5> plates{static_cast<B>(405),static_cast<B>(301),
   static_cast<B>(432),static_cast<B>(428),static_cast<B>(436)};
  for(unsigned i=0;i<plates.size();++i){
   const glm::ivec3 p{4+int(i)*4,5,5};
   w.set(p,plates[i]);w.set(p+glm::ivec3(0,-1,0),B::Stone);logic.track(p);
  }
  const glm::ivec3 gold_wire{13,5,5},wood_lamp{9,5,5};
  w.set(gold_wire,B::Copper_Wire);w.set({13,4,5},B::Stone);logic.track(gold_wire);
  w.set(wood_lamp,B::Copper_Lamp);logic.track(wood_lamp);
  auto a=w.access();
  unsigned living=0,all=3,batches=0,asked=0;
  a.pressure_signals=[&](std::span<const Pressure_Plate::Probe> probes,std::span<uint8_t> values){
   ++batches;asked+=unsigned(probes.size());
   for(size_t i=0;i<probes.size();++i)values[i]=Pressure_Plate::level(probes[i].kind,living,all);
  };
  auto values=[&](){
   std::array<int,5> levels{};
   for(int i=0;i<5;++i){
    const auto meta=w.blocks[key({4+i*4,5,5})].second;
    levels[i]=Pressure_Plate::stored(meta);
   }
   return levels;
  };
  logic.step(a);
  check(values()==std::array<int,5>{0,15,3,1,15},
        "stone ignores items; wood and copper binary, weights count entities",total,passed);
  check(batches==1&&asked==5&&logic.wire_signal(gold_wire)==3,
        "sensor requests are batched before analog wire solve",total,passed);
  check(w.blocks[key(wood_lamp)].first==B::Copper_Lamp_On&&
        (w.blocks[key({8,5,5})].second&4u)!=0,
        "pressure powers adjacent load and depresses visible plate",total,passed);
  all=11;
  for(int i=0;i<9;++i)logic.step(a);
  check(values()==std::array<int,5>{0,15,3,1,15}&&asked==14,
        "powered plates are not polled before deadline",total,passed);
  logic.step(a);
  check(values()==std::array<int,5>{0,15,11,2,15},
        "gold and iron resample and iron steps at eleven bodies",total,passed);
  living=1;all=1;logic.step(a);
  check(values()[0]==15,"stone responds to a living body without weight delay",total,passed);
  living=0;all=0;
  for(int i=0;i<9;++i)logic.step(a);
  check(values()==std::array<int,5>{15,0,0,0,0},
        "active plates release at their own interval",total,passed);
  std::stringstream snap;logic.save(snap);
  Logic_Manager restored;
  const bool loaded=restored.load(snap);
  check(loaded&&snap.str().find("\nY 4 5 5 11\n")!=std::string::npos,
        "active pressure deadline survives alongside lamp input state",total,passed);
  for(int i=0;i<11;++i)restored.step(a);
  check(values()==std::array<int,5>{0,0,0,0,0},
        "restored stone plate releases when its deadline arrives",total,passed);
  std::vector<K> touched;
  Pressure_Plate::contacts({-.12f,5.f,.5f},.32f,[&](auto p){touched.push_back(key(p));});
  check(touched==std::vector<K>{{-1,5,0},{0,5,0}},
        "plate footprint covers touched cells across negative seam",total,passed);
  touched.clear();Pressure_Plate::contacts({.5f,5.45f,.5f},.35f,[&](auto p){touched.push_back(key(p));});
  check(touched.empty(),"body above plate trigger volume is not counted",total,passed);
 }
 {
  using B=Block_Types;
  constexpr auto cell=static_cast<B>(965);
  const glm::ivec3 main{7,6,4},side{7,6,3},control{7,6,11},wrong{7,6,10},observer{7,6,5};
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  for(auto p:{main,control,wrong}){w.set(p,B::Repeater,Block_Meta::facing_east);logic.track(p);}
  w.set(side,B::Repeater,Block_Meta::facing_south);logic.track(side);
  w.set(observer,B::Observer,0);logic.track(observer);
  auto a=w.access();
  for(int i=0;i<4;++i)logic.step(a);
  const auto set=[&](glm::ivec3 p,B t){w.set(p,t);logic.notify_block_changed(p,t,0);};
  std::vector<bool> locked,main_on,otherwise,seen;
  for(int t=0;t<18;++t){
   if(t==0){set({7,6,2},cell);set({6,6,10},cell);}
   if(t==4){set({6,6,4},cell);set({6,6,11},cell);}
   if(t==8)set({7,6,2},B::Air);
   logic.step(a);
   locked.push_back((w.blocks[key(main)].second&64u)!=0u);
   main_on.push_back(w.blocks[key(main)].first==B::Repeater_On);
   otherwise.push_back(w.blocks[key(control)].first==B::Repeater_On);
   seen.push_back((w.blocks[key(observer)].second&Block_Meta::active_bit)!=0u);
  }
  bool correct_lock=true,correct_main=true,correct_wrong=true,correct_seen=true;
  for(int t=0;t<18;++t){
   correct_lock&=locked[t]==(t>=2&&t<10);
   correct_main&=main_on[t]==(t>=12);
   correct_wrong&=otherwise[t]==(t>=6);
   correct_seen&=seen[t]==((t>=4&&t<6)||(t>=12&&t<14));
  }
  check(correct_lock,"side lock is present in actual repeater block metadata",total,passed);
  check(correct_main&&correct_wrong,"locked repeater releases after delay and wrong-facing side cannot lock",total,passed);
  check(correct_seen,"observer sees both lock transitions with Java 26.4 pulse timing",total,passed);
 }
 {
  using B=Block_Types;
  constexpr auto cell=static_cast<B>(965);
  const auto contest=[&](glm::ivec3 origin,glm::ivec3 axis,glm::ivec3 branch,
                         uint8_t first_facing,uint8_t last_facing){
   World w;
   Logic_Manager logic;
   w.loaded_chunks={{-1,0,-1},{-1,0,0},{0,0,-1},{0,0,0}};
   const auto put=[&](glm::ivec3 p,B t,uint8_t m=0){
    w.set(p,t,m);
    if(t==B::Copper_Wire||t==B::Piston)logic.track(p);
   };
   const glm::ivec3 up{0,1,0};
   for(auto p:{origin-axis,origin,origin+axis}){
    put(p,B::Stone);put(p+up,B::Copper_Wire);
   }
   const auto first=origin+branch-axis,last=origin+branch+axis;
   put(first,B::Piston,first_facing);put(last,B::Piston,last_facing);
   put(first+up,B::Copper_Wire);put(last+up,B::Copper_Wire);
   auto a=w.access();
   for(int i=0;i<5;++i)logic.step(a);
   const auto input=origin-branch+up;
   put(input,cell);logic.notify_block_changed(input,cell,0);
   bool matched=true;
   for(int i=0;i<8;++i){
    logic.step(a);
    if(i>=3)matched&=(w.blocks[key(first)].second&Block_Meta::active_bit)!=0u&&
                    (w.blocks[key(last)].second&Block_Meta::active_bit)==0u;
   }
   return matched;
  };
  check(contest({5,7,11},{1,0,0},{0,0,1},1,3),
        "shared rising dust powers west piston first under equal east/west branches",total,passed);
  check(contest({10,18,9},{0,0,1},{1,0,0},2,0),
        "shared rising dust powers north piston first under equal north/south branches",total,passed);
  check(contest({0,7,-1},{1,0,0},{0,0,1},1,3)&&
        contest({-1,18,0},{0,0,1},{1,0,0},2,0),
        "translated piston contests across negative chunk seams retain branch order",total,passed);
 }
 {
  using B=Block_Types;
  constexpr auto cell=static_cast<B>(965);
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager live,restored;
  auto a=w.access();
  const auto set=[&](glm::ivec3 p,B t,uint8_t m=0){
   w.set(p,t,m);
   if(Logic_Manager::is_node(t))live.track(p);
   live.notify_block_changed(p,t,m);
  };
  for(int z:{1,6}){set({4,10,z},B::Piston,1);set({5,10,z},B::Observer,1);}
  for(int i=0;i<5;++i)live.step(a);
  bool quiet=true,active=true,save_resume=true;
  for(int t=0;t<19;++t){
   if(t==0)set({6,10,6},B::Stone);
   if(t==2){set({3,10,1},cell);set({3,10,6},cell);}
   if(t==12){set({7,10,1},B::Stone);set({7,10,6},B::Air);}
   live.step(a);
   if(t==2){
    std::stringstream saved;live.save(saved);
    save_resume=live.is_moving_piston_block({6,10,6})&&restored.load(saved);
    if(save_resume)live=std::move(restored);
   }
   const auto on=[&](int z){
    const glm::ivec3 pos{6,10,z};
    const auto [type,meta]=w.blocks[key(pos)];
    return type==B::Observer&&!live.is_moving_piston_block(pos)&&(meta&Block_Meta::active_bit);
   };
   if(t>=4){
    const bool later=t>=14&&t<16;
    quiet&=on(1)==((t>=6&&t<8)||later);
    active&=on(6)==later;
   }
  }
  check(quiet,"unpowered moved observer pulses at landing and responds to later changes",total,passed);
  check(active,"powered moved observer drops old signal and responds only to a later change",total,passed);
  check(save_resume&&quiet&&active,"in-flight observer source metadata survives save and reload",total,passed);
 }
 {
  using B=Block_Types;
  constexpr auto cell=static_cast<B>(965);
  const glm::ivec3 dropper{6,10,6},supply{6,10,7};
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  w.set(dropper,B::Copper_Dropper);logic.track(dropper);
  auto a=w.access();
  int tick=-1;
  std::vector<int> fires;
  a.fire_actuator=[&](glm::ivec3 p,B type,uint8_t){
   if(p==dropper&&type==B::Copper_Dropper)fires.push_back(tick);
   return true;
  };
  logic.step(a);
  bool latch=true;
  for(tick=0;tick<16;++tick){
   if(tick==0||tick==1||tick==7){
    const auto source=tick==1?B::Air:cell;
    w.set(supply,source);logic.notify_block_changed(supply,source,0);
   }
   logic.step(a);
   latch&=((w.blocks[key(dropper)].second&8u)!=0u)==(tick==0||tick>=7);
  }
  check(fires==std::vector<int>{4,11}&&latch,
        "dropper retains four-tick one-shot after power leaves and never repeats on held power",total,passed);
 }
 {
  // GameTest Java 26.4, после очередной выборки света датчиком.
  struct Sample {int tick,normal,inverse;};
  constexpr Sample clear[]={
   {0,7,0},{1000,10,0},{2000,12,0},{3000,13,0},{4000,14,0},{5000,15,0},
   {6000,15,0},{7000,15,0},{8000,14,0},{9000,13,0},{10000,12,0},{11000,10,0},
   {11500,8,0},{12000,7,0},{12500,4,3},{13000,2,6},{13500,1,9},{14000,0,11},
   {15000,0,11},{16000,0,11},{18000,0,11},{20000,0,11},{22000,0,11},{22500,1,9},
   {23000,2,6},{23500,4,3},{23999,7,0}
  };
  constexpr Sample rain[]={
   {6000,12,3},{12000,6,3},{13000,2,8},{18000,0,11},{0,6,3}
  };
  const auto matches=[](auto const& rows,bool wet){
   return std::all_of(std::begin(rows),std::end(rows),[&](const auto& row){
    const auto c=Copper_Automation::daylight_curve(row.tick/24000.,wet);
    return c.signal(15,false)==row.normal&&c.signal(15,true)==row.inverse;
   });
  };
  check(matches(clear,false),"daylight follows 54 sampled Java clear-sky signal values",total,passed);
  check(matches(rain,true),"daylight follows 10 sampled Java rain signal values",total,passed);
  const auto roof=Copper_Automation::daylight_curve(.25,false);
  check(roof.signal(0,false)==0&&roof.signal(0,true)==15,
        "covered daylight solver respects raw skylight zero",total,passed);
 }
 {
  using B=Block_Types; using namespace Copper_Automation;
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  const glm::ivec3 day{10,10,10},lamp{11,10,10},echo{10,10,13},meter{11,10,13};
  w.set(day,B::Copper_Daylight);w.set(lamp,B::Copper_Lamp);
  w.set(echo,B::Echo_Sensor);w.set(meter,B::Copper_Meter,1);
  for(const auto pos:{day,lamp,echo,meter})logic.track(pos);
  auto a=w.access();
  int sky=15,samples=0;bool rain=false;
  a.daylight_signal=[&](glm::ivec3 p,bool inverted_mode){
   if(p==day)++samples;
   return daylight_curve(.25,rain).signal(sky,inverted_mode);
  };
  logic.step(a);
  check(w.blocks[key(day)].second==15&&samples==1,"daylight initializes to full daylight",total,passed);
  w.writes.clear();
  check(logic.interact(a,day)&&w.blocks[key(day)].second==inverted&&samples==2&&
        std::count(w.writes.begin(),w.writes.end(),key(day))==1,
        "manual mode toggle atomically samples new output before another game tick",total,passed);
  for(int i=0;i<8;++i)logic.step(a);
  check(((w.blocks[key(meter)].second>>4)&15u)==11,
        "manual daylight mode toggle emits exactly a block-change vibration",total,passed);
  rain=true;
  check(logic.interact(a,day)&&w.blocks[key(day)].second==12,
        "switching to normal mode immediately sees the current rain",total,passed);
  sky=0;
  check(logic.interact(a,day)&&w.blocks[key(day)].second==(inverted|15u),
        "switching to night mode under cover immediately emits strength 15",total,passed);
  check(logic.interact(a,day)&&w.blocks[key(day)].second==0,
        "switching back to day under cover immediately drops to zero",total,passed);
  for(int i=0;i<60;++i)logic.step(a);
  const auto echo_before=w.blocks[key(echo)].second;
  sky=15;
  for(int i=0;i<42;++i)logic.step(a);
  check(w.blocks[key(day)].second==12&&echo_before==0&&w.blocks[key(echo)].second==0,
        "a periodic daylight power change is silent to nearby echo sensors",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  const glm::ivec3 day{7,10,7};
  w.set(day,B::Copper_Daylight);logic.track(day);auto a=w.access();
  check(logic.interact(a,day)&&w.blocks[key(day)].second==(Copper_Automation::inverted|15u),
        "manual inversion samples darkness even without a periodic sky ticker",total,passed);
  for(int i=0;i<44;++i)logic.step(a);
  check(w.blocks[key(day)].second==(Copper_Automation::inverted|15u)&&
        logic.interact(a,day)&&w.blocks[key(day)].second==0,
        "skyless output persists until next manual switch",total,passed);
 }
 {
  using namespace Rift_Sensor_Sky;
  const glm::ivec3 p{-32,6,-33};
  int reads=0;
  check(sample(p,[&](glm::ivec3){++reads;return Cell::Sky;})==15&&reads==1,
        "rift sensor matches open Java End sky without local search",total,passed);
  check(sample(p,[&](glm::ivec3 q){
         if(q.x!=p.x||q.z!=p.z)return Cell::Sky;
         return q.y>p.y?Cell::Closed:Cell::Shaded;})==14,
        "rift sensor loses one level in shadow across a negative chunk seam",total,passed);
  check(sample(p,[&](glm::ivec3 q){
         const auto d=q-p;
         const int extent=std::max({std::abs(d.x),std::abs(d.y),std::abs(d.z)});
         return extent==2?Cell::Closed:extent>2?Cell::Sky:Cell::Shaded;})==0,
        "sealed rift enclosure blocks nearby sky on all faces",total,passed);
  reads=0;
  check(sample(p,[&](glm::ivec3 q){++reads;return q.x>=p.x+14?Cell::Sky:Cell::Shaded;})==1
        &&reads<=4100,"rift sensor searches only positions with a nonzero possible output",total,passed);
  reads=0;
  check(sample(p,[&](glm::ivec3 q){++reads;return q.x>=p.x+15?Cell::Sky:Cell::Shaded;})==0
        &&reads<=4100,"sky beyond signal range cannot activate a rift sensor",total,passed);
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  const glm::ivec3 dark{8,5,8},seeded{9,5,8};
  constexpr auto inverted=Copper_Automation::inverted;
  w.set(dark,B::Copper_Daylight,inverted);
  w.set(seeded,B::Copper_Daylight,inverted|7u);
  logic.track(dark);logic.track(seeded);
  auto a=w.access(); // no daylight callback in a dimension without sky
  for(int i=0;i<42;++i)logic.step(a);
  check(w.blocks[key(dark)].second==inverted&&w.blocks[key(seeded)].second==(inverted|7u),
        "no-skylight dimensions retain fresh and previously set detector states",total,passed);
 }
 {
  using B=Block_Types;
  Block_Entity chest{};
  chest.type=Block_Entity_Type::Chest;
  chest.slots.resize(3);
  chest.slots[1]={B::Stone,2};
  Item_Stack one{B::Stone,1};
  check(Hopper::insert_one(one,chest,0,3)&&one.is_empty()&&
        chest.slots[0].count==1&&chest.slots[1].count==2,
        "automation prefers an earlier empty chest slot over a later matching stack",total,passed);
  chest.slots[0]={B::Stone,64};chest.slots[1]={B::Stone,2};chest.slots[2]={};
  one={B::Stone,1};
  check(Hopper::insert_one(one,chest,0,3)&&chest.slots[1].count==3&&chest.slots[2].is_empty(),
        "automation skips full slots but merges into the first compatible nonfull slot",total,passed);
  chest.slots[0]={};chest.slots[1]={B::Stone,3};one={B::Stone,1};
  check(Hopper::insert_one(one,chest,1,2)&&chest.slots[0].is_empty()&&chest.slots[1].count==4,
        "restricted furnace-style ranges cannot insert into an earlier excluded slot",total,passed);
  Block_Entity hopper{};hopper.type=Block_Entity_Type::Hopper;hopper.slots.resize(2);
  hopper.slots[1]={B::Stone,2};
  Item_Stack loose{B::Stone,3};
  check(Hopper::insert_stack(loose,hopper)==3&&loose.is_empty()&&hopper.slots[0].count==3&&hopper.slots[1].count==2,
        "ground collection uses earlier empty hopper slots before later matching stacks",total,passed);
  hopper.slots[0]={};hopper.slots[1]={B::Stone,62};hopper.slots[1].custom_name="Named stone";
  loose={B::Stone,70};loose.custom_name="Named stone";
  check(Hopper::insert_stack(loose,hopper)==66&&loose.count==4&&hopper.slots[0].count==64&&
        hopper.slots[1].count==64&&hopper.slots[0].custom_name==loose.custom_name,
        "partial ordered collection preserves the source and named stack metadata",total,passed);
 }
 {
  using B=Block_Types;
  using namespace Block_Entity_Slots;
  auto oven=Block_Entity::make(Block_Entity_Type::Furnace);
  auto funnel=Block_Entity::make(Block_Entity_Type::Hopper);
  const auto fuel=[](B t){return t==B::Coal;};
  Item_Stack sword{static_cast<B>(90),1};
  check(Hopper::insert_furnace(sword,oven,true,fuel)&&sword.is_empty()&&
        oven.slots[furnace_input].type==static_cast<B>(90),
        "top furnace input accepts non-smeltable items like Java",total,passed);
  sword={static_cast<B>(90),1};
  check(!Hopper::insert_furnace(sword,oven,false,fuel)&&sword.count==1,
        "furnace side does not accept nonfuel except empty bucket",total,passed);
  Item_Stack bucket{B::Iron_Bucket,2};
  check(Hopper::insert_furnace(bucket,oven,false,fuel)&&
        !Hopper::insert_furnace(bucket,oven,false,fuel)&&bucket.count==1,
        "furnace side accepts only one empty bucket",total,passed);
  oven.slots[furnace_output]={B::Stone,1};
  check(Hopper::pull(oven,funnel)&&funnel.slots[0].type==B::Stone&&
        oven.slots[furnace_fuel].type==B::Iron_Bucket&&
        Hopper::pull(oven,funnel)&&funnel.slots[1].type==B::Iron_Bucket,
        "furnace extraction prioritizes output and then returns empty buckets",total,passed);
  oven.slots[furnace_fuel]={B::Water_Bucket,1};
  check(Hopper::pull(oven,funnel)&&funnel.slots[2].type==B::Water_Bucket,
        "bottom furnace side can return a filled water bucket",total,passed);
  oven.slots[furnace_fuel]={B::Lava_Bucket,1};
  check(!Hopper::pull(oven,funnel)&&oven.slots[furnace_fuel].count==1&&
        oven.slots[furnace_input].type==static_cast<B>(90),
        "bottom furnace side cannot steal lava or input",total,passed);
 }
 {
  using B=Block_Types;
  constexpr auto oak=static_cast<B>(302);
  const glm::ivec3 wood{4,8,7},stone{8,8,7};
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  w.set(wood,oak,3);w.set(stone,B::Button,3);
  w.set({4,7,7},B::Stone);w.set({8,7,7},B::Stone);
  auto a=w.access();bool arrow_present=true;
  int calls=0;
  a.button_has_arrow=[&](glm::ivec3 p){++calls;return arrow_present&&p==wood;};
  check(logic.interact(a,wood)&&logic.interact(a,stone),"ordinary button sources still activate",total,passed);
  bool held=true,stone_early=false;
  for(int i=1;i<=60;++i){
   if(i==40)arrow_present=false;
   logic.step(a);
   const bool on=(w.blocks[key(wood)].second&Block_Meta::active_bit)!=0u;
   held&=on==(i<60);
   stone_early|=(w.blocks[key(stone)].first==B::Button_Pressed)!=(i<20);
  }
  check(held&&calls==2,"wooden button holds and releases on Java-style 30 tick rechecks",total,passed);
  check(!stone_early,"stone button uses usual duration without sampling projectiles",total,passed);
 }
 {
  using B=Block_Types;
  constexpr auto cell=static_cast<B>(965);
  const glm::ivec3 tone{4,8,7},switch_pos{4,8,6},above{4,9,7};
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  w.set(tone,B::Copper_Resonator,24);
  logic.track(tone);auto a=w.access();std::vector<unsigned> notes;
  a.play_resonator=[&](glm::ivec3 p,unsigned pitch){if(p==tone)notes.push_back(pitch);};
  const auto set=[&](glm::ivec3 p,B t){w.set(p,t);logic.notify_block_changed(p,t,0);};
  check(logic.interact(a,tone)&&notes==std::vector<unsigned>{0},
        "tuning advances across 25 pitches and wraps to zero",total,passed);
  set(switch_pos,cell);
  for(int i=0;i<5;++i)logic.step(a);
  check(notes==std::vector<unsigned>{0,0}&&(w.blocks[key(tone)].second&Copper_Resonator::latched),
        "resonator plays once on a rising edge and not during held power",total,passed);
  check(logic.interact(a,tone)&&notes==std::vector<unsigned>{0,0,1}&&
        w.blocks[key(tone)].second==(Copper_Resonator::latched|1u),
        "changing pitch does not lose the stored edge latch",total,passed);
  set(switch_pos,B::Air);logic.step(a);
  set(above,B::Stone);set(switch_pos,cell);logic.step(a);
  check(notes.size()==3&&(w.blocks[key(tone)].second&Copper_Resonator::latched),
        "covered resonator tracks its edge without producing sound",total,passed);
  set(above,B::Air);logic.step(a);
  check(notes.size()==3,"opening resonator cover does not replay a held input",total,passed);
  set(switch_pos,B::Air);logic.step(a);set(switch_pos,cell);logic.step(a);
  check(notes==std::vector<unsigned>{0,0,1,1},"next unblocked rising edge plays tuned note",total,passed);
 }
 {
  using B=Block_Types;
  constexpr auto cell=static_cast<B>(965);
  const glm::ivec3 hopper{11,10,5},watcher{12,10,5},supply{10,10,5};
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  w.set(hopper,B::Hopper,0);w.set(watcher,B::Observer,3);logic.track(watcher);
  auto a=w.access();
  bool transfer_locked=false;
  a.update_hoppers=[&](const auto& power,const auto&){transfer_locked=power(hopper);};
  for(int i=0;i<5;++i)logic.step(a);
  bool pulses=true,lock=true;
  for(int t=0;t<16;++t){
    if(t==0||t==8){const auto type=t==0?cell:B::Air;w.set(supply,type);logic.notify_block_changed(supply,type,0);}
    logic.step(a);
    const bool active=(w.blocks[key(watcher)].second&Block_Meta::active_bit)!=0u;
    pulses&=active==((t>=2&&t<4)||(t>=10&&t<12));
    lock&=transfer_locked==(t<8);
  }
  check(pulses,"observer emits pulses on hopper lock and unlock",total,passed);
  check(lock&&w.blocks[key(hopper)].second==0,"observer samples exactly the hopper transfer lock without changing its direction",total,passed);
 }
 {
  using B=Block_Types;
  constexpr auto cell=static_cast<B>(965),oak_gate=static_cast<B>(298),
      oak_trap=static_cast<B>(300),iron_trap=static_cast<B>(429);
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  auto a=w.access();
  const std::array g{glm::ivec3{2,10,10},glm::ivec3{6,10,10},glm::ivec3{10,10,10}};
  const std::array type{oak_trap,iron_trap,oak_gate};
  const glm::ivec3 control{14,10,10},watcher{6,10,11};
  for(size_t i=0;i<g.size();++i)w.set(g[i],type[i],(i==0?9u:1u));
  w.set(control,oak_gate,4u);w.set(watcher,B::Observer,0);logic.track(watcher);
  for(int i=0;i<5;++i)logic.step(a);
  bool power=true,opened=true,still_manual=true,orientation=true,observed=true;
  for(int t=0;t<18;++t){
   if(t==0||t==9||t==13)for(const auto p:g){
    const auto q=p+glm::ivec3(0,0,-1);const auto b=t==9?B::Air:cell;
    w.set(q,b);logic.notify_block_changed(q,b,0);
   }
   if(t==5)for(const auto i:{0,2}){
    const auto m=static_cast<uint8_t>(w.blocks[key(g[i])].second&~Copper_Gates::open_bit);
    w.set(g[i],type[i],m);logic.notify_block_changed(g[i],type[i],m);
   }
   logic.step(a);
   const bool on=t<9||t>=13;
   for(size_t i=0;i<g.size();++i){
    const uint8_t m=w.blocks[key(g[i])].second;
    power&=bool(m&Copper_Gates::power_bit)==on;
    opened&=bool(m&Copper_Gates::open_bit)==(on&&(i==1||t<5||t>=13));
    orientation&=(m&11u)==(i==0?9u:1u);
   }
   still_manual&=w.blocks[key(control)].second==4u;
   const bool seen=(w.blocks[key(watcher)].second&Block_Meta::active_bit)!=0u;
   observed&=seen==((t>=2&&t<4)||(t>=11&&t<13)||(t>=15&&t<17));
  }
  check(power&&opened,"trapdoors and gates consume direct copper source edges like Java",total,passed);
  check(still_manual&&orientation,"manual gate control and trapdoor half/facing remain intact",total,passed);
  check(observed,"observer sees power-driven trapdoor open/close transitions without delay",total,passed);
  check(!Copper_Gates::manually_openable(iron_trap)&&
        !Copper_Gates::manually_openable(static_cast<B>(430))&&
        Copper_Gates::manually_openable(oak_gate)&&Copper_Gates::manually_openable(static_cast<B>(437)),
        "manual access is disabled only for iron door and trapdoor",total,passed);
 }
 {
  using B=Block_Types;
  constexpr auto cell=static_cast<B>(965),oak=static_cast<B>(299);
  const glm::ivec3 lo{4,10,10},up{4,11,10},feed{4,11,9};
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  w.set(lo,oak,1);w.set(up,oak,9);
  auto a=w.access();
  bool reject=false;unsigned commits=0;
  a.write_pair=[&](glm::ivec3 p,glm::ivec3 q,B t,uint8_t m,uint8_t n){
   if(reject)return false;
   ++commits;w.set(p,t,m);w.set(q,t,n);return true;
  };
  auto meta=[&](glm::ivec3 p){return w.blocks[key(p)].second;};
  auto set=[&](glm::ivec3 p,B t){w.set(p,t);logic.notify_block_changed(p,t,0);};
  set(feed,cell);logic.step(a);
  check(commits==1&&meta(lo)==21&&meta(up)==29,
        "direct power at upper door atomically opens and latches both halves",total,passed);
  w.set(lo,oak,17);w.set(up,oak,25);logic.notify_block_changed(lo,oak,17);
  for(int t=0;t<4;++t)logic.step(a);
  check(commits==1&&meta(lo)==17&&meta(up)==25,
        "held signal does not undo manual closure of a wooden door",total,passed);
  set(feed,B::Air);reject=true;logic.step(a);
  check(commits==1&&meta(lo)==17&&meta(up)==25,
        "rejected paired door transition leaves both halves and latch untouched",total,passed);
  reject=false;logic.step(a);
  check(commits==2&&meta(lo)==1&&meta(up)==9,
        "atomic fall retries even when the old source has already gone",total,passed);
  set({4,10,9},cell);logic.step(a);
  check(commits==3&&meta(lo)==21&&meta(up)==29,
        "direct power at the lower half also actuates the full door",total,passed);
 }
 {
  using B=Block_Types;
  constexpr auto cell=static_cast<B>(965);
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  for(int x=3;x<=6;++x){
   w.set({x,9,11},B::Stone);
   w.set({x,10,11},x<=4?B::Activator_Rail:x==5?B::Powered_Rail:B::Mine_Rail,1);
   if(x<=5)logic.track({x,10,11});
  }
  auto a=w.access();
  w.set({3,10,12},cell);logic.notify_block_changed({3,10,12},cell,0);
  logic.step(a);
  check(w.blocks[key({3,10,11})].first==B::Activator_Rail_On&&
        w.blocks[key({4,10,11})].first==B::Activator_Rail_On&&
        w.blocks[key({5,10,11})].first==B::Powered_Rail,
        "activator rail conducts within its own family without energizing a powered rail",total,passed);
  w.set({3,10,12},B::Air);logic.notify_block_changed({3,10,12},B::Air,0);logic.step(a);
  check(w.blocks[key({3,10,11})].first==B::Activator_Rail&&
        w.blocks[key({4,10,11})].first==B::Activator_Rail&&
        Logic_Manager::item_of(B::Activator_Rail_On)==B::Activator_Rail,
        "removing supply disables activators and the active variant drops its standard item",total,passed);
 }
 {
  using B=Block_Types;
  using namespace Copper_Tripwire;
  constexpr auto hook=B::Tension_Hook,thread=B::Tension_Thread;
  const glm::ivec3 left{2,10,14},right{8,10,14},contact{5,10,14};
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  w.set(left,hook,1);w.set(right,hook,3);logic.track(left);logic.track(right);
  w.set({1,10,14},B::Stone);w.set({9,10,14},B::Stone);
  for(int x=3;x<8;++x)w.set({x,10,14},thread);
  auto a=w.access();
  bool occupied=false;
  int probe_runs=0;
  a.pressure_signals=[&](auto probes,auto values){
   ++probe_runs;
   for(size_t i=0;i<probes.size();++i)
    if(occupied&&probes[i].cell==contact)values[i]=15;
  };
  const auto meta=[&](auto p){return w.blocks[key(p)].second;};
  logic.step(a);
  check(meta(left)==(1|attached_bit)&&meta(right)==(3|attached_bit)&&meta(contact)==(1|attached_bit),
        "opposing tension hooks attach one continuous horizontal thread",total,passed);
  occupied=true;logic.step(a);
  check((meta(left)&powered_bit)&&(meta(right)&powered_bit)&&probe_runs==2,
        "contact with a single cell powers both hooks in one tick",total,passed);
  occupied=false;
  for(int i=0;i<9;++i)logic.step(a);
  check((meta(left)&powered_bit)!=0&&probe_runs==2,
        "active contact is rechecked only on the scheduled tension deadline",total,passed);
  logic.step(a);
  check(!(meta(left)&powered_bit)&&!(meta(right)&powered_bit)&&probe_runs==3,
        "empty tension path releases both outputs without breaking attachment",total,passed);
  w.set(contact,B::Air);logic.step(a);
  check(meta(left)==1&&meta(right)==3&&!(meta(glm::ivec3{3,10,14})&attached_bit),
        "a missing middle segment detaches both ends and their remaining thread",total,passed);
  const auto near_max=[](glm::ivec3 p)->std::optional<Cell>{
   return p.x==41?Cell{Kind::Hook,3}:Cell{Kind::Line,0};
  };
  const auto too_far=[](glm::ivec3 p)->std::optional<Cell>{
   return p.x==42?Cell{Kind::Hook,3}:Cell{Kind::Line,0};
  };
  const auto dormant=[](glm::ivec3 p)->std::optional<Cell>{
   if(p.x==32)return std::nullopt;
   return Cell{Kind::Line,0};
  };
  check(find({0,10,0},1,near_max).string_cells==40&&find({0,10,0},1,too_far).state==Match::Broken&&
        find({0,10,0},1,dormant).state==Match::Unloaded,
        "tension link is bounded and never treats a missing chunk as a physical break",total,passed);
 }
 {
  using B=Block_Types;
  using namespace Copper_Tripwire;
  const glm::ivec3 left{2,10,14},right{8,10,14},cut{5,10,14};
  const glm::ivec3 a{2,10,15},b{8,10,15},repeater{2,10,13};
  auto run=[&](bool disarmed){
   World w;w.loaded_chunks={{0,0,0}};
   Logic_Manager logic;
   w.set(left,B::Tension_Hook,1);w.set(right,B::Tension_Hook,3);
   w.set({1,10,14},B::Stone);w.set({9,10,14},B::Stone);
   w.set({2,9,13},B::Stone);
   for(int i=3;i<8;++i)w.set({i,10,14},B::Tension_Thread);
   w.set(a,B::Copper_Lamp);w.set(b,B::Copper_Lamp);
   w.set(repeater,B::Repeater,Block_Meta::facing_north);
   for(const auto& p:{left,right,a,b,repeater})logic.track(p);
   auto access=w.access();
   for(int tick=0;tick<20;++tick)logic.step(access);
   const auto before=w.blocks[key(cut)].second;
   w.set(cut,B::Air);
   if(!disarmed)logic.notify_tripwire_cut(access,cut,before);
   bool exact=true;
   for(int tick=0;tick<17;++tick){
    logic.step(access);
    if(!disarmed&&tick==4){
        std::stringstream snapshot;
        logic.save(snapshot);
        Logic_Manager restored;
        if(!restored.load(snapshot))return false;
        logic=std::move(restored);
    }
    const bool left_on=(w.blocks[key(left)].second&powered_bit)!=0,right_on=(w.blocks[key(right)].second&powered_bit)!=0;
    const bool lamp_a=w.blocks[key(a)].first==B::Copper_Lamp_On,lamp_b=w.blocks[key(b)].first==B::Copper_Lamp_On;
    const bool diode=w.blocks[key(repeater)].first==B::Repeater_On;
    if(!disarmed)std::cout<<"TRIP_CUT "<<tick<<' '<<left_on<<' '<<right_on<<' '<<lamp_a<<' '<<lamp_b<<' '<<diode<<'\n';
    exact=exact&&left_on==(!disarmed&&tick<10)&&right_on==left_on&&
        lamp_a==(!disarmed&&tick<14)&&lamp_b==lamp_a&&diode==(!disarmed&&tick>=2&&tick<12);
   }
   return exact;
  };
  check(run(false),"Java tripwire destruction gives both hooks 10 ticks, lamps 14 and delayed repeater 10",total,passed);
  check(run(true),"disarmed wire detaches without lighting or starting a delayed repeater",total,passed);
 }
 {
  using B=Block_Types;
  using namespace Copper_Tripwire;
  const glm::ivec3 left{2,10,14},right{8,10,14},cut{5,10,14},piston{5,10,15};
  const glm::ivec3 lamp_a{2,10,15},lamp_b{8,10,15};
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;
  const auto set=[&](glm::ivec3 p,B t,uint8_t meta=0){w.set(p,t,meta);logic.track(p);};
  set(left,B::Tension_Hook,1);set(right,B::Tension_Hook,3);
  set({1,10,14},B::Stone);set({9,10,14},B::Stone);
  for(int x=3;x<8;++x)set({x,10,14},B::Tension_Thread);
  set(piston,B::Piston,Block_Meta::facing_north);
  set(lamp_a,B::Copper_Lamp);set(lamp_b,B::Copper_Lamp);
  auto world=w.access();
  bool admit=false;
  world.write_batch=[&](const auto& edits){
      if(!admit)return false;
      for(const auto& e:edits)w.set(e.pos,e.type,e.meta);
      return true;
  };
  for(int i=0;i<20;++i)logic.step(world);
  const glm::ivec3 source{5,10,16};
  auto powers=[&](glm::ivec3 p){return bool(w.blocks[key(p)].second&powered_bit);};
  w.set(source,B::Copper_Cell);logic.notify_block_changed(source,B::Copper_Cell,0);
  for(int i=0;i<5;++i)logic.step(world);
  check(w.blocks[key(cut)].first==B::Tension_Thread&&!powers(left)&&!powers(right),
        "failed piston publication does not fire the tripwire",total,passed);
  admit=true;
  logic.step(world);
  bool exact=w.blocks[key(cut)].first==B::Piston_Head;
  for(int i=0;i<=14;++i){
   if(i)logic.step(world);
   const bool la=w.blocks[key(lamp_a)].first==B::Copper_Lamp_On,lb=w.blocks[key(lamp_b)].first==B::Copper_Lamp_On;
   std::cout<<"TRIP_PISTON "<<i<<' '<<powers(left)<<' '<<powers(right)<<' '<<la<<' '<<lb<<'\n';
   exact=exact&&powers(left)==(i<10)&&powers(right)==(i<10)&&la==(i<14)&&lb==la;
  }
  check(exact&&w.blocks[key(lamp_a)].first==B::Copper_Lamp&&w.blocks[key(lamp_b)].first==B::Copper_Lamp,
        "committed piston destruction starts both hooks for 10 ticks and releases both receivers",total,passed);
  set({1,10,14},B::Stone);
  set({2,10,14},B::Tension_Hook,1);
  set({8,10,14},B::Tension_Hook,3);
  set({5,10,14},B::Tension_Thread);
  set({5,10,15},B::Air);
  set({1,10,15},B::Piston,Block_Meta::facing_north);
  for(int i=0;i<4;++i)logic.step(world);
  w.set({1,10,16},B::Copper_Cell);
  logic.notify_block_changed({1,10,16},B::Copper_Cell,0);
  bool quiet=true;
  for(int i=0;i<14;++i){
   logic.step(world);
   quiet=quiet&&!powers(right)&&w.blocks[key(lamp_b)].first==B::Copper_Lamp;
  }
  check(quiet&&w.blocks[key(left)].first==B::Air&&
        w.blocks[key({1,10,14})].first==B::Piston_Head,
        "a piston removing the hook's support drops the hook without a tripwire signal",total,passed);
 }
 {
  const glm::ivec3 cell{10,20,6};
  const glm::vec3 edge{9.76f,20.f,6.5f};
  check(Pressure_Plate::overlaps(cell,edge,.3f,0.f,5.f/32.f)&&
        !Pressure_Plate::overlaps(cell,edge,.3f,.125f,.25f),
        "thread accepts a contact at the cell edge that a pressure plate correctly ignores",total,passed);
  check(!Pressure_Plate::overlaps(cell,{9.60f,20.f,6.5f},.3f,0.f,5.f/32.f)&&
        !Pressure_Plate::overlaps(cell,{10.5f,20.2f,6.5f},.3f,0.f,5.f/32.f),
        "thread does not detect a nonintersecting body or a body above its narrow band",total,passed);
 }
 {
  using B=Block_Types;
  const glm::ivec3 direct{3,9,4},near_meter{4,9,4},far{7,9,4},far_meter{9,9,4};
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  w.set(direct,B::Record_Player);w.set(far,B::Record_Player);w.set({8,9,4},B::Stone);
  w.set(near_meter,B::Copper_Meter,1);w.set(far_meter,B::Copper_Meter,1);
  for(auto p:{near_meter,far_meter})logic.track(p);
  auto a=w.access();
  auto first=Block_Entity::make(Block_Entity_Type::Record_Player),second=first;
  a.container_signal=[&](glm::ivec3 p)->std::optional<int>{
   if(p==direct)return Record_Player::comparator_output(first);
   if(p==far)return Record_Player::comparator_output(second);
   return std::nullopt;
  };
  for(int t=0;t<5;++t)logic.step(a);
  bool match=true;
  for(int t=0;t<13;++t){
   if(t==0){first.slots[0]={B::Dawn_Disc,1};second.slots[0]={B::Rift_Disc,1};}
   if(t==7){first.slots[0]={};second.slots[0]={};}
   logic.step(a);
   const bool readable=t>=2&&t<9;
   match&=(w.blocks[key(near_meter)].second>>4u)==(readable?1:0)&&
          (w.blocks[key(far_meter)].second>>4u)==(readable?2:0);
  }
  check(match,"record comparator reads a disc directly and through one conductor with standard timing",total,passed);
 }

 {
  using B=Block_Types;
  const glm::ivec3 bulb{3,10,3},cmp{4,10,3},wire{5,10,3},lamp{3,10,4},west{2,10,3},up{3,11,3};
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  const auto put=[&](glm::ivec3 p,B t,uint8_t m=0){w.set(p,t,m);logic.notify_block_changed(p,t,m);};
  put(bulb,B::Memory_Lantern);put(cmp,B::Copper_Meter,1);put(wire,B::Copper_Wire);
  put(lamp,B::Copper_Lamp);put({5,9,3},B::Stone);
  for(auto p:{bulb,cmp,wire,lamp})logic.track(p);
  auto a=w.access();
  for(int t=0;t<5;++t)logic.step(a);
  for(int t=0;t<22;++t){
   if(t==0||t==11)put(west,B::Copper_Cell);
   if(t==3||t==17)put(up,B::Copper_Cell);
   if(t==6||t==15)put(west,B::Air);
   if(t==9)put(up,B::Air);
   if(t==5){
    std::stringstream checkpoint;
    logic.save(checkpoint);
    Logic_Manager loaded;
    check(loaded.load(checkpoint),"memory lantern can resume while still powered",total,passed);
    logic=std::move(loaded);
   }
   logic.step(a);
   const bool lit=t<11||t>=17, powered=t<9||(t>=11&&t<15)||t>=17;
   const int level=(t>=2&&t<13)||t>=19?15:0;
   const auto b=w.blocks[key(bulb)];
   const auto prefix=std::string("Java 26.4 copper bulb sample ")+std::to_string(t)+": ";
   check(b.first==(lit?B::Memory_Lantern_On:B::Memory_Lantern),(prefix+"light").c_str(),total,passed);
   check(bool(b.second&Memory_Lantern::input_bit)==powered,(prefix+"power latch").c_str(),total,passed);
   check((w.blocks[key(cmp)].second>>4)==level,(prefix+"comparator").c_str(),total,passed);
   check(w.blocks[key(lamp)].first==B::Copper_Lamp,(prefix+"no direct power").c_str(),total,passed);
  }
  check(Logic_Manager::item_of(B::Memory_Lantern_On)==B::Memory_Lantern,
        "lit memory lantern drops the unlit assembly",total,passed);
 }

 {
  using B=Block_Types;
  const glm::ivec3 bulb{3,10,3},amp{2,10,3},lamp{4,10,3},bulb_remote{8,10,3},cmp{10,10,3};
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  const auto put=[&](glm::ivec3 p,B t,uint8_t m=0){w.set(p,t,m);logic.notify_block_changed(p,t,m);};
  put(bulb,B::Memory_Lantern);put(amp,B::Repeater,1);put(lamp,B::Copper_Lamp);
  put(bulb_remote,B::Memory_Lantern);put({9,10,3},B::Stone);put(cmp,B::Copper_Meter,1);
  for(auto p:{bulb,amp,lamp,bulb_remote,cmp})logic.track(p);
  auto a=w.access();
  for(int t=0;t<5;++t)logic.step(a);
  for(int t=0;t<15;++t){
   if(t==0){put({1,10,3},B::Copper_Cell);put({7,10,3},B::Copper_Cell);}
   if(t==7){put({1,10,3},B::Air);put({7,10,3},B::Air);}
   logic.step(a);
   const bool lit=t>=2,powered=t>=2&&t<9;
   const auto b=w.blocks[key(bulb)];
   const auto prefix=std::string("Java 26.4 copper bulb relay sample ")+std::to_string(t)+": ";
   check(b.first==(lit?B::Memory_Lantern_On:B::Memory_Lantern),(prefix+"light").c_str(),total,passed);
   check(bool(b.second&Memory_Lantern::input_bit)==powered,(prefix+"power latch").c_str(),total,passed);
   check((w.blocks[key(cmp)].second>>4)==(lit?15:0),(prefix+"comparator through one solid").c_str(),total,passed);
   check(w.blocks[key(lamp)].first==B::Copper_Lamp,(prefix+"no strong relay").c_str(),total,passed);
  }
 }

 {
  using B=Block_Types;
  const glm::ivec3 lantern{31,10,10},source{32,10,10};
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};Logic_Manager logic;
  w.set(lantern,B::Memory_Lantern);logic.track(lantern);
  w.set(source,B::Copper_Cell);
  auto a=w.access();logic.step(a);
  w.loaded_chunks.erase({1,0,0});logic.step(a);
  check(w.blocks[key(lantern)]==std::pair{B::Memory_Lantern_On,Memory_Lantern::input_bit},
        "unloading neighbor does not create a false falling edge",total,passed);
  w.loaded_chunks.insert({1,0,0});logic.step(a);
  check(w.blocks[key(lantern)]==std::pair{B::Memory_Lantern_On,Memory_Lantern::input_bit},
        "reloading held power does not retoggle lantern",total,passed);
  w.set(source,B::Air);logic.step(a);
  w.set(source,B::Copper_Cell);logic.step(a);
  check(w.blocks[key(lantern)].first==B::Memory_Lantern,
        "new input edge after reload toggles exactly once",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  for(int z:{3,9}){
   w.set({2,10,z},B::Sticky_Piston,1);logic.track({2,10,z});
   w.set({3,10,z},z==3?B::Amber_Resin:B::Slime_Block);
   w.set({3,10,z-1},z==3?B::Slime_Block:B::Amber_Resin);
   w.set({3,10,z+1},B::Stone);
  }
  auto a=w.access();
  for(int t=0;t<28;++t){
   if(t==0||t==14)for(int z:{3,9}){
    const auto source=t==0?B::Copper_Cell:B::Air;
    w.set({1,10,z},source);logic.notify_block_changed({1,10,z},source,0);
   }
   logic.step(a);
   if((t<6)||(t>=14&&t<20))continue; // compare only settled worlds
   const bool forward=t<14;
   const auto read=[&](int x,int z){return a.type(x,10,z);};
   for(int z:{3,9}){
    const auto main=z==3?B::Amber_Resin:B::Slime_Block, opposite=z==3?B::Slime_Block:B::Amber_Resin;
    const auto n=std::string("Java 26.4 sticky materials settled tick ")+std::to_string(t)+
        (z==3?", resin: ":", slime: ");
    check((read(4,z)==main)==forward,(n+"forward body").c_str(),total,passed);
    check((read(3,z)==main)==!forward,(n+"returned body").c_str(),total,passed);
    check(read(3,z-1)==opposite,(n+"different gel stays in place").c_str(),total,passed);
    check((read(4,z+1)==B::Stone)==forward,(n+"side stone goes forward").c_str(),total,passed);
    check((read(3,z+1)==B::Stone)==!forward,(n+"side stone returns").c_str(),total,passed);
   }
  }
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}}; Logic_Manager logic;
  const glm::ivec3 p{2,10,8},rail{3,10,8},dest{4,10,8};
  w.set(p,B::Piston,1);w.set(rail,B::Mine_Rail);
  w.set({3,9,8},B::Stone);w.set({4,9,8},B::Stone);
  logic.track(p);auto a=w.access();
  int prepared=0,committed=0,body_checks=0;bool accepted=false;
  a.piston_rail_carts=[&](const auto& edits,std::span<const glm::ivec3> sources,glm::ivec3 delta,bool& rider_staged,std::function<void()>& commit){
    if(sources.size()!=1||sources[0]!=rail||delta!=glm::ivec3(1,0,0))return false;
    if(std::none_of(edits.begin(),edits.end(),[&](const auto& e){return e.pos==dest&&e.type==B::Mine_Rail;}))return false;
    ++prepared;rider_staged=true;commit=[&]{++committed;};return true;
  };
  a.piston_entities=[&](const auto&,const auto&,glm::ivec3,bool ride,std::function<void()>&){
    if(ride)++body_checks;
    return ride;
  };
  a.write_batch=[&](const auto& edits){if(!accepted)return false;for(const auto& e:edits)w.set(e.pos,e.type,e.meta);return true;};
  w.set({1,10,8},B::Copper_Cell);logic.notify_block_changed({1,10,8},B::Copper_Cell,0);
  for(int i=0;i<5;++i)logic.step(a);
  check(prepared>0&&prepared==body_checks&&committed==0&&a.type(3,10,8)==B::Mine_Rail,
        "rejected piston transaction does not publish a prepared cart move",total,passed);
  accepted=true;
  for(int i=0;i<6;++i)logic.step(a);
  check(committed==1&&a.type(4,10,8)==B::Mine_Rail,
        "accepted rail displacement publishes cart move exactly once",total,passed);
 }
 {
  using B=Block_Types;
  const auto solve=[&](int along,B side){
   World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
   w.set({2,10,3},B::Piston,1);logic.track({2,10,3});
   w.set({1,10,3},B::Copper_Cell);w.set({3,10,3},B::Amber_Resin);
   for(int x=4;x<3+along;++x)w.set({x,10,3},x==4?B::Slime_Block:B::Stone);
   w.set({3,10,4},side);
   auto a=w.access();for(int t=0;t<7;++t)logic.step(a);
   return std::pair{a.type(3,10,3)==B::Piston_Head,a.type(4,10,4)==side};
  };
  check(solve(11,B::Amber_Resin)==std::pair{true,true},
        "same resin adheres and fits the combined 12-block budget",total,passed);
  check(solve(12,B::Amber_Resin)==std::pair{false,false},
        "13-block mixed load rejects atomically across the adhesive branches",total,passed);
  check(solve(12,B::Air).first,"different adhesive in the direct line is still pushed",total,passed);
 }

 {
  using B=Block_Types;
  const glm::ivec3 bulb{3,10,3},cmp{4,10,3},wire{5,10,3},west{2,10,3},up{3,11,3};
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  const auto put=[&](glm::ivec3 p,B t,uint8_t m=0){w.set(p,t,m);logic.notify_block_changed(p,t,m);};
  put(bulb,B::Memory_Lantern);put(cmp,B::Copper_Meter,1);put(wire,B::Copper_Wire);put({5,9,3},B::Stone);
  for(auto p:{bulb,cmp,wire})logic.track(p);
  auto a=w.access();for(int t=0;t<5;++t)logic.step(a);
  const auto pulse=[&]{put(west,B::Copper_Cell);put(west,B::Air);};
  for(int t=0;t<20;++t){
   if(t==0||t==13||t==17)pulse();
   if(t==6){pulse();pulse();}
   if(t==11)put(up,B::Copper_Cell);
   if(t==15)put(up,B::Air);
   if(t==17){
    std::stringstream checkpoint;
    logic.save(checkpoint);Logic_Manager restored;
    check(restored.load(checkpoint),"save with pending fast edge restores six input levels",total,passed);
    logic=std::move(restored);
   }
   logic.step(a);
   const bool lit=t<11||t>=17, powered=t>=11&&t<15;
   const int analog=((t>=2&&t<13)||t>=19)?15:0;
   const auto prefix=std::string("Java 26.4 same-tick bulb ")+std::to_string(t)+": ";
   const auto b=w.blocks[key(bulb)];
   check(b.first==(lit?B::Memory_Lantern_On:B::Memory_Lantern),(prefix+"light").c_str(),total,passed);
   check(bool(b.second&Memory_Lantern::input_bit)==powered,(prefix+"latch").c_str(),total,passed);
   check((w.blocks[key(cmp)].second>>4)==analog,(prefix+"comparator").c_str(),total,passed);
  }
  check(logic.pending_neighbor_deliveries()==0,"lantern replay drains delivered edges",total,passed);
 }

 {
  using B=Block_Types;
  check(Signal_Target::strength({0,.5f,.5f})==15&&Signal_Target::strength({0,.5f,.9375f})==2&&
        Signal_Target::strength({0,0,0})==1&&Signal_Target::strength({.9375f,0,.5f})==2,
        "measured target levels match center and edge across supported faces",total,passed);
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  const glm::ivec3 p{7,10,6},wire{8,10,6};
  w.set(p,B::Signal_Target);w.set(wire,B::Copper_Wire);w.set({8,9,6},B::Stone);
  logic.track(p);logic.track(wire);
  auto a=w.access();
  check(logic.hit_signal_target(a,p,15,true),"arrow initially arms the signal target",total,passed);
  const auto level=[&]{
   auto candidates=logic.nearby_powered_wires(wire,1,1);
   return candidates.empty()?0:candidates.front().level;
  };
  for(int t=1;t<=20;++t){
   if(t==5)check(!logic.hit_signal_target(a,p,2,true),"in-flight second arrow cannot refresh or replace pulse",total,passed);
   if(t==8){
    std::stringstream cp;logic.save(cp);Logic_Manager next;
    check(next.load(cp),"remaining target pulse survives saved world",total,passed);
    logic=std::move(next);
   }
   logic.step(a);
   const auto expected=t<20?15:0;
   check(w.blocks[key(p)].second==expected&&level()==expected,"arrow duration and adjacent wire output",total,passed);
  }
  check(logic.hit_signal_target(a,p,2,false),"target rearms for a grazing snowball",total,passed);
  for(int t=1;t<=8;++t){
   logic.step(a);
   const auto expected=t<8?2:0;
   check(w.blocks[key(p)].second==expected&&level()==expected,"snowball duration and edge output",total,passed);
  }
 }

 {
  using B=Block_Types;
  const glm::ivec3 base{2,10,3},old{3,10,3},moved{4,10,3},source{1,10,3},wire{3,10,4},adj{4,10,4};
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  w.set(base,B::Sticky_Piston,1);w.set(old,B::Signal_Target);
  for(auto p:{wire,adj}){w.set(p,B::Copper_Wire);w.set({p.x,p.y-1,p.z},B::Stone);}
  for(auto p:{base,old,wire,adj})logic.track(p);
  auto a=w.access();
  check(logic.hit_signal_target(a,old,15,true),"active target accepts an arrow before moving",total,passed);
  const auto expect=[&](glm::ivec3 p,B t,unsigned m){return a.type(p.x,p.y,p.z)==t&&(a.meta(p.x,p.y,p.z)&15u)==m;};
  for(int i=0;i<5;++i)logic.step(a);
  check(expect(old,B::Signal_Target,15)&&!logic.nearby_powered_wires(wire,2,2).empty(),
        "target was electrically active before piston move",total,passed);
  w.set(source,B::Copper_Cell);logic.notify_block_changed(source,B::Copper_Cell,0);
  for(int i=0;i<4;++i)logic.step(a);
  check(expect(moved,B::Signal_Target,0)&&expect(old,B::Piston_Head,1)&&
        logic.nearby_powered_wires(wire,2,2).empty(),
        "Java26 moved target lands inactive and no longer powers wiring",total,passed);
  check(logic.hit_signal_target(a,moved,2,false),"target at its new position re-arms",total,passed);
  logic.step(a);
  w.set(source,B::Air);logic.notify_block_changed(source,B::Air,0);
  for(int i=0;i<4;++i)logic.step(a);
  check(expect(old,B::Signal_Target,0)&&a.type(moved.x,moved.y,moved.z)==B::Air&&
        logic.nearby_powered_wires(wire,2,2).empty(),
        "retracting activated target also clears pulse, including old wire",total,passed);
 }

 {
  using B=Block_Types;
  using namespace Echo_Sensor;
  const glm::ivec3 near{5,10,2},far{9,10,2},shadow{8,10,13},meter{5,10,3};
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  for(auto p:{near,far,shadow}){w.set(p,B::Echo_Sensor);logic.track(p);}
  w.set(meter,B::Copper_Meter,2);logic.track(meter);
  w.set({6,10,13},B::White_Wool);
  auto a=w.access();logic.step(a);
  logic.notify_impact_vibration(a,{3.f,10.5f,2.5f});
  logic.notify_impact_vibration(a,{3.f,10.5f,13.5f});
  const auto meta=[&](glm::ivec3 p){return w.blocks[key(p)].second;};
  check((meta(near)&phase_mask)==pending&&(meta(far)&phase_mask)==pending&&!meta(shadow),
        "wool blocks the second impact and open sensors wait for propagation",total,passed);
  for(int t=1;t<=46;++t){
   logic.step(a);
   const auto expect=[](int dt,int amp){return dt<0?pending|amp:
        dt<active_ticks?active|amp:dt<active_ticks+rest_ticks?rest:0;};
   check(meta(near)==expect(t-2,12)&&meta(far)==expect(t-6,4)&&!meta(shadow),
         "Java26 impact strength, propagation delay, active and cooldown phases",total,passed);
   if(t==2){
    std::stringstream cp;logic.save(cp);
    check(cp.str().starts_with("OC_COPPER 11 "),"long sensor duration uses versioned save entry",total,passed);
    Logic_Manager next;check(next.load(cp),"long sensor duration reloads safely",total,passed);
    logic=std::move(next);
   }
   if(t==7){
    check((meta(meter)>>4u)==3,"comparator output meaning is event class 3, not distance strength",total,passed);
    logic.notify_impact_vibration(a,{3.f,10.5f,2.5f});
   }
   if(t==34)logic.notify_impact_vibration(a,{3.f,10.5f,2.5f});
  }
  logic.notify_impact_vibration(a,{3.f,10.5f,2.5f});
  check((meta(near)&phase_mask)==pending&&(meta(far)&phase_mask)==pending,
        "both sensors rearm after cooldown",total,passed);
 }



 // A resident center is not sufficient to deliver a scheduled vibration:
 // both sensor types retain it at 1 tick until all 3x3 sections are ready.
 for(const bool tuned:{false,true}){
  using B=Block_Types;
  using namespace Echo_Sensor;
  World w; Logic_Manager logic;
  const glm::ivec3 sensor{-31,10,-31};
  for(int x=-2;x<=0;++x)for(int z=-2;z<=0;++z)w.loaded_chunks.insert({x,0,z});
  w.loaded_chunks.erase({-2,0,-2});
  w.set(sensor,tuned?B::Tuned_Echo:B::Echo_Sensor);
  logic.track(sensor); auto a=w.access();
  a.echo_delivery_ready=[&](glm::ivec3 p){
   const auto k=ck(p);
   return adjacent_ready({k[0],k[1],k[2]},[&](int x,int y,int z){return w.loaded_chunks.contains({x,y,z});});
  };
  const auto at=[&]{return w.blocks[key(sensor)].second;};
  const auto signal=[&]{return tuned?tuned_output(at()):output(at());};
  logic.step(a);
  logic.notify_impact_vibration(a,{-28.1f,10.51f,-30.01f});
  for(int t=0;t<25;++t)logic.step(a);
  const auto pending_meta=at();
  check(!signal()&&(tuned?((at()&tuned_power)!=0):((at()&phase_mask)==pending)),
        "arrived echo waits at a negative chunk boundary without emitting",total,passed);
  logic.notify_step_vibration(a,{-29.8f,10.0f,-30.5f});
  check(at()==pending_meta,"a second vibration does not replace the waiting one",total,passed);
  std::stringstream snap;logic.save(snap);Logic_Manager restored;
  check(restored.load(snap),"waiting vibration can be restored",total,passed);logic=std::move(restored);
  w.loaded_chunks.insert({-2,0,-2});logic.step(a);
  check(signal()==(tuned?14:12),"arrival emits once at Java block-coordinate strength after neighbor loads",total,passed);
  w.loaded_chunks.erase({-2,0,-2});
  for(int t=0;t<(tuned?tuned_active_ticks:active_ticks);++t)logic.step(a);
  check(signal()==0,"missing neighbors do not freeze the already active duration",total,passed);
 }

 // A nearer candidate wins within one tick; equal-distance candidates
 // prefer a higher class, and no candidate may replace an in-flight event.
 for(bool reverse:{false,true})for(bool equal:{false,true})for(bool later:{false,true}){
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  const glm::ivec3 sensor{10,10,10},cmp{11,10,10};
  w.set(sensor,B::Echo_Sensor);w.set(cmp,B::Copper_Meter,1);
  logic.track(sensor);logic.track(cmp);auto a=w.access();logic.step(a);
  auto impact=[&]{logic.notify_impact_vibration(a,{8.5f,10.5f,10.5f});};
  auto blast=[&]{logic.notify_blast_vibration(a,{equal?12:15,10,10});};
  if(reverse)impact();else blast();
  if(later)logic.step(a);
  if(reverse)blast();else impact();
  for(int t=0;t<10;++t)logic.step(a);
  const unsigned freq=(w.blocks[key(cmp)].second>>4u)&15u;
  const unsigned expected=later?(reverse?3u:15u):(equal?15u:3u);
  check(freq==expected,"echo arbitration: nearest, then higher class, with a fixed tick boundary",total,passed);
 }
 for(int id:{412,413,1140,1141,1142,1143,1144,1145,1146,1147,1148,1149,1150,1151,1152,1153}){
  using B=Block_Types;
  const glm::ivec3 sensor{10,10,10};
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  w.set(sensor,B::Echo_Sensor);logic.track(sensor);
  w.set({6,9,10},B::Stone);w.set({6,10,10},static_cast<B>(id));
  w.set({8,10,10},static_cast<B>(id));
  auto a=w.access();logic.step(a);
  const auto meta=[&]{return w.blocks[key(sensor)].second;};
  const glm::vec3 feet{6.5f,10.0625f,10.5f};
  logic.notify_step_vibration(a,feet);
  check(meta()==0,"wool carpet dampens a step on its own top face",total,passed);
  logic.notify_landing_vibration(a,feet);
  check(meta()==0,"wool carpet dampens a landing sampled over stone support",total,passed);
  logic.notify_impact_vibration(a,{6.5f,10.04f,10.5f});
  for(int t=0;t<8;++t)logic.step(a);
  check(Echo_Sensor::output(meta())>0,"carpet does not shield a through-path from an item vibration",total,passed);
 }
 // Occlusion is based on block-center paths, not the fractional event
 // position: either side of a grazing corner can admit the vibration.
 for(bool tuned:{false,true})for(int mode:{0,1,2,3,4})for(int region:{0,-32}){
  using B=Block_Types;
  World w; Logic_Manager logic;
  const int chunk=region==0?0:-1;
  w.loaded_chunks={{chunk,0,chunk}};
  const auto pos=[&](int x,int y,int z){return glm::ivec3{x+region,y,z+region};};
  const auto sensor=mode==4?pos(10,14,6):pos(10,10,10);
  w.set(sensor,tuned?B::Tuned_Echo:B::Echo_Sensor);
  logic.track(sensor);
  if(mode!=4)w.set(pos(7,10,6),static_cast<B>(261));
  if(mode==1)w.set(pos(6,10,7),static_cast<B>(262));
  if(mode==2)w.set(pos(8,10,8),static_cast<B>(261));
  if(mode==3)w.set(pos(6,10,6),static_cast<B>(262));
  if(mode==4)w.set(pos(7,10,6),static_cast<B>(261));
  auto a=w.access();logic.step(a);
  logic.notify_impact_vibration(a,{region+6.99f,10.03f,region+6.01f});
  for(int t=0;t<9;++t)logic.step(a);
  const auto meta=w.blocks[key(sensor)].second;
  const bool heard=(tuned?Echo_Sensor::tuned_output(meta):Echo_Sensor::output(meta))>0;
  const char* layouts[]={"one side of corner exposed","both corner paths shielded",
                        "all rays cross diagonal wool","source cell is wool",
                        "vertical corner exposes another ray"};
  check(heard==(mode==0||mode==4),layouts[mode],total,passed);
 }
 // Java sensors strongly power the full block underneath, but do not
 // strongly power side blocks. A wire one level lower is a useful probe:
 // it is diagonal from the sensor itself and cannot see its weak output.
 for(const bool tuned:{false,true}){
  using B=Block_Types;
  using namespace Echo_Sensor;
  const glm::ivec3 sensor{31,10,5},support{31,9,5},first{32,9,5},second{33,9,5},
                   side_solid{30,10,5},side_wire{29,10,5};
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;
  const auto type=tuned?B::Tuned_Echo:B::Echo_Sensor;
  w.set(sensor,type);w.set(support,B::Stone);w.set(side_solid,B::Stone);
  for(const auto p:{first,second,side_wire}){
   w.set(p,B::Copper_Wire);
   w.set({p.x,p.y-1,p.z},B::Stone);
   logic.track(p);
  }
  logic.track(sensor);
  auto a=w.access();logic.step(a);
  const auto level=[&](glm::ivec3 p){return logic.wire_signal(p).value_or(0);};
  logic.notify_impact_vibration(a,{31.5f,10.5f,2.f});
  const auto quiet=[&]{return level(first)==0&&level(second)==0;};
  check(quiet(),tuned?"tuned echo support is quiet before arrival":"echo support is quiet before arrival",total,passed);
  for(int i=0;i<4;++i)logic.step(a);
  const auto m=w.blocks[key(sensor)].second;
  const int amp=tuned?tuned_output(m):output(m);
  check(amp>1&&level(first)==amp&&level(second)==amp-1,
        tuned?"tuned echo strongly powers its support across chunk border":"echo strongly powers its support across chunk border",total,passed);
  check(level(side_wire)==0,tuned?"tuned echo cannot strongly power a side block":"echo cannot strongly power a side block",total,passed);
  std::stringstream snap; logic.save(snap); Logic_Manager restored;
  check(restored.load(snap),"powered echo snapshot loads",total,passed);
  logic=std::move(restored);
  logic.step(a);
  check(level(first)==amp&&level(second)==amp-1,"echo support output recovers after load",total,passed);
  for(int i=0;i<45;++i)logic.step(a);
  check(quiet(),"cooldown and idle leave the support unpowered",total,passed);
 }

 {
  using B=Block_Types;
  const glm::ivec3 sensor{7,10,4},cmp{8,10,4};
  const glm::vec3 steps{4.5f,10.f,4.5f};
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  w.set(sensor,B::Echo_Sensor);w.set(cmp,B::Copper_Meter,1);
  w.set({4,9,4},B::White_Wool);logic.track(sensor);logic.track(cmp);
  auto a=w.access();logic.step(a);
  const auto get=[&]{return w.blocks[key(sensor)].second;};
  logic.notify_step_vibration(a,steps);logic.step(a);
  check(get()==0,"steps on wool do not queue an echo even without a wool wall",total,passed);
  w.set({4,9,4},B::Stone);
  logic.notify_step_vibration(a,steps);
  check((get()&Echo_Sensor::phase_mask)==Echo_Sensor::pending&&
        (get()&Echo_Sensor::footstep_bit),"ground step queues a distinct event class",total,passed);
  for(int t=0;t<8;++t)logic.step(a);
  check(Echo_Sensor::output(get())==10&&Echo_Sensor::frequency(get())==1&&
        (w.blocks[key(cmp)].second>>4u)==1,"step comparator output remains 1 while distance output is 10",total,passed);
 }

 {
  using B=Block_Types;
  using namespace Echo_Sensor;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  const glm::ivec3 accepted{5,10,2},rejected{5,10,6},wrong_side{5,10,10},output_wire{6,10,2};
  const auto create=[&](glm::ivec3 p,B b,uint8_t m=0){w.set(p,b,m);logic.track(p);};
  create(accepted,B::Tuned_Echo,3);create(rejected,B::Tuned_Echo,3);create(wrong_side,B::Tuned_Echo,1);
  for(int z:{2,6,10}){
   create({4,10,z},B::Copper_Meter,1);w.set({3,10,z},B::Record_Player);
  }
  create(output_wire,B::Copper_Wire);w.set({6,9,2},B::Stone);
  auto a=w.access();
  a.container_signal=[](glm::ivec3 pos)->std::optional<int>{
   if(pos.x==3&&pos.y==10)return pos.z==2?3:1;
   return {};
  };
  for(int i=0;i<6;++i)logic.step(a);
  logic.notify_impact_vibration(a,{12.f,10.5f,4.5f});
  const auto m=[&](glm::ivec3 p){return w.blocks[key(p)].second;};
  check((m(accepted)&tuned_power)&&!(m(rejected)&tuned_power)&&(m(wrong_side)&tuned_power),
        "calibration on the marked side accepts class 3, rejects class 1 input; wrong side unfiltered",total,passed);
  for(int i=0;i<7;++i)logic.step(a);
  const auto live=tuned_output(m(accepted));
  const auto levels=logic.nearby_powered_wires(output_wire,1,1);
  check(live>0&&!levels.empty()&&levels.front().level==live&&tuned_frequency(m(accepted))==3,
        "tuned sensor emits and keeps comparator impact class",total,passed);
  std::stringstream cp;logic.save(cp);Logic_Manager restore;
  check(cp.str().starts_with("OC_COPPER 12 ")&&restore.load(cp),
        "active calibrated timer and orientation survive checkpoint",total,passed);
  logic=std::move(restore);
  for(int i=0;i<10;++i)logic.step(a);
  check(!tuned_output(m(accepted))&&(m(accepted)&tuned_direction)==3,
        "shorter calibrated activation ends without changing input direction",total,passed);
  for(int i=0;i<14;++i)logic.step(a);
  logic.notify_step_vibration(a,{12.f,10.5f,4.5f});
  check(!(m(accepted)&tuned_power)&&(m(rejected)&tuned_power),
        "step class 1 matches only the tuned class 1 port",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  const glm::ivec3 tuned{14,10,3},normal{14,10,4},input{14,10,2},output{15,10,3};
  w.set(tuned,B::Tuned_Echo);w.set(normal,B::Echo_Sensor);w.set(input,B::Copper_Wire);w.set(output,B::Copper_Wire);
  w.set({14,9,2},B::Stone);w.set({15,9,3},B::Stone);
  for(auto p:{tuned,normal,input,output})logic.track(p);
  auto a=w.access();logic.step(a);
  logic.notify_impact_vibration(a,{1.f,10.5f,3.5f});
  check((w.blocks[key(tuned)].second&Echo_Sensor::tuned_power)&&w.blocks[key(normal)].second==0,
        "calibrated radius sixteen leaves ordinary eight-block sensor idle",total,passed);
  for(int i=0;i<14;++i)logic.step(a);
  const auto list=logic.nearby_powered_wires(tuned,2,4);
  check(list.size()==1&&list[0].pos==output,"input face does not send power back down filter line",total,passed);
 }

 {
  using B=Block_Types;
  using namespace Echo_Sensor;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  const glm::ivec3 first{5,10,2},far{13,10,2},control_first{5,10,13},control_far{13,10,13};
  for(auto p:{first,far,control_first,control_far}){
   w.set(p,B::Echo_Sensor);logic.notify_block_changed(p,B::Echo_Sensor,0);
  }
  w.set({6,10,2},B::Echo_Crystal);w.set({6,10,13},B::Stone);
  w.set({13,10,3},B::Copper_Meter,2);logic.track({13,10,3});
  auto a=w.access();logic.step(a);
  const auto get=[&](glm::ivec3 p){return w.blocks[key(p)].second;};
  logic.notify_impact_vibration(a,{3.f,10.5f,2.5f});
  logic.notify_impact_vibration(a,{3.f,10.5f,13.5f});
  for(int t=1;t<=50;++t){
   logic.step(a);
   const auto expected=t>=2&&t<32?12:0, relayed=t>=9&&t<39?2:0;
   check(output(get(first))==expected&&output(get(control_first))==expected&&
         output(get(far))==relayed&&!get(control_far),
         "crystal relays across normal radius with seven ticks of extra flight",total,passed);
   if(t==16)check((get({13,10,3})>>4u)==3,"remote comparator retains impact class after relay",total,passed);
  }
  w.set({6,9,2},B::White_Wool);
  logic.notify_step_vibration(a,{3.f,10.5f,2.5f});
  for(int t=0;t<16;++t)logic.step(a);
  check(output(get(far))>0&&Echo_Sensor::frequency(get(far))==1&&
        (get({13,10,3})>>4u)==1,"relay preserves footstep class and is not itself a wool footstep",total,passed);
 }

 {
  using B=Block_Types;using E=Block_Entity_Type;
  const glm::ivec3 maker{5,10,4},feed{4,10,4},meter{5,10,5};
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  w.set(maker,B::Copper_Assembler,1);w.set(meter,B::Copper_Meter,2);
  logic.track(maker);logic.track(meter);
  auto e=Block_Entity::make(E::Copper_Assembler);
  e.slots[0]={B::Stone,2};
  Recipe recipe;recipe.output_type=B::Cobblestone;recipe.output_count=4;
  int produced=0, attempts=0;
  bool reject=false;
  const auto matches=[&](const std::array<Item_Stack,9>& grid)->const Recipe*{
   if(grid[0].type!=B::Stone||grid[0].is_empty())return nullptr;
   for(size_t i=1;i<grid.size();++i)if(!grid[i].is_empty())return nullptr;
   return &recipe;
  };
  auto a=w.access();
  a.container_signal=[&](glm::ivec3 p)->std::optional<int>{
   if(p==maker)return Copper_Assembler::analog(e);
   return {};
  };
  a.fire_actuator=[&](glm::ivec3 p,B t,uint8_t m){
   if(p!=maker||t!=B::Copper_Assembler||((m&7u)!=1))return false;
   return Copper_Assembler::fire(e,matches,[&](std::span<const Item_Stack> out){
    ++attempts;if(reject)return false;
    if(out.size()!=1||out[0].type!=B::Cobblestone)return false;
    produced+=out[0].count;return true;
   });
  };
  const auto set=[&](auto p,B type){w.set(p,type);logic.notify_block_changed(p,type,0);};
  for(int i=0;i<5;++i)logic.step(a);
  check((w.blocks[key(meter)].second>>4u)==1,"assembler comparator counts occupied slots, not item count",total,passed);
  for(int t=0;t<28;++t){
   if(t==0||t==16)set(feed,B::Copper_Cell);
   if(t==12)set(feed,B::Air);
   logic.step(a);
   const int expected=t<4?0:t<20?4:8;
   check(produced==expected,"Java 26.4 assembler fires once on rise after four ticks",total,passed);
  }
  check(e.slots[0].is_empty()&&attempts==2&&(w.blocks[key(meter)].second>>4u)==0,
        "second pulse consumes final ingredient and readout drops to zero",total,passed);
  e.slots[0]={B::Stone,1};reject=true;
  check(!Copper_Assembler::fire(e,matches,[](auto){return false;})&&e.slots[0].count==1,
        "output rejection preserves every input slot",total,passed);
  auto hopper=Block_Entity::make(E::Hopper);hopper.slots[0]={B::Stone,2};
  check(Hopper::insert_assembler(hopper.slots[0],e)&&Hopper::insert_assembler(hopper.slots[0],e)&&
        e.slots[0].count==1&&e.slots[1].count==1&&e.slots[2].count==1,
        "automation fills least occupied compatible assembler slots in order",total,passed);
 }

 {
  using B=Block_Types;using E=Block_Entity_Type;
  auto a=Block_Entity::make(E::Copper_Assembler);
  for(size_t i=0;i<3;++i)a.slots[i]={B::Milk_Bucket,1};
  for(size_t i=3;i<9;++i)a.slots[i]={B::Stone,1};
  Recipe cake;cake.output_type=B::Cake;cake.output_count=1;
  bool exact=false;
  const bool fired=Copper_Assembler::fire(a,[&](const auto&){return &cake;},[&](std::span<const Item_Stack> batch){
   exact=batch.size()==2&&batch[0].type==B::Cake&&batch[0].count==1&&
          batch[1].type==B::Iron_Bucket&&batch[1].count==3;
   return exact;
  });
  check(fired&&exact&&Copper_Assembler::analog(a)==0,
        "Java 26.4 automatic cake returns three empty buckets to the output, not the grid",total,passed);
 }

 {
  using B=Block_Types;
  using namespace Echo_Sensor;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  const glm::ivec3 near{5,10,3},far{13,10,3},tune{5,10,6};
  const glm::ivec3 event{3,10,3},amp{4,10,6},analogue{14,10,3};
  for(auto p:{near,far,tune}){w.set(p,p==tune?B::Tuned_Echo:B::Echo_Sensor,p==tune?3:0);logic.track(p);}
  w.set({6,10,3},B::Echo_Crystal);w.set(amp,B::Copper_Meter,1);w.set({3,10,6},B::Record_Player);
  w.set(analogue,B::Copper_Meter,1);logic.track(amp);logic.track(analogue);
  int filter=13;
  auto a=w.access();a.container_signal=[&](glm::ivec3 p)->std::optional<int>{if(p==glm::ivec3{3,10,6})return filter;return {};};
  for(int t=0;t<6;++t)logic.step(a);
  logic.notify_block_vibration(a,event,B::White_Wool,true);
  check(w.blocks[key(near)].second==0,"placing wool is silent without an intervening wall",total,passed);
  logic.notify_block_vibration(a,event,B::Stone,true);
  check((w.blocks[key(near)].second&phase_mask)==pending&&(w.blocks[key(tune)].second&tuned_power),
        "placement queues on normal and calibrated class thirteen",total,passed);
  logic.step(a);
  std::stringstream checkpoint;logic.save(checkpoint);Logic_Manager loaded;
  check(checkpoint.str().starts_with("OC_COPPER 13 ")&&loaded.load(checkpoint),
        "both pending extended event classes persist without changing old event format",total,passed);
  logic=std::move(loaded);
  for(int t=0;t<16;++t)logic.step(a);
  check((w.blocks[key(analogue)].second>>4u)==13&&output(w.blocks[key(far)].second)>0,
        "remote comparator preserves placement class thirteen through crystal",total,passed);
  for(int t=0;t<43;++t)logic.step(a);
  logic.notify_block_vibration(a,event,B::Stone,false);
  check(!(w.blocks[key(tune)].second&tuned_power),"filter for thirteen ignores breaking class twelve",total,passed);
  for(int t=0;t<16;++t)logic.step(a);
  check((w.blocks[key(analogue)].second>>4u)==12,"breaking class twelve survives timed crystal relay",total,passed);
 }

 {
  using B=Block_Types;
  using namespace Echo_Sensor;
  const glm::ivec3 sensor{7,10,4},meter{8,10,4},support{5,9,4};
  const glm::vec3 feet{5.5f,10.17f,4.5f};
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  w.set(sensor,B::Echo_Sensor);logic.track(sensor);
  w.set(meter,B::Copper_Meter,1);logic.track(meter);
  w.set(support,B::White_Wool);
  auto a=w.access();logic.step(a);
  logic.notify_landing_vibration(a,feet);logic.step(a);
  check(w.blocks[key(sensor)].second==0,"landing finds the wool floor even with one physics substep of slack",total,passed);
  w.set(support,B::Stone);
  logic.notify_landing_vibration(a,feet);
  std::stringstream state;logic.save(state);Logic_Manager next;
  check(state.str().starts_with("OC_COPPER 14 ")&&next.load(state),"landing class survives before arrival",total,passed);
  logic=std::move(next);
  for(int t=0;t<8;++t)logic.step(a);
  check(output(w.blocks[key(sensor)].second)>0&&(w.blocks[key(meter)].second>>4u)==2,
        "landing produces class two distinct from footsteps and projectiles",total,passed);
 }

 {
  using B=Block_Types;
  const auto oak=static_cast<B>(299);
  const glm::ivec3 door{5,10,4},upper{5,11,4},input{4,10,4},sensor{7,10,4},meter{8,10,4};
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  w.set(door,oak);w.set(upper,oak,8);
  w.set(sensor,B::Echo_Sensor);w.set(meter,B::Copper_Meter,1);
  logic.track(sensor);logic.track(meter);
  auto a=w.access();
  a.write_pair=[&](glm::ivec3 p,glm::ivec3 q,B type,uint8_t m,uint8_t other){
     w.set(p,type,m);w.set(q,type,other);return true;
  };
  logic.step(a);
  w.set(input,B::Copper_Cell);logic.notify_block_changed(input,B::Copper_Cell,0);
  for(int t=0;t<8;++t)logic.step(a);
  check((w.blocks[key(door)].second&Copper_Gates::open_bit)&&
        (w.blocks[key(meter)].second>>4u)==10,
        "powered door opening uses the Java class ten",total,passed);
  for(int t=0;t<50;++t)logic.step(a);
  check((w.blocks[key(door)].second&Copper_Gates::open_bit)&&w.blocks[key(sensor)].second==0,
        "held power cannot generate another opening event",total,passed);
  w.set(input,B::Air);logic.notify_block_changed(input,B::Air,0);
  logic.step(a);
  std::stringstream cp;logic.save(cp);Logic_Manager copy;
  check(cp.str().starts_with("OC_COPPER 15 ")&&copy.load(cp),"pending door closing roundtrips",total,passed);
  logic=std::move(copy);
  for(int t=0;t<8;++t)logic.step(a);
  check(!(w.blocks[key(door)].second&Copper_Gates::open_bit)&&(w.blocks[key(meter)].second>>4u)==9,
        "powered door closing uses the Java class nine",total,passed);
 }
 {
  using B=Block_Types;
  const glm::ivec3 center{3,10,3},sensor{9,10,3},meter{10,10,3},screen{8,10,3};
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  w.set(sensor,B::Echo_Sensor);logic.track(sensor);
  w.set(meter,B::Copper_Meter,1);logic.track(meter);
  w.set(screen,B::White_Wool);
  auto a=w.access();logic.step(a);
  logic.notify_blast_vibration(a,center);
  check(w.blocks[key(sensor)].second==0,"wool screens the blast event outside its origin",total,passed);
  w.set(screen,B::Air);
  logic.notify_blast_vibration(a,center);
  std::stringstream cp;logic.save(cp);Logic_Manager loaded;
  check(cp.str().starts_with("OC_COPPER 16 ")&&loaded.load(cp),"a pending blast survives a save and load",total,passed);
  logic=std::move(loaded);
  for(int t=0;t<4;++t)logic.step(a);
  check((w.blocks[key(sensor)].second&Echo_Sensor::phase_mask)==Echo_Sensor::pending,
        "blast event follows travel delay, not immediate power",total,passed);
  for(int t=0;t<6;++t)logic.step(a);
  check((w.blocks[key(meter)].second>>4u)==15,"detector comparator distinguishes explosion class fifteen",total,passed);
 }
 {
  using B=Block_Types;
  const glm::ivec3 source{4,10,6},target{5,10,6},far{6,10,6};
  const std::vector<glm::ivec3> expected{target};
  for(int order=0;order<3;++order){
    World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;auto a=w.access();
    w.set(far,B::Dynamite);
    if(order==0){
      w.set(target,B::Dynamite);logic.notify_block_changed(target,B::Dynamite,0);
      logic.step(a);
      check(logic.take_triggered().empty(),"unpowered dynamite stays dormant",total,passed);
      w.set(source,B::Copper_Cell);logic.notify_block_changed(source,B::Copper_Cell,0);
    }else if(order==1){
      w.set(source,B::Copper_Cell);logic.notify_block_changed(source,B::Copper_Cell,0);
      logic.step(a);
      w.set(target,B::Dynamite);logic.notify_block_changed(target,B::Dynamite,0);
    }else{
      w.set(source,B::Copper_Cell);w.set(target,B::Dynamite);
      logic.discover(a,target,2);
    }
    logic.step(a);
    check(logic.take_triggered()==expected,"isolated cell wakes only directly powered dynamite",total,passed);
    logic.step(a);
    check(logic.take_triggered().empty(),"direct static circuit does not retrigger every tick",total,passed);
  }
 }
 {
  using B=Block_Types;
  using namespace Echo_Sensor;
  const glm::ivec3 note{3,10,3},sensor{7,10,3},meter{8,10,3},feed{2,10,3},cover{3,11,3};
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  w.set(note,B::Copper_Resonator);logic.track(note);
  w.set(sensor,B::Echo_Sensor);logic.track(sensor);
  w.set(meter,B::Copper_Meter,1);logic.track(meter);
  auto a=w.access();logic.step(a); // intentionally no audio callback
  check(logic.interact(a,note)&&(w.blocks[key(sensor)].second&phase_mask)==pending,
        "playing a note by hand schedules echo without an audio device",total,passed);
  for(int t=0;t<8;++t)logic.step(a);
  check((w.blocks[key(meter)].second>>4u)==10,"manual note has the Java class ten",total,passed);
  for(int t=0;t<50;++t)logic.step(a);
  w.set(cover,B::Stone);w.set(feed,B::Copper_Cell);
  logic.notify_block_changed(feed,B::Copper_Cell,0);
  for(int t=0;t<10;++t)logic.step(a);
  check(w.blocks[key(sensor)].second==0,"covered powered resonator is silent",total,passed);
  w.set(cover,B::Air);
  for(int t=0;t<10;++t)logic.step(a);
  check(w.blocks[key(sensor)].second==0,"uncovering a held input does not invent a new note",total,passed);
  w.set(feed,B::Air);logic.notify_block_changed(feed,B::Air,0);logic.step(a);
  w.set(feed,B::Copper_Cell);logic.notify_block_changed(feed,B::Copper_Cell,0);
  for(int t=0;t<8;++t)logic.step(a);
  check((w.blocks[key(meter)].second>>4u)==10,"new power edge plays one audible class-ten note",total,passed);
  for(int t=0;t<60;++t)logic.step(a);
  check(w.blocks[key(sensor)].second==0,"a held note does not repeat",total,passed);
 }
 {
  using B=Block_Types;
  const glm::ivec3 source_a{3,10,3},source_b{9,10,3},bridge{10,10,3};
  const glm::ivec3 cmp_a{4,10,3},cmp_b{11,10,3};
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  w.set(source_a,B::Composter);w.set(source_b,B::Composter);w.set(bridge,B::Stone);
  w.set(cmp_a,B::Copper_Meter,1);w.set(cmp_b,B::Copper_Meter,1);
  logic.track(cmp_a);logic.track(cmp_b);auto a=w.access();
  // 74 readings: two lines, frames 0–36, captured after world ticks in Java 26.4.
  for(int frame=0;frame<37;++frame){
    if(frame%4==1){
      const auto level=uint8_t(frame/4);
      for(const auto p:{source_a,source_b}){
        w.set(p,B::Composter,level);logic.notify_block_changed(p,B::Composter,level);
      }
    }
    logic.step(a);
    const int expected=frame<3?0:(frame-3)/4;
    check((w.blocks[key(cmp_a)].second>>4u)==expected,"Java composter direct two-tick trace",total,passed);
    check((w.blocks[key(cmp_b)].second>>4u)==expected,"Java composter behind stone two-tick trace",total,passed);
  }
  w.set(source_a,B::Composter,255);logic.notify_block_changed(source_a,B::Composter,255);
  for(int t=0;t<4;++t)logic.step(a);
  check((w.blocks[key(cmp_a)].second>>4u)==8,"corrupt composter metadata is clamped to eight",total,passed);
  w.set(source_a,B::Composter,0);logic.notify_block_changed(source_a,B::Composter,0);
  for(int t=0;t<4;++t)logic.step(a);
  check((w.blocks[key(cmp_a)].second>>4u)==0,"collecting compost clears analog output",total,passed);
 }
 {
  using namespace Cauldron_Logic;
  const glm::ivec3 a0{3,10,3},b0{9,10,3},a1{4,10,3},b1{11,10,3};
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  w.set(a0,block);w.set(b0,block);w.set({10,10,3},B::Stone);
  w.set(a1,B::Copper_Meter,1);w.set(b1,B::Copper_Meter,1);
  logic.track(a1);logic.track(b1);auto a=w.access();
  constexpr std::array<uint8_t,9> states{0,1,2,3,5,6,7,4,0};
  constexpr std::array<int,9> levels{0,1,2,3,1,2,3,3,0};
  for(int t=0;t<37;++t){
    if(t%4==1)for(const auto p:{a0,b0}){
        w.set(p,block,states[t/4]);logic.notify_block_changed(p,block,states[t/4]);
    }
    logic.step(a);
    const int expected=t<3?0:levels[(t-3)/4];
    check((w.blocks[key(a1)].second>>4u)==expected,"Java cauldron direct timed trace",total,passed);
    check((w.blocks[key(b1)].second>>4u)==expected,"Java cauldron through-stone timed trace",total,passed);
  }
  const auto water=bucket(B::Water_Bucket,0),lava=bucket(B::Lava_Bucket,0);
  check(water&&water->level==3&&lava&&lava->level==4,"filled buckets transfer their exact content",total,passed);
  check(!bucket(B::Iron_Bucket,2)&&!bucket(B::Water_Bucket,3),"partial extraction and redundant pour are refused",total,passed);
  const auto collect=bucket(B::Iron_Bucket,4);
  check(collect&&collect->level==0&&collect->result==B::Lava_Bucket,"collecting lava clears the cauldron",total,passed);
  for(uint8_t i=1;i<=3;++i){
    const auto fill=flask(B::Empty_Flask,i),pour=flask(B::Water_Flask,i-1);
    check(fill&&fill->level==i-1&&fill->result==B::Water_Flask&&
          pour&&pour->level==i&&pour->result==B::Empty_Flask,"bottle changes exactly one level",total,passed);
  }
  check(!flask(B::Water_Flask,3)&&!flask(B::Empty_Flask,0)&&
        !flask(B::Empty_Flask,4)&&!flask(B::Water_Flask,4),"no flask level changes from an empty, full or lava cauldron",total,passed);

 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};Logic_Manager logic;auto a=w.access();
  const glm::ivec3 flat_input{29,10,3},step_input{29,10,9},cover{31,11,9};
  const glm::ivec3 flat_before{31,10,3},flat_after{32,10,3},step_before{31,10,9},step_after{32,11,9};
  for(int x=29;x<=35;++x)for(int z:{3,9})w.set({x,9,z},B::Stone);
  for(int x=32;x<=34;++x)w.set({x,10,9},B::Stone);
  const auto wire=[&](glm::ivec3 p){w.set(p,B::Copper_Wire);logic.track(p);};
  for(int x=30;x<=35;++x)wire({x,10,3});
  for(int x=30;x<=34;++x)wire({x,x>=32?11:10,9});
  const auto edit=[&](glm::ivec3 p,B type){
    w.set(p,type);logic.notify_block_changed(p,type,0);
  };
  const auto signal=[&](glm::ivec3 p){return logic.wire_signal(p).value_or(0);};
  // Exact post-tick Java 26.4 seam fixture transposed by one chunk boundary.
  for(int t=0;t<18;++t){
    if(t==1){edit(flat_input,B::Copper_Cell);edit(step_input,B::Copper_Cell);}
    if(t==5)edit(cover,B::Stone);
    if(t==9)edit(cover,B::Air);
    if(t==13){edit(flat_input,B::Air);edit(step_input,B::Air);}
    logic.step(a);
    const bool on=t>=1&&t<13;
    check(signal(flat_before)==(on?14:0),"Java seam flat near",total,passed);
    check(signal(flat_after)==(on?13:0),"Java seam flat far",total,passed);
    check(signal(step_before)==(on?14:0),"Java seam step near",total,passed);
    check(signal(step_after)==(on&&(t<5||t>=9)?13:0),"Java seam step far",total,passed);
  }
  edit(flat_input,B::Copper_Cell);edit(step_input,B::Copper_Cell);logic.step(a);
  check(signal(flat_after)==13&&signal(step_after)==13,"seam ready before streaming",total,passed);
  w.loaded_chunks.erase({1,0,0});w.writes.clear();
  edit(flat_input,B::Air);edit(step_input,B::Air);logic.step(a);
  check(std::none_of(w.writes.begin(),w.writes.end(),[](const auto& p){return p[0]>=32;}),
        "unloaded side receives no block writes",total,passed);
  w.loaded_chunks.insert({1,0,0});logic.step(a);
  check(signal(flat_after)==0&&signal(step_after)==0,"reloaded side forgets power removed while absent",total,passed);
  edit(flat_input,B::Copper_Cell);edit(step_input,B::Copper_Cell);logic.step(a);
  check(signal(flat_after)==13&&signal(step_after)==13,"new power reaches both reloaded paths",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};Logic_Manager logic;
  const glm::ivec3 watch{31,10,4},observer{32,10,4};
  w.set(watch,B::Stone);w.set(observer,B::Observer,3);
  logic.track(observer);auto a=w.access();
  const auto ticks=[&](int n){
    int high=0;
    while(n-->0){logic.step(a);high+=(w.blocks[key(observer)].second&Block_Meta::active_bit)!=0;}
    return high;
  };
  ticks(1);
  w.set(watch,B::Dirt);logic.notify_block_changed(watch,B::Dirt,0);
  check(ticks(14)==2,"observer seam recognizes real block change",total,passed);
  w.loaded_chunks.erase({0,0,0});
  check(ticks(30)==0,"observer seam does not treat unavailable input as air",total,passed);
  w.loaded_chunks.insert({0,0,0});
  check(ticks(14)==0,"same observed state after chunk reload creates no pulse",total,passed);
  w.set(watch,B::Stone);logic.notify_block_changed(watch,B::Stone,0);
  check(ticks(14)==2,"observer remains armed after the seam reload",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  const glm::ivec3 note{3,10,3},sensor{7,10,3},a0{2,10,3},b0{3,10,2},cover{3,11,3};
  w.set(note,B::Copper_Resonator);w.set(sensor,B::Echo_Sensor);
  logic.track(note);logic.track(sensor);auto world=w.access();
  int notes=0;world.play_resonator=[&](glm::ivec3,unsigned){++notes;};
  auto set=[&](glm::ivec3 p,B t){w.set(p,t);logic.notify_block_changed(p,t,0);};
  auto pulse=[&]{set(a0,B::Copper_Cell);set(a0,B::Air);};
  auto ticks=[&](int n){while(n-->0)logic.step(world);};
  ticks(1);pulse();
  std::stringstream saved;logic.save(saved);Logic_Manager copy;
  check(saved.str().starts_with("OC_COPPER 17 ")&&copy.load(saved),
        "direct resonator snapshot and pending edges survive save",total,passed);
  logic=std::move(copy);ticks(9);
  check(notes==1&&Echo_Sensor::output(w.blocks[key(sensor)].second)>0,
        "same-tick direct pulse plays and generates echo after the source is gone",total,passed);
  ticks(50);set(b0,B::Copper_Cell);ticks(9);
  check(notes==2&&Echo_Sensor::output(w.blocks[key(sensor)].second)>0,"ordinary held input plays once",total,passed);
  ticks(50);pulse();ticks(9);
  check(notes==2&&w.blocks[key(sensor)].second==0,"secondary held feed suppresses duplicate short note",total,passed);
  set(b0,B::Air);set(cover,B::Stone);ticks(1);pulse();ticks(9);
  check(notes==2&&w.blocks[key(sensor)].second==0,"covered short pulse cannot produce a playback or echo",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  const glm::ivec3 a0{3,10,3},b0{3,10,10},a1{2,10,3},b1{2,10,10},b2{3,10,11};
  w.set(a0,B::Copper_Dropper);w.set(b0,B::Copper_Dropper);
  logic.track(a0);logic.track(b0);auto access=w.access();
  int tick=-1;
  std::vector<int> firesA,firesB;
  access.fire_actuator=[&](glm::ivec3 p,B,uint8_t){
   if(p==a0)firesA.push_back(tick);else if(p==b0)firesB.push_back(tick);
   return true;
  };
  logic.step(access);
  auto power=[&](glm::ivec3 p,bool on){
    const auto t=on?B::Copper_Cell:B::Air;w.set(p,t);logic.notify_block_changed(p,t,0);
  };
  const auto resume=[&](){
   std::stringstream snapshot;logic.save(snapshot);
   Logic_Manager loaded;if(!loaded.load(snapshot))return false;
   logic=std::move(loaded);return true;
  };
  power(a1,true);power(a1,false);power(b1,true);
  check(resume(),"direct actuator journal and face snapshot survive save before tick 0",total,passed);
  for(tick=0;tick<18;++tick){
   logic.step(access);
   if(tick==2)check(resume(),"pending actuator delay survives save after tick 2",total,passed);
  }
  check(firesA==std::vector<int>{4}&&firesB==std::vector<int>{4},
        "both short and sustained direct inputs fire exactly at tick four",total,passed);
  power(b2,true);power(b2,false);
  for(;tick<28;++tick)logic.step(access);
  check(firesB==std::vector<int>{4},"held source masks a second independent brief edge",total,passed);
  power(b1,false);
  for(;tick<31;++tick)logic.step(access);
  power(b1,true);power(b1,false);
  for(;tick<45;++tick){
   if(tick==32||tick==35){power(b1,true);power(b1,false);}
   logic.step(access);
  }
  check(firesB==std::vector<int>{4,35},"the next edge fires after release; pulses while queued do not stack",total,passed);

  const glm::ivec3 above=a0+glm::ivec3(1,1,0),update=a0+glm::ivec3(0,0,1);
  power(above,true);
  for(;tick<50;++tick)logic.step(access);
  check(firesA==std::vector<int>{4},"QC-only change does not wake an actuator",total,passed);
  w.set(update,B::Stone);logic.notify_block_changed(update,B::Stone,0);
  for(;tick<60;++tick)logic.step(access);
  check(firesA==std::vector<int>{4,54},"an actual adjacent change wakes the existing QC-fed actuator",total,passed);
  power(a1,true);power(a1,false);
  for(;tick<70;++tick)logic.step(access);
  check(firesA==std::vector<int>{4,54},"latched QC input suppresses brief direct edge",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;auto a=w.access();
  const glm::ivec3 dispenser{7,10,3},dropper{7,10,9},left{-1,0,0};
  w.set(dispenser,B::Copper_Dispenser);w.set(dropper,B::Copper_Dropper);
  std::stringstream old;
  old<<"OC_COPPER 17 0 0 0\nN 7 10 3\nN 7 10 9\n"
     <<"S 7 10 3 "<<unsigned(B::Copper_Dispenser)<<" 0 0 0 0 0 0 0 0\n"
     <<"S 7 10 9 "<<unsigned(B::Copper_Dropper)<<" 0 0 0 0 0 0 0 0\nEND\n";
  check(logic.load(old),"older actuator snapshots with no face mask remain readable",total,passed);
  logic.step(a); // first resident step seeds the missing input mask
  int tick=-1;std::vector<int> at_dispenser,at_dropper;
  a.fire_actuator=[&](glm::ivec3 p,B type,uint8_t){
   if(p==dispenser&&type==B::Copper_Dispenser)at_dispenser.push_back(tick);
   if(p==dropper&&type==B::Copper_Dropper)at_dropper.push_back(tick);
   return true;
  };
  auto pulse=[&](glm::ivec3 src){
   w.set(src,B::Copper_Cell);logic.notify_block_changed(src,B::Copper_Cell,0);
   w.set(src,B::Air);logic.notify_block_changed(src,B::Air,0);
  };
  for(tick=0;tick<12;++tick){
   if(tick==0||tick==2)pulse(dispenser+left);
   if(tick==0||tick==4)pulse(dropper+left);
   logic.step(a);
  }
  check(at_dispenser==std::vector<int>{4},"Java trace: dispenser fires once at four; second pulse while queued is ignored",total,passed);
  check(at_dropper==std::vector<int>{4},"Java trace: dropper ignores a second pulse delivered before the due action",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;auto a=w.access();
  const glm::ivec3 during{9,10,3},alone{9,10,10},after{13,10,7};
  for(const auto p:{during,alone,after}){w.set(p,B::Copper_Dropper);logic.track(p);}
  int tick=-1;std::vector<std::pair<glm::ivec3,int>> fires;
  a.fire_actuator=[&](glm::ivec3 p,B,uint8_t){fires.emplace_back(p,tick);return true;};
  logic.step(a); // devices already present when NC arrives
  auto edit=[&](glm::ivec3 p,B t){w.set(p,t);logic.notify_block_changed(p,t,0,a);};
  const auto pulse_at=[&](glm::ivec3 p,bool engage_during,bool engage_after){
   const auto src=p+glm::ivec3(1,1,0),touch=p+glm::ivec3(0,0,1);
   edit(src,B::Copper_Cell);
   if(engage_during)edit(touch,B::Stone);
   edit(src,B::Air);
   if(engage_after)edit(touch,B::Stone);
  };
  pulse_at(during,true,false);pulse_at(alone,false,false);pulse_at(after,false,true);
  std::stringstream saved;logic.save(saved);Logic_Manager restored;
  const bool reload=saved.str().starts_with("OC_COPPER 19 ")&&restored.load(saved);
  check(reload,"QC seen during actual NC is preserved before the first tick",total,passed);
  if(reload)logic=std::move(restored);
  for(tick=0;tick<16;++tick)logic.step(a);
  check(fires==std::vector<std::pair<glm::ivec3,int>>{{during,4}},
        "Java timing: only an actual adjacent update DURING the brief QC pulse schedules a transfer",total,passed);
  const auto from=after+glm::ivec3(1,1,0),side=after+glm::ivec3(0,0,-1);
  edit(from,B::Copper_Cell);edit(side,B::Stone);
  for(;tick<24;++tick)logic.step(a);
  edit(side,B::Air);edit(side,B::Stone);
  for(;tick<30;++tick)logic.step(a);
  check(fires==std::vector<std::pair<glm::ivec3,int>>{{during,4},{after,20}},
        "positive QC snapshots do not duplicate action under continuous supply",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;auto a=w.access();
  const glm::ivec3 lamp1{9,10,3},lamp2{9,10,10};
  const glm::ivec3 l1s{8,10,3},l2s{8,10,10},l2extra{9,10,11};
  for(const auto p:{lamp1,lamp2}){w.set(p,B::Copper_Lamp);logic.track(p);}
  logic.step(a);
  const auto edit=[&](glm::ivec3 pos,bool on){
   const auto t=on?B::Copper_Cell:B::Air;
   w.set(pos,t);
   logic.notify_block_changed(pos,t,0,a);
  };
  const auto pulse=[&](glm::ivec3 pos){edit(pos,true);edit(pos,false);};
  bool overlap=true,held=true,second=true;
  for(int tick=0;tick<27;++tick){
   if(tick==0){
    pulse(l1s);edit(l2s,true);
    std::stringstream before;logic.save(before);Logic_Manager reloaded;
    const bool read=before.str().starts_with("OC_COPPER 20 ")&&reloaded.load(before);
    check(read,"a brief lamp front survives saving before its next tick",total,passed);
    if(read)logic=std::move(reloaded);
   }
   if(tick==2){pulse(l1s);pulse(l2extra);}
   if(tick==8)edit(l2s,false);
   if(tick==9)pulse(l2extra);
   if(tick==17)pulse(l2s);
   logic.step(a);
   const auto lit=[&](glm::ivec3 p){return w.blocks[key(p)].first==B::Copper_Lamp_On;};
   overlap&=lit(lamp1)==(tick<4);
   if(tick<17)held&=lit(lamp2)==(tick<12);
   else second&=lit(lamp2)==(tick<21);
  }
  check(overlap,"Java lamp: two brief inputs keep the original tick-four deadline",total,passed);
  check(held,"Java lamp: a brief alternate input cannot move the pending turn-off",total,passed);
  check(second,"Java lamp: an isolated post-deadline pulse lights it again for four ticks",total,passed);
  std::stringstream v9;v9<<"OC_COPPER 9 1 0 0\nN 9 10 3\nD 9 10 3 2 "
                       <<unsigned(B::Copper_Lamp)<<" 0 0\nEND\n";
  Logic_Manager old;const bool ok=old.load(v9);
  w.set(lamp1,B::Copper_Lamp_On);
  old.step(a);const bool until=w.blocks[key(lamp1)].first==B::Copper_Lamp_On;
  old.step(a);const bool off=w.blocks[key(lamp1)].first==B::Copper_Lamp;
  check(ok&&until&&off,"legacy v9 lamp off delay still restores without a power snapshot",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto a=w.access();
  struct Wire_Case{int x0,z,n,gap;};
  const std::array cases{Wire_Case{8,3,1,0},Wire_Case{29,10,5,0},Wire_Case{8,7,5,3},
                         Wire_Case{8,15,15,0},Wire_Case{8,19,16,0}};
  for(const auto& c:cases){
   for(int i=1;i<=c.n;++i){
    const glm::ivec3 p{c.x0+i,10,c.z};w.set(p+glm::ivec3(0,-1,0),B::Stone);
    if(i!=c.gap){w.set(p,B::Copper_Wire);logic.track(p);}
   }
   const glm::ivec3 lp{c.x0+c.n+1,10,c.z};w.set(lp,B::Copper_Lamp);logic.track(lp);
  }
  logic.step(a);
  std::array<bool,cases.size()> matches;matches.fill(true);
  bool quiet_wires=true;
  for(int tick=0;tick<22;++tick){
   if(tick==0||tick==10)for(const auto& c:cases){
    const glm::ivec3 src{c.x0,10,c.z};
    w.set(src,B::Copper_Cell);logic.notify_block_changed(src,B::Copper_Cell,0,a);
    w.set(src,B::Air);logic.notify_block_changed(src,B::Air,0,a);
   }
   if(tick==0){
    std::stringstream pending;logic.save(pending);Logic_Manager restored;
    const bool resumed=restored.load(pending);
    check(resumed,"captured lamp-side wire delivery survives saving after the source disappeared",total,passed);
    if(resumed)logic=std::move(restored);
   }
   logic.step(a);
   for(size_t i=0;i<cases.size();++i){
    const auto& c=cases[i];const glm::ivec3 lp{c.x0+c.n+1,10,c.z};
    const bool lit=w.blocks[key(lp)].first==B::Copper_Lamp_On;
    matches[i]&=lit==(!c.gap&&c.n<=15&&(tick<4||(tick>=10&&tick<14)));
    for(int off=1;off<=c.n;++off)
     quiet_wires&=logic.wire_signal({c.x0+off,10,c.z}).value_or(0)==0;
   }
  }
  check(matches[0],"Java lamp sees brief source via one wire",total,passed);
  check(matches[1],"Java lamp sees brief source via five wires, including a chunk seam",total,passed);
  check(matches[2],"a gap blocks a brief wire pulse",total,passed);
  check(matches[3]&&matches[4],"brief wire pulse obeys the fifteen-cell attenuation limit",total,passed);
  check(quiet_wires,"brief source journal never publishes stale steady wire power",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto a=w.access();
  const glm::ivec3 dropper{35,10,3},bulb{35,10,10},note{35,10,7},sensor{36,11,8};
  int tick=-1;std::vector<int> transfers,notes;
  a.fire_actuator=[&](glm::ivec3 p,B,uint8_t){if(p==dropper)transfers.push_back(tick);return true;};
  a.play_resonator=[&](glm::ivec3 p,unsigned){if(p==note)notes.push_back(tick);};
  w.set(sensor,B::Echo_Sensor);logic.track(sensor);
  w.set(dropper,B::Copper_Dropper);w.set(bulb,B::Memory_Lantern);w.set(note,B::Copper_Resonator);
  for(const auto end:{dropper,bulb,note}){
   logic.track(end);
   for(int x=30;x<=34;++x){
    const glm::ivec3 p{x,10,end.z};w.set(p+glm::ivec3(0,-1,0),B::Stone);
    w.set(p,B::Copper_Wire);logic.track(p);
   }
  }
  logic.step(a);
  auto pulse=[&](int z){
   const glm::ivec3 src{29,10,z};
   w.set(src,B::Copper_Cell);logic.notify_block_changed(src,B::Copper_Cell,0,a);
   w.set(src,B::Air);logic.notify_block_changed(src,B::Air,0,a);
  };
  bool bulb_trace=true,heard_first=false;
  for(tick=0;tick<50;++tick){
   if(tick==0||tick==12){pulse(3);pulse(7);pulse(10);}
   logic.step(a);
   bulb_trace&=(w.blocks[key(bulb)].first==B::Memory_Lantern_On)==(tick<12);
   if(tick==4)heard_first=Echo_Sensor::output(w.blocks[key(sensor)].second)>0;
  }
  check(transfers==std::vector<int>{4,16},"dropper accepts successive short wire pulses and keeps delay four",total,passed);
  check(bulb_trace,"memory lantern flips once per short wire pulse",total,passed);
  check(notes==std::vector<int>{0,12}&&heard_first,"resonator plays twice and echo confirms the first wire pulse",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto a=w.access();
  constexpr auto wooden=static_cast<B>(302);
  struct Control {int z; B off,on;uint8_t off_meta,on_meta;};
  const std::array cases{Control{3,B::Lever,B::Lever_On,3,3},
                         Control{8,B::Button,B::Button_Pressed,3,3},
                         Control{13,wooden,wooden,3,uint8_t(3|Block_Meta::active_bit)}};
  for(const auto& c:cases){
   const glm::ivec3 p{29,10,c.z};w.set(p+glm::ivec3(0,-1,0),B::Stone);w.set(p,c.off,c.off_meta);logic.track(p);
   const glm::ivec3 lamp{35,10,c.z};w.set(lamp,B::Copper_Lamp);logic.track(lamp);
   for(int x=30;x<35;++x){
    const glm::ivec3 q{x,10,c.z};w.set(q+glm::ivec3(0,-1,0),B::Stone);w.set(q,B::Copper_Wire);logic.track(q);
   }
  }
  logic.step(a);
  std::array<bool,3> matches{true,true,true};
  for(int tick=0;tick<22;++tick){
   if(tick==0||tick==10)for(const auto& c:cases){
    const glm::ivec3 p{29,10,c.z};
    w.set(p,c.on,c.on_meta);logic.notify_block_changed(p,c.on,c.on_meta,a);
    w.set(p,c.off,c.off_meta);logic.notify_block_changed(p,c.off,c.off_meta,a);
   }
   logic.step(a);
   for(size_t i=0;i<cases.size();++i){
    const auto& c=cases[i];
    matches[i]&=(w.blocks[key({35,10,c.z})].first==B::Copper_Lamp_On)==
               (tick<4||(tick>=10&&tick<14));
   }
  }
  check(matches[0],"Java lever state: a sub-tick pulse reaches the lamp through five wires",total,passed);
  check(matches[1],"Java stone button state: a sub-tick pulse reaches the lamp through five wires",total,passed);
  check(matches[2],"variant button with metadata-only state uses the same direct wire rule",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto a=w.access();
  for(int z:{3,7,10,17}){
   const glm::ivec3 bulb{35,10,z};w.set(bulb,B::Memory_Lantern);logic.track(bulb);
   for(int x=30;x<35;++x){
    const glm::ivec3 q{x,10,z};w.set(q+glm::ivec3(0,-1,0),B::Stone);
    w.set(q,B::Copper_Wire);logic.track(q);
   }
  }
  logic.step(a);
  const auto edit=[&](glm::ivec3 p,B t){w.set(p,t);logic.notify_block_changed(p,t,0,a);};
  const auto pulse=[&](int z){const glm::ivec3 p{29,10,z};edit(p,B::Copper_Cell);edit(p,B::Air);};
  const glm::ivec3 independent{35,10,11},same_wire{33,10,18};
  bool twice=true,once=true,held_direct=true,held_wire=true;
  for(int tick=0;tick<20;++tick){
   if(tick==0){pulse(3);pulse(3);pulse(7);edit(independent,B::Copper_Cell);edit(same_wire,B::Copper_Cell);}
   if(tick==3){pulse(10);pulse(10);pulse(17);pulse(17);}
   if(tick==8){edit(independent,B::Air);edit(same_wire,B::Air);}
   if(tick==10){pulse(3);pulse(7);pulse(10);pulse(17);}
   logic.step(a);
   const auto lit=[&](int z){return w.blocks[key({35,10,z})].first==B::Memory_Lantern_On;};
   twice&=lit(3)==(tick>=10);once&=lit(7)==(tick<10);
   held_direct&=lit(10)==(tick<10);held_wire&=lit(17)==(tick<10);
  }
  check(twice,"Java bulb: two short pulses in the same tick toggle twice",total,passed);
  check(once,"a single short pulse still toggles once",total,passed);
  check(held_direct,"continuous direct power masks both short wire pulses",total,passed);
  check(held_wire,"another source holding the same wire masks both pulses",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};Logic_Manager logic;auto a=w.access();
  uint64_t resident_version=1;
  std::map<K,uint64_t> versions{{{0,0,0},1},{{1,0,0},1}};
  const auto mutation=[&](glm::ivec3 p,B t,uint8_t m=0){w.set(p,t,m);++versions[ck(p)];};
  const auto previous_write=a.write;
  a.write=[&](int x,int y,int z,B t,uint8_t m){previous_write(x,y,z,t,m);++versions[ck({x,y,z})];};
  a.wire_world_scope=&w;
  a.wire_resident_version=[&]{return resident_version;};
  a.wire_chunk_version=[&](glm::ivec3 c){
   const auto k=key(c);return w.loaded_chunks.count(k)?versions.at(k):uint64_t(0);
  };
  const glm::ivec3 source{31,10,6},wire{32,10,6},lamp{33,10,6};
  mutation(source,B::Copper_Cell);mutation(wire,B::Copper_Wire);
  mutation(wire+glm::ivec3(0,-1,0),B::Stone);mutation(lamp,B::Copper_Lamp);
  logic.track(wire);logic.track(lamp);
  const auto lit=[&]{return w.blocks[key(lamp)].first==B::Copper_Lamp_On;};
  for(int i=0;i<4;++i)logic.step(a);
  bool reused=true;
  for(int i=0;i<20;++i){logic.step(a);reused&=logic.wire_solves_last_step()==0;}
  check(reused&&lit()&&logic.wire_signal(wire)==15,"unchanged world reuses stable wire levels without re-solving",total,passed);
  mutation(source,B::Air); // provenance is in the chunk version, even without a neighbor callback
  logic.step(a);
  check(logic.wire_solves_last_step()==1&&lit()&&logic.wire_signal(wire)==0,
        "a metadata or block change in the source's neighboring chunk invalidates stable wire levels",total,passed);
  bool deadline_reuses=true;
  for(int i=0;i<4;++i){logic.step(a);deadline_reuses&=logic.wire_solves_last_step()==0;}
  check(deadline_reuses&&!lit(),"lamp timer fires even on ticks where wire propagation is reused",total,passed);
  mutation(source,B::Repeater_On,Block_Meta::facing_east);logic.step(a);
  const bool east=logic.wire_solves_last_step()==1&&logic.wire_signal(wire)==15;
  mutation(source,B::Repeater_On,Block_Meta::facing_west);logic.step(a);
  check(east&&logic.wire_solves_last_step()==1&&logic.wire_signal(wire)==0,
        "metadata-only rotation invalidates a directed source",total,passed);
  mutation(source,B::Copper_Cell);
  logic.step(a);logic.step(a);logic.step(a);
  check(lit(),"power restoration invalidates and recovers",total,passed);
  w.loaded_chunks.erase({0,0,0});++resident_version;
  logic.step(a);
  check(logic.wire_solves_last_step()==1&&logic.wire_signal(wire)==0,
        "stream-out of source-only chunk invalidates certificate although wire residency is unchanged",total,passed);
  mutation(source,B::Copper_Cell); // new visible incarnation with a reused block version
  versions[{0,0,0}]=1;
  w.loaded_chunks.insert({0,0,0});++resident_version;
  logic.step(a);
  check(logic.wire_solves_last_step()==1&&logic.wire_signal(wire)==15,
        "republished chunk with a reused content version solves again",total,passed);
  std::stringstream data;logic.save(data);Logic_Manager restored;
  const bool loaded=restored.load(data);
  restored.step(a);
  check(loaded&&restored.wire_solves_last_step()==1&&restored.wire_signal(wire)==15,
        "wire reuse is derived runtime state and never trusts a save without a first solve",total,passed);
  a.wire_world_scope=nullptr;restored.step(a);
  check(restored.wire_solves_last_step()==1,"unversioned worlds retain conservative full solves",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto a=w.access();
  const auto publish=[&](glm::ivec3 p,B t){
   w.set(p,t);logic.notify_block_changed(p,t,0,a);
  };
  const glm::ivec3 cell{31,10,6},lamp{35,10,6};
  publish(cell,B::Copper_Cell);
  for(int x=32;x<=35;++x){
   publish({x,9,6},B::Stone);
   if(x!=35)publish({x,10,6},B::Copper_Wire);
  }
  publish(lamp,B::Copper_Lamp);
  logic.step(a);
  check(logic.wire_signal({32,10,6})==15&&logic.wire_signal({34,10,6})==13&&
        w.blocks[key(lamp)].first==B::Copper_Lamp_On,
        "published wiring and lamp are active the first tick without discovery scan",total,passed);
  const auto count=logic.tracked_count();
  logic.notify_block_changed({36,10,10}); // no actual block snapshot
  check(logic.tracked_count()==count,"an unknown notification does not invent a wire node",total,passed);
  publish({33,10,6},B::Copper_Wire);logic.step(a);
  check(logic.tracked_count()==count,"publishing an existing node does not duplicate it",total,passed);
  publish({33,10,6},B::Air);
  for(int i=0;i<6;++i)logic.step(a);
  check(logic.tracked_count()+1==count&&logic.wire_signal({34,10,6})==0&&w.blocks[key(lamp)].first==B::Copper_Lamp,
        "removing a just-published node clears its wire effect and registry entry",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;auto a=w.access();
  uint64_t edits=1;
  const glm::ivec3 daylight{5,10,5},node{12,10,12};
  w.set(daylight,B::Copper_Daylight);w.set(node,B::Copper_Wire);
  logic.track(daylight);logic.track(node);
  a.wire_world_scope=&w;
  a.wire_resident_version=[] {return uint64_t(1);};
  a.wire_chunk_version=[&](glm::ivec3 c){return c==glm::ivec3(0)?edits:uint64_t(0);};
  auto original_write=a.write;
  a.write=[&](int x,int y,int z,B t,uint8_t m){original_write(x,y,z,t,m);++edits;};
  bool now_publish=false,seen=false;
  a.daylight_signal=[&](glm::ivec3,bool){
   if(now_publish&&!seen){
     // Same known key, after the first classification of the tick.
     w.set(node,B::Observer);++edits;seen=true;
   }
   return 0;
  };
  for(int i=0;i<20;++i)logic.step(a);
  now_publish=true;logic.step(a);
  std::ostringstream out;logic.save(out);
  check(seen&&out.str().find("\nQ 12 10 12 ")!=std::string::npos,
        "a changed chunk invalidates an empty observer phase within the same tick",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto a=w.access();
  const auto edit=[&](glm::ivec3 p,B t,uint8_t m){
   const auto old=w.blocks[key(p)];w.set(p,t,m);
   [&]<class Logic>(Logic& l){
    if constexpr(requires{l.notify_block_changed(p,t,m,a,old);})l.notify_block_changed(p,t,m,a,old);
    else l.notify_block_changed(p,t,m,a);
   }(logic);
  };
  for(int z:{3,7,10}){
   edit({29,10,z},z==7?B::Button:B::Lever,3);edit({35,10,z},B::Memory_Lantern,0);
   for(int x=30;x<35;++x){edit({x,9,z},B::Stone,0);edit({x,10,z},B::Copper_Wire,0);}
  }
  logic.step(a);
  const auto pulse=[&](int z){
   const glm::ivec3 p{29,10,z};
   edit(p,z==7?B::Button_Pressed:B::Lever_On,3);
   edit(p,z==7?B::Button:B::Lever,3);
  };
  const auto lit=[&](int z){return w.blocks[key({35,10,z})].first==B::Memory_Lantern_On;};
  pulse(3);pulse(3);pulse(7);pulse(7);pulse(10);logic.step(a);
  check(!lit(3)&&!lit(7)&&lit(10),"Java line: lever and button double pulses toggle twice; single control toggles once",total,passed);
  pulse(3);pulse(7);pulse(10);logic.step(a);
  check(lit(3)&&lit(7)&&!lit(10),"subsequent single lever and button pulses re-arm after double pulses",total,passed);
  edit({29,10,3},B::Lever_On,3);logic.step(a);
  edit({29,10,3},B::Lever_On,4);logic.step(a);
  check(!lit(3),"a metadata edit on an already powered lever cannot invent a falling edge",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;auto a=w.access();
  const auto place=[&](glm::ivec3 p,B t){
   const auto old=w.blocks[key(p)];w.set(p,t);
   logic.notify_block_changed(p,t,0,a,old);
  };
  const auto source=[&](int z){return glm::ivec3(12,10,z);};
  const auto bulb=[&](int z){return glm::ivec3(13,10,z);};
  const auto pulse=[&](int z){place(source(z),B::Copper_Cell);place(source(z),B::Air);};
  const auto lit=[&](int z){return w.blocks[key(bulb(z))].first==B::Memory_Lantern_On;};
  place(bulb(7),B::Memory_Lantern);place(bulb(10),B::Memory_Lantern);
  logic.step(a);
  place(bulb(3),B::Memory_Lantern);pulse(3);
  pulse(7);place(bulb(7),B::Air);place(bulb(7),B::Memory_Lantern);
  pulse(10);
  place(source(13),B::Copper_Cell);place(bulb(13),B::Memory_Lantern);place(source(13),B::Air);
  std::stringstream pending;logic.save(pending);Logic_Manager restored;
  const bool saved=restored.load(pending);if(saved)logic=std::move(restored);
  check(saved,"fresh receiver and its queued inputs can be checkpointed before the first tick",total,passed);
  logic.step(a);
  check(lit(3),"freshly placed bulb receives a short pulse in the same tick",total,passed);
  check(!lit(7),"replacement bulb doesn't inherit the old occupant's pending pulse",total,passed);
  check(lit(10),"same tick unaffected bulb control still receives its pulse",total,passed);
  check(lit(13),"fresh bulb placed against an already lit source sees that source before it disappears",total,passed);
  pulse(7);logic.step(a);
  check(lit(7),"replacement bulb receives new pulses normally",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;auto a=w.access();
  const auto edit=[&](glm::ivec3 p,B t){
   const auto old=w.blocks[key(p)];w.set(p,t);
   logic.notify_block_changed(p,t,0,a,old);
  };
  const auto dropper=[](int z){return glm::ivec3(13,10,z);};
  const auto cell=[](int z){return glm::ivec3(12,10,z);};
  const auto pulse=[&](int z){edit(cell(z),B::Copper_Cell);edit(cell(z),B::Air);};
  edit(dropper(7),B::Copper_Dropper);edit(dropper(13),B::Copper_Dropper);
  logic.step(a);
  int tick=-1;std::map<int,std::vector<int>> fires;
  a.fire_actuator=[&](glm::ivec3 p,B t,uint8_t){if(t==B::Copper_Dropper)fires[p.z].push_back(tick);return true;};
  for(tick=0;tick<19;++tick){
   if(tick==0){
    edit(dropper(3),B::Copper_Dropper);pulse(3);pulse(7);pulse(13);
    edit(cell(10),B::Copper_Cell);edit(dropper(10),B::Copper_Dropper);edit(cell(10),B::Air);
    edit(cell(17),B::Copper_Cell);edit(dropper(17),B::Copper_Dropper);
   }
   if(tick==1){edit(dropper(7),B::Air);edit(dropper(7),B::Copper_Dropper);}
   if(tick==8)edit({13,10,16},B::Stone);
   logic.step(a);
  }
  check(fires[3]==std::vector<int>{4},"fresh dropper sees an edge delivered after placement in the same tick",total,passed);
  check(fires[7]==std::vector<int>{4},"Java same-type dropper replacement preserves the already queued action",total,passed);
  check(fires[10].empty(),"placing a dropper against a source removed before first tick does not generate rising edge",total,passed);
  check(fires[13]==std::vector<int>{4},"settled dropper control fires at unchanged deadline",total,passed);
  check(fires[17]==std::vector<int>{12},"already-powered new dropper waits for a real neighbor update",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};
  Logic_Manager logic;auto a=w.access();
  const auto edit=[&](glm::ivec3 p,B t){
   const auto old=w.blocks[key(p)];w.set(p,t);
   logic.notify_block_changed(p,t,0,a,old);
  };
  const auto machine=[](int z){return glm::ivec3(13,10,z);};
  for(int z:{3,7,11})edit(machine(z),B::Copper_Dropper);
  logic.step(a);
  int tick=-1;std::map<int,std::vector<int>> fires;
  a.fire_actuator=[&](glm::ivec3 p,B t,uint8_t){if(t==B::Copper_Dropper)fires[p.z].push_back(tick);return true;};
  const auto pulse=[&](int z){
   const glm::ivec3 src{12,10,z};edit(src,B::Copper_Cell);edit(src,B::Air);
  };
  bool saved_empty=false;
  for(tick=0;tick<12;++tick){
   if(tick==0)for(int z:{3,7,11})pulse(z);
   if(tick==1)for(int z:{3,7})edit(machine(z),B::Air);
   if(tick==2)edit(machine(3),B::Copper_Dropper);
   if(tick==6)edit(machine(7),B::Copper_Dropper);
   logic.step(a);
   if(tick==1){
    std::stringstream pending;logic.save(pending);Logic_Manager restored;
    saved_empty=restored.load(pending);
    if(saved_empty)logic=std::move(restored);
   }
  }
  check(saved_empty&&fires[3]==std::vector<int>{4},"Java queue: returning same dropper after an empty tick retains its original due tick, even through a snapshot",total,passed);
  check(fires[7].empty(),"a dropper installed after the old due tick does not inherit an expired action",total,passed);
  check(fires[11]==std::vector<int>{4},"an unchanged dropper still fires exactly once",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{1,0,0}};Logic_Manager logic;auto a=w.access();
  const glm::ivec3 source{31,10,6},wire{32,10,6},lamp{33,10,6};
  w.set(source,B::Copper_Cell);w.set(wire,B::Copper_Wire);w.set(lamp,B::Copper_Lamp);
  w.set(wire+glm::ivec3(0,-1,0),B::Stone);
  logic.track(wire);logic.track(lamp);
  size_t resident_reads=0;
  a.resident_type=[&](int x,int y,int z){
   ++resident_reads;const glm::ivec3 p{x,y,z};
   if(!w.loaded_chunks.count(ck(p)))return B::Air;
   const auto it=w.blocks.find(key(p));return it==w.blocks.end()?B::Air:it->second.first;
  };
  a.resident_meta=[&](int x,int y,int z){
   const glm::ivec3 p{x,y,z};if(!w.loaded_chunks.count(ck(p)))return uint8_t(0);
   const auto it=w.blocks.find(key(p));return it==w.blocks.end()?uint8_t(0):it->second.second;
  };
  logic.step(a);
  const auto lit=[&]{return w.blocks[key(lamp)].first==B::Copper_Lamp_On;};
  check(resident_reads>0&&logic.wire_signal(wire)==0&&!lit(),
        "resident-only reads do not sample a stored or procedural source in an unpublished chunk",total,passed);
  w.loaded_chunks.insert(ck(source));logic.step(a);
  check(logic.wire_signal(wire)==15&&lit(),"resident-only reads see the source immediately after publication",total,passed);
  w.loaded_chunks.erase(ck(source));
  for(int i=0;i<6;++i)logic.step(a);
  check(logic.wire_signal(wire)==0&&!lit(),"resident-only reads see air again after the source chunk leaves",total,passed);
 }
 {
  using B=Block_Types;
  // Lever on the top of a block, outputs one level below the lever.
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto a=w.access();
  auto node=[&](glm::ivec3 p,B t,uint8_t m=0){w.set(p,t,m);logic.track(p);};
  for(int z:{2,6,10,14,18,22,26,30}){
   node({31,11,z},B::Lever,3);w.set({31,10,z},z==18?B(260):B::Stone);
   if(z==6||z==10||z==18||z==26){
    node({32,10,z},B::Copper_Wire);w.set({32,9,z},B::Stone);
    node({33,10,z},z==10?B::Repeater:B::Memory_Lantern,Block_Meta::facing_east);
    w.set({33,9,z},B::Stone);
   }else if(z==22){
    w.set({32,10,z},B::Stone);node({33,10,z},B::Memory_Lantern);
   }else if(z==30){
    node({32,10,z},B::Repeater,Block_Meta::facing_east);w.set({32,9,z},B::Stone);
   }else node({32,10,z},B::Memory_Lantern);
  }
  logic.step(a);
  auto pulse=[&](int z){
   const glm::ivec3 p{31,11,z};
   logic.interact(a,p);logic.interact(a,p);
  };
  for(int z:{2,6,10,14,18,22,26,30})pulse(z);
  pulse(14);pulse(26);
  auto lit=[&](int x,int z){return w.blocks[key({x,10,z})].first==B::Memory_Lantern_On;};
  logic.step(a);
  check(lit(32,2),"short lever pulse through attachment block",total,passed);
  check(lit(33,6),"short lever pulse seeds wire from strongly powered support",total,passed);
  check(!lit(32,14)&&!lit(33,26),"double support pulse toggles each bulb twice",total,passed);
  check(!lit(33,18)&&!lit(33,22),"glass and a second solid stop short support pulses",total,passed);
  bool timing=true;
  for(int tick=1;tick<=5;++tick){
   logic.step(a);
   for(auto p:{glm::ivec3{33,10,10},glm::ivec3{32,10,30}})
    timing&=(w.blocks[key(p)].first==B::Repeater_On)==(tick==2||tick==3);
  }
  check(timing,"direct and wired support pulses keep repeater delay and duration",total,passed);
  pulse(14);pulse(26);logic.step(a);
  check(lit(32,14)&&lit(33,26),"single pulse re-arms both double-pulse controls",total,passed);
 }
 {
  using B=Block_Types;
  for(auto source:{B::Button,B(302),B::Signal_Chest}){
   World w;w.loaded_chunks={{0,0,0}};
   Logic_Manager logic;auto a=w.access();
   const glm::ivec3 control{8,11,8},support{8,10,8},wire{9,10,8},bulb{10,10,8};
   w.set(control,source,source==B::Signal_Chest?0:3);w.set(support,B::Stone);
   w.set(wire,B::Copper_Wire);w.set({9,9,8},B::Stone);w.set(bulb,B::Memory_Lantern);
   logic.track(wire);logic.track(bulb);logic.step(a);
   if(source==B::Signal_Chest){
    logic.open_signal_chest(a,control);logic.open_signal_chest(a,std::nullopt);
   }else{
    logic.interact(a,control);
    const auto prev=w.blocks.at(key(control));
    w.set(control,B::Air);logic.notify_block_changed(control,B::Air,0,a,prev);
   }
   std::ostringstream out;logic.save(out);
   Logic_Manager restored;std::istringstream in(out.str());
   bool ok=restored.load(in);
   restored.step(a);
   check(ok&&w.blocks[key(bulb)].first==B::Memory_Lantern_On,"support pulse survives save and reload for buttons and chest",total,passed);
  }

 }
 {
  using B=Block_Types;
  // Remove the activated source before step. A level N pulse must light
  // the bulb at the end of N wires but cannot cross the (N+1)th wire.
  for(auto type:{B::Signal_Target,B::Copper_Daylight,B::Record_Player}){
   World w;w.loaded_chunks={{0,0,0},{1,0,0}};
   Logic_Manager logic;auto a=w.access();
   const int level=type==B::Record_Player?15:type==B::Signal_Target?2:5;
   for(int z:{5,11}){
    const glm::ivec3 source{30,10,z};
    w.set(source,type);
    const int length=level+(z==11);
    for(int dx=1;dx<=length;++dx){
     const glm::ivec3 q{30+dx,10,z};
     w.set(q,B::Copper_Wire);w.set({q.x,9,z},B::Stone);logic.track(q);
    }
    const glm::ivec3 end{31+length,10,z};
    w.set(end,B::Memory_Lantern);logic.track(end);
   }
   logic.step(a);
   for(int z:{5,11}){
    const glm::ivec3 source{30,10,z};
    if(type==B::Signal_Target)logic.hit_signal_target(a,source,level,true);
    else{
     const auto prev=w.blocks.at(key(source));
     const uint8_t meta=type==B::Record_Player?Record_Player::playing_bit|Record_Player::filled_bit:level;
     w.set(source,type,meta);logic.notify_block_changed(source,type,meta,a,prev);
    }
    const auto prev=w.blocks.at(key(source));
    w.set(source,B::Air);logic.notify_block_changed(source,B::Air,0,a,prev);
   }
   logic.step(a);
   check(w.blocks[key({31+level,10,5})].first==B::Memory_Lantern_On&&
         w.blocks[key({32+level,10,11})].first==B::Memory_Lantern,
         "sub-tick target, daylight and player signals stop exactly at their wire range",total,passed);
  }
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};auto a=w.access();
  Logic_Manager logic;
  std::vector<int> notes;
  a.play_resonator=[&](glm::ivec3 p,unsigned){notes.push_back(p.x);};
  for(auto t:{B::Bell,B::Memory_Lantern,B::Signal_Target,B::Echo_Sensor,B::Copper_Resonator}){
   uint8_t meta=255;
   check(Logic_Manager::is_node(t)&&Logic_Manager::placement(t,a,{5,5,5},{5,4,5},2,meta)&&!meta,
         "player can place unpowered logic device",total,passed);
  }
  auto edit=[&](glm::ivec3 p,B t){
   const auto prev=w.blocks[key(p)];w.set(p,t);logic.notify_block_changed(p,t,0,a,prev);
  };
  for(int x:{5,38}){
   for(auto z:{5,12,19,26}){
    const glm::ivec3 p{x,5,z};
    w.set(p,z==5?B::Bell:z==12?B::Observer:z==19?B::Copper_Lamp:B::Copper_Resonator);
    logic.track(p);
   }
   w.set({x,6,5},B::Stone);
  }
  logic.step(a);
  for(int x:{38,5}){
   edit({x,5,11},B::Stone);edit({x,5,11},B::Air);
   for(int z:{5,19,26})edit({x-1,5,z},B::Copper_Cell);
  }
  std::stringstream save;logic.save(save);Logic_Manager restored;
  check(restored.load(save),"load ordered observer wakes and bell snapshots",total,passed);
  logic=std::move(restored);
  w.writes.clear();logic.step(a);
  check(notes==std::vector<int>{38,38,5,5},"bell and resonator replay cross-chunk source order",total,passed);
  auto order=[&](int z){
   std::vector<int> xs;for(auto k:w.writes)if(k[2]==z)xs.push_back(k[0]);return xs;
  };
  check(order(19)==std::vector<int>{38,5},"lamp journal preserves cross-chunk order",total,passed);
  w.writes.clear();logic.step(a);logic.step(a);
  check(order(12)==std::vector<int>{38,5},"observer pulses follow edit order through save, coalescing repeated edits",total,passed);
  check(notes.size()==4,"steady supply does not repeat bell",total,passed);
  edit({37,5,5},B::Air);edit({37,5,5},B::Copper_Cell);edit({37,5,5},B::Air);
  logic.step(a);
  check(notes.size()==5&&notes.back()==38,"covered bell accepts a sub-tick pulse",total,passed);
  check(logic.interact(a,{5,5,5})&&notes.size()==6,"manual bell works under power",total,passed);
 }
 {
  using B=Block_Types;
  bool all=Lectern::signal(Lectern::state(3,0,0,false))==0;
  for(size_t n=1;n<=Player_Book::max_pages;++n)for(size_t page=0;page<n;++page){
   auto m=Lectern::state(3,page,n,true);
   all&=Lectern::page_for(m,n)==page&&(m&3u)==3u&&bool(m&Lectern::pulse);
  }
  check(all,"lectern page and facing round trip for every supported book length",total,passed);
  World w;w.loaded_chunks={{0,0,0}};auto a=w.access();Logic_Manager logic;
  const glm::ivec3 book{8,6,8},wire{7,6,8},meter{9,6,8},lower{8,5,9};
  w.set({8,5,8},B::Stone);w.set({7,5,8},B::Stone);w.set({9,5,8},B::Stone);
  w.set(book,B::Lectern,Lectern::state(1,0,3,false));w.set(meter,B::Copper_Meter,1);
  w.set(wire,B::Copper_Wire);w.set(lower,B::Copper_Wire);
  for(auto p:{book,wire,meter,lower})logic.track(p);
  for(int i=0;i<3;i++)logic.step(a);
  check((w.blocks[key(meter)].second>>4u)==1&&logic.wire_signal(wire)==0,"first page is analog only",total,passed);
  auto edit=[&](uint8_t m){auto prev=w.blocks[key(book)];w.set(book,B::Lectern,m);logic.notify_block_changed(book,B::Lectern,m,a,prev);};
  edit(Lectern::state(1,1,3,true));logic.step(a);
  bool pulse=logic.wire_signal(wire)==15&&logic.wire_signal(lower)==15;
  std::stringstream saved;logic.save(saved);Logic_Manager next;
  check(next.load(saved),"load mid-page pulse",total,passed);
  logic=std::move(next);
  logic.step(a);pulse&=logic.wire_signal(wire)==15;
  logic.step(a);pulse&=logic.wire_signal(wire)==0&&logic.wire_signal(lower)==0;
  check(pulse,"page turn emits two ticks of power through support and adjacent wire",total,passed);
  check((w.blocks[key(meter)].second>>4u)==8,"middle page reads 8 regardless of pulse",total,passed);
  edit(Lectern::state(1,2,3,true));for(int i=0;i<3;i++)logic.step(a);
  check((w.blocks[key(meter)].second>>4u)==15,"last page reads 15",total,passed);
  edit(1);for(int i=0;i<3;i++)logic.step(a);
  check((w.blocks[key(meter)].second>>4u)==0,"taking the book resets the comparator",total,passed);
 }
 {
  using B=Block_Types;using E=Block_Entity_Type;
  auto h=Block_Entity::make(E::Hopper),shelf=Block_Entity::make(E::Scribe_Shelf);
  h.slots[0]={B::Stone,1};h.slots[1]={B::Book,7};
  bool ok=true;
  for(unsigned i=0;i<6;++i){
   ok&=Hopper::push_shelf(h,shelf)&&Book_Shelf::occupied(shelf)==(2u<<i)-1&&shelf.slots[i].count==1;
   const float u=(i%3+.5f)/3.f,y=i<3?.75f:.25f;
   ok&=Book_Shelf::slot({0,0,1},{u,y,1})==int(i)&&Book_Shelf::slot({1,0,0},{1,y,1-u})==int(i)
      &&Book_Shelf::slot({-1,0,0},{0,y,u})==int(i)&&Book_Shelf::slot({0,0,-1},{1-u,y,0})==int(i);
  }
  check(ok&&!Hopper::push_shelf(h,shelf)&&h.slots[1].count==1&&h.slots[0].type==B::Stone,
     "six shelf slots, four face orientations and no stacking or junk",total,passed);
  for(int i=0;i<6;i++)ok&=Hopper::pull(shelf,h);
  check(ok&&h.slots[1].count==7&&!Book_Shelf::occupied(shelf),"shelf unloads without duplicating books",total,passed);
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;auto a=w.access();
  const glm::ivec3 pos{4,6,5},meter{5,6,5};w.set(meter,B::Copper_Meter,1);logic.track(meter);
  uint8_t m=0;
  for(unsigned i:{5u,0u,3u,1u,2u,4u,4u}){
   const auto prev=w.blocks[key(pos)];m=Book_Shelf::changed(m,i);
   w.set(pos,B::Scribe_Shelf,m);logic.notify_block_changed(pos,B::Scribe_Shelf,m,a,prev);
   for(int step=0;step<3;step++)logic.step(a);
   ok&=(w.blocks[key(meter)].second>>4u)==i+1u&&prev.second!=m;
  }
  check(ok,"shelf remembers last accessed slot including repeated extraction",total,passed);
 }
 {
  using B=Block_Types;const glm::ivec3 base{6,8,6},src{5,8,6},head{7,8,6},forward{8,8,6},end{9,8,6},side{7,8,7},sideMoved{8,8,7},stone{7,9,6},stoneMoved{8,9,6};
  for(unsigned id=Glazed_Tiles::first;id<=Glazed_Tiles::last;++id){
   const B tile=static_cast<B>(id);
   {
    World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;auto a=w.access();
    w.set(base,B::Sticky_Piston,1);logic.track(base);w.set(head,tile,3);w.set(src,B::Copper_Cell);
    for(int tick=0;tick<6;++tick)logic.step(a);
    check(w.blocks[key(head)].first==B::Piston_Head&&w.blocks[key(forward)]==std::pair<B,uint8_t>{tile,3},"glazed tile accepts axial push, retains metadata",total,passed);
    w.set(src,B::Air);logic.notify_block_changed(src,B::Air,0,a);
    for(int tick=0;tick<6;++tick)logic.step(a);
    check(w.blocks[key(head)].first==B::Air&&w.blocks[key(forward)]==std::pair<B,uint8_t>{tile,3},"glazed tile rejects direct sticky pull",total,passed);
   }
   for(const B gel:{B::Slime_Block,B::Amber_Resin}){
    World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;auto a=w.access();
    w.set(base,B::Sticky_Piston,1);logic.track(base);w.set(head,gel);w.set(side,tile,2);w.set(stone,B::Stone);w.set(forward,tile,1);
    w.set(src,B::Copper_Cell);for(int tick=0;tick<6;++tick)logic.step(a);
    check(w.blocks[key(forward)].first==gel&&w.blocks[key(end)]==std::pair<B,uint8_t>{tile,1}&&
          w.blocks[key(side)]==std::pair<B,uint8_t>{tile,2}&&w.blocks[key(sideMoved)].first==B::Air&&w.blocks[key(stoneMoved)].first==B::Stone,
          "glazed side is not adhesive, but forward tile is physically pushed",total,passed);
    w.set(src,B::Air);logic.notify_block_changed(src,B::Air,0,a);
    for(int tick=0;tick<6;++tick)logic.step(a);
    check(w.blocks[key(head)].first==gel&&w.blocks[key(end)]==std::pair<B,uint8_t>{tile,1}&&
          w.blocks[key(side)]==std::pair<B,uint8_t>{tile,2}&&w.blocks[key(stone)].first==B::Stone,
          "glazed does not attach on slime/resin retraction",total,passed);
   }
  }
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};Logic_Manager logic;auto a=w.access();
  const glm::ivec3 base{30,5,9},src{29,5,9},head{31,5,9},load{32,5,9};
  w.set(base,B::Sticky_Piston,1);logic.track(base);w.set(head,B::Stone);
  auto power=[&](B b){w.set(src,b);logic.notify_block_changed(src,b,0,a);};
  logic.step(a);power(B::Copper_Cell);power(B::Air);logic.step(a);
  check(!logic.piston_motion(base)&&w.blocks[key(head)].first==B::Stone,"withdrawn input cancels queued piston extension",total,passed);
  power(B::Copper_Cell);logic.step(a);power(B::Air);
  w.loaded_chunks.erase(ck(load));for(int i=0;i<5;++i)logic.step(a);
  check(logic.piston_motion(base)&&logic.piston_motion(base)->remaining==2&&logic.is_moving_piston_block(load),
        "live piston pauses when only payload chunk leaves",total,passed);
  std::stringstream snapshot;logic.save(snapshot);Logic_Manager next;
  bool valid=next.load(snapshot);logic=std::move(next);
  logic.step(a);w.loaded_chunks.insert(ck(load));
  for(int i=0;i<6;++i)logic.step(a);
  check(valid&&!logic.piston_motion(base)&&w.blocks[key(load)].first==B::Stone&&w.blocks[key(head)].first==B::Air,
        "short sticky pulse leaves payload after boundary pause and reload",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{0,0,1}};Logic_Manager logic;auto a=w.access();
  const glm::ivec3 base{6,8,31},src{5,8,31},gel{7,8,31},side{7,8,32};
  w.set(base,B::Sticky_Piston,1);logic.track(base);w.set(gel,B::Slime_Block);w.set(side,B::Stone);
  w.set(src,B::Copper_Cell);
  for(int i=0;i<6;++i)logic.step(a);
  w.loaded_chunks.erase(ck(side));w.set(src,B::Air);logic.notify_block_changed(src,B::Air,0,a);
  for(int i=0;i<4;++i)logic.step(a);
  check(w.blocks[key(gel)].first==B::Piston_Head,"unknown adhesive side is not treated as failed pull",total,passed);
  w.loaded_chunks.insert(ck(side));for(int i=0;i<6;++i)logic.step(a);
  check(w.blocks[key(gel)].first==B::Slime_Block&&w.blocks[key(side)].first==B::Stone,
        "sticky piston retries entire load when adjacent chunk returns",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{4,0,0}};Logic_Manager logic;auto a=w.access();
  const glm::ivec3 origin{5,10,5},covered{7,10,5},rod{133,10,5},far{134,10,5},wire{132,9,5};
  for(auto p:{covered,rod,far}){
   const auto support=p-glm::ivec3(0,1,0);w.set(support,B::Stone);uint8_t meta=0;
   check(Logic_Manager::placement(B::Lightning_Rod,a,p,support,0,meta)&&meta==19,"place upright rod",total,passed);
   w.set(p,B::Lightning_Rod,meta);logic.track(p);
  }
  w.set(wire,B::Copper_Wire);logic.track(wire);
  auto sky=[&](glm::ivec3 p){return p.x!=covered.x;};
  check(logic.redirect_lightning(a,origin,sky)==rod,"strike picks exposed rod at radius 128",total,passed);
  bool ok=true;
  for(int i=0;i<10;++i){
   if(i==3){std::stringstream s;logic.save(s);Logic_Manager next;ok&=next.load(s);logic=std::move(next);}
   logic.step(a);
   ok&=logic.wire_signal(wire)==(i<8?15:0);
  }
  check(ok&&w.blocks[key(rod)].second==19,"rod strongly powers support for eight ticks through reload",total,passed);
  check(!logic.redirect_lightning(a,{4,10,5},sky),"buried and distant rods ignored",total,passed);
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;auto a=w.access();
  const glm::ivec3 chest{6,6,6},partner{6,6,7},wire{7,6,6},end{8,6,6},other{7,6,7};
  for(auto p:{chest,partner})w.set(p,B::Signal_Chest,3);
  for(auto p:{wire,end,other}){w.set(p,B::Copper_Wire);logic.track(p);}
  bool ok=true;
  for(unsigned users:{1,5,23,3,0}){
   logic.open_signal_chest(a,chest,partner,users);logic.step(a);
   const int power=int(std::min(15u,users));
   ok&=logic.wire_signal(wire)==power&&logic.wire_signal(other)==power&&
       logic.wire_signal(end)==std::max(0,power-1)&&w.blocks[key(chest)].second==3;
  }
  check(ok,"paired chest viewer count clamps at 15 without changing block metadata",total,passed);
 }
 {
  using B=Block_Types;
  for(bool restore:{false,true}){
   World w;w.loaded_chunks={{0,0,0},{1,0,0}};Logic_Manager logic;auto a=w.access();
   std::vector<int> order;
   a.fire_actuator=[&](glm::ivec3 p,B,uint8_t){order.push_back(p.x);return true;};
   for(int x:{5,35,14}){w.set({x,6,7},B::Copper_Dropper);logic.track({x,6,7});}
   logic.step(a);
   w.set({5,6,8},B::Stone);logic.notify_block_changed({5,6,8},B::Stone,0,a);
   for(int x:{35,14,5}){
    const glm::ivec3 src{x,6,6};w.set(src,B::Copper_Cell);logic.notify_block_changed(src,B::Copper_Cell,0,a);
   }
   logic.step(a);
   if(restore){
    std::stringstream s;logic.save(s);Logic_Manager next;
    check(next.load(s),"restore competing droppers",total,passed);logic=std::move(next);
   }
   for(int i=0;i<3;++i)logic.step(a);
   logic.notify_block_changed({5,6,8},B::Stone,0,a);
   check(order.empty(),"no early actuator transfer",total,passed);
   logic.step(a);
   check(order==std::vector<int>{35,14,5},"scheduled transfers preserve activation order across chunks and late wakes",total,passed);
  }
 }
 {
  using B=Block_Types;
  // Two opposite pistons, two transparent slime blocks and two upward
  // observers. A single edit starts the engine. No external clock.
  auto fly=[&](int x,int dir,int checkpoint){
   World w;for(int c=-3;c<=3;++c)w.loaded_chunks.insert({c,0,0});
   Logic_Manager engine;auto a=w.access();
   auto put=[&](int i,int y,int z,B t,uint8_t m=0){
    const glm::ivec3 p{x+dir*i,y,z};w.set(p,t,m);
    if(Logic_Manager::is_node(t))engine.track(p);
   };
   put(0,10,10,B::Sticky_Piston,dir>0?1:3);put(0,10,11,B::Slime_Block);
   put(1,10,10,B::Slime_Block);put(1,10,11,B::Sticky_Piston,dir>0?3:1);
   put(0,11,11,B::Observer,4);put(1,11,10,B::Observer,4);
   engine.step(a);
   const glm::ivec3 start{x,12,11};
   w.set(start,B::Stone);engine.notify_block_changed(start,B::Stone,0,a);
   for(int tick=0;tick<160;++tick){
    engine.step(a);
    if(tick==checkpoint){
     std::stringstream s;engine.save(s);Logic_Manager resumed;
     if(!resumed.load(s))return false;
     engine=std::move(resumed);
    }
   }
   const int rear=x+16*dir,front=rear+dir;
   int blocks=0;
   for(const auto& [p,b]:w.blocks)if(b.first!=B::Air&&p!=key(start))++blocks;
   return blocks==6&&a.type(rear,10,10)==B::Sticky_Piston&&a.type(front,10,11)==B::Sticky_Piston&&
       a.type(rear,10,11)==B::Slime_Block&&a.type(front,10,10)==B::Slime_Block&&
       a.type(rear,11,11)==B::Observer&&a.type(front,11,10)==B::Observer;
  };
  check(fly(30,1,-1),"six-block flying machine travels sixteen cells across chunk boundary",total,passed);
  check(fly(-30,-1,12),"mirrored flying machine resumes mid-extension across negative boundary",total,passed);
  check(fly(30,1,8),"flying machine resumes mid-pull without duplicating a block",total,passed);
 }
 {
  using B=Block_Types;
  for(bool restore:{false,true})for(int first:{30,32})for(int mode:{0,1,2,3,4}){
   World w;w.loaded_chunks={{0,0,0},{1,0,0}};Logic_Manager logic;auto a=w.access();
   const int last=62-first;
   for(int x:{30,32}){w.set({x,10,10},B::Piston,x==30?1:3);logic.track({x,10,10});}
   logic.step(a);
   auto edit=[&](glm::ivec3 p,B t){
    auto before=w.blocks[key(p)];w.set(p,t);logic.notify_block_changed(p,t,0,a,before);
   };
   if(mode==1){edit({31,10,10},B::Copper_Cell);edit({31,10,10},B::Air);}
   else {edit({last,10,9},B::Stone);edit({last,10,9},B::Air);}
   if(mode==2){
    edit({first,12,10},B::Copper_Cell);
    edit({first,10,9},B::Stone);
   }else if(mode==3){
    // A wall lever strongly powers its support toward +Z.
    w.set({first,10,8},B::Lever_On,4);
    logic.notify_block_changed({first,10,8},B::Lever_On,4,a);
    edit({first,10,9},B::Stone);
   }else if(mode==4){
    // A cell next to the support cannot power through it.
    edit({last,10,8},B::Copper_Cell);
    edit({last,10,9},B::Stone);
    edit({first==30?29:33,10,10},B::Copper_Cell);
   }else edit({first==30?29:33,10,10},B::Copper_Cell);
   edit({last==30?29:33,10,10},B::Copper_Cell);
   // A later direct edge must not take precedence over an earlier QC or conductor input.
   if(mode==2||mode==3)edit({first==30?29:33,10,10},B::Copper_Cell);
   if(restore){
    std::stringstream s;logic.save(s);Logic_Manager next;
    check(next.load(s),"restore pending piston inputs",total,passed);logic=std::move(next);
   }
   logic.step(a);
   check((a.meta(first,10,10)&Block_Meta::active_bit)&&!(a.meta(last,10,10)&Block_Meta::active_bit)&&
         a.type(31,10,10)==B::Piston_Head,"first powered piston wins despite earlier unrelated updates",total,passed);
  }
 }
 {
  using B=Block_Types;
  for(auto device:{B::Copper_Dropper,B::Copper_Dispenser,B::Copper_Assembler}){
   World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;auto a=w.access();
   std::vector<int> shots;
   a.fire_actuator=[&](glm::ivec3 p,B,uint8_t){shots.push_back(p.z);return true;};
   auto put=[&](glm::ivec3 p,B t){
    const auto prev=w.blocks[key(p)];w.set(p,t);logic.notify_block_changed(p,t,0,a,prev);
   };
   for(int z:{4,8,12}){
    put({8,8,z},device);
    put({7,8,z},B::Copper_Cell);put({7,8,z},B::Air);
    if(z!=4){put({8,8,z},B::Air);put({8,8,z},device);}
    if(z==12){put({7,8,z},B::Copper_Cell);put({7,8,z},B::Air);}
   }
   std::stringstream s;logic.save(s);Logic_Manager next;
   check(next.load(s),"load placement and replacement before first actuator tick",total,passed);
   for(int i=0;i<4;++i)next.step(a);
   check(shots.empty(),"new actuators respect their delay",total,passed);
   next.step(a);
   check(shots==std::vector<int>{4,12},"only pulses delivered during current device lifetime fire",total,passed);
  }
 }
 {
  using B=Block_Types;
  for(int path=0;path<6;++path)for(bool restore:{false,true}){
   World w;w.loaded_chunks={{0,0,0},{1,0,0}};Logic_Manager logic;auto a=w.access();
   auto put=[&](glm::ivec3 p,B t){
    auto before=w.blocks[key(p)];w.set(p,t);logic.notify_block_changed(p,t,0,a,before);
   };
   const glm::ivec3 charge{33,10,9};
   w.set(charge,B::Dynamite);
   int x=32;
   if(path==2||path==3)w.set({x--,10,9},B::Stone);
   if(path==3)w.set({x--,10,9},B::Stone);
   if(path>=1&&path<=3)while(x>=29){
    w.set({x,9,9},B::Stone);put({x--,10,9},B::Copper_Wire);
   }
   for(int i=0;i<2;++i){put({x,10,9},B::Copper_Cell);put({x,10,9},B::Air);}
   if(path==4){put(charge,B::Air);put(charge,B::Dynamite);}
   if(restore){
    std::stringstream s;logic.save(s);Logic_Manager copy;
    check(copy.load(s),"restore a transient input to dynamite",total,passed);logic=std::move(copy);
   }
   if(path==5){
    w.loaded_chunks.erase({1,0,0});logic.step(a);
    check(logic.take_triggered().empty(),"unloaded charge waits for its chunk",total,passed);
    w.loaded_chunks.insert({1,0,0});
   }
   logic.step(a);
   const auto result=logic.take_triggered();
   check(path==3||path==4?result.empty():result==std::vector<glm::ivec3>{charge},
         "brief ignition respects one relay, deduplication, replacement and residency",total,passed);
   logic.step(a);
   check(logic.take_triggered().empty(),"consumed ignition never repeats",total,passed);
  }
  for(auto data:{"OC_COPPER 27 0 0 0\nF 0 5 0\nEND\n","OC_COPPER 28 0 0 0\nF 0 5 0\nF 0 5 0\nEND\n"}){
   Logic_Manager logic;std::istringstream s(data);
   check(!logic.load(s),"reject unsupported or duplicate ignition records",total,passed);
  }
 }
 {
  using B=Block_Types;
  for(bool solid:{false,true})for(bool keep:{false,true})for(auto device:{B::Copper_Dropper,B::Copper_Dispenser,B::Copper_Assembler}){
   World w;w.loaded_chunks={{0,0,0},{1,0,0}};Logic_Manager logic;auto a=w.access();
   std::vector<int> shots;int tick=0;
   a.fire_actuator=[&](glm::ivec3,B,uint8_t){shots.push_back(tick);return true;};
   auto put=[&](glm::ivec3 p,B t){
    auto prev=w.blocks[key(p)];w.set(p,t);logic.notify_block_changed(p,t,0,a,prev);
   };
   put({36,10,10},device);
   if(solid)w.set({35,10,10},B::Stone);
   for(int x=30;x<36-int(solid);++x){
    w.set({x,9,10},B::Stone);put({x,10,10},B::Copper_Wire);
   }
   logic.step(a);
   for(;tick<18;tick++){
    if(tick==0)put({29,10,10},B::Copper_Cell);
    if(tick==8){
     if(keep)put({31,11,10},B::Copper_Cell);
     put({29,10,10},B::Air);put({29,10,10},B::Copper_Cell);
     std::stringstream s;logic.save(s);Logic_Manager copy;
     check(copy.load(s),"load an inter-tick wire interruption",total,passed);logic=std::move(copy);
    }
    logic.step(a);
   }
   check(keep?shots==std::vector<int>{4}:shots==std::vector<int>{4,12},
         keep?"second source masks interrupted wire":"real wire interruption rearms a latched actuator",total,passed);
  }
 }
 {
  using B=Block_Types;
  for(int first:{30,32})for(bool solid:{false,true})for(bool restore:{false,true}){
   World w;w.loaded_chunks={{0,0,0},{1,0,0}};Logic_Manager logic;auto a=w.access();
   auto put=[&](glm::ivec3 p,B t){
    auto prev=w.blocks[key(p)];w.set(p,t);logic.notify_block_changed(p,t,0,a,prev);
   };
   for(int x:{30,32}){w.set({x,10,10},B::Piston,x==30?1:3);logic.track({x,10,10});}
   if(solid)w.set({first,10,9},B::Stone);
   for(int z=6;z<10-int(solid);++z){w.set({first,9,z},B::Stone);put({first,10,z},B::Copper_Wire);}
   logic.step(a);
   put({first,10,5},B::Copper_Cell);
   put({first==30?33:29,10,10},B::Copper_Cell);
   if(restore){
    std::stringstream s;logic.save(s);Logic_Manager copy;
    check(copy.load(s),"restore wire and direct piston race",total,passed);logic=std::move(copy);
   }
   logic.step(a);
   check((a.meta(first,10,10)&Block_Meta::active_bit)&&!(a.meta(62-first,10,10)&Block_Meta::active_bit),
         "earlier wire input wins against later direct piston activation",total,passed);
  }
 }
 {
  using B=Block_Types;
  for(int id:{298,300,429,299,430})for(int mode=0;mode<5;++mode){
   const B gate=static_cast<B>(id);const bool pair=id==299||id==430;
   World w;w.loaded_chunks={{0,0,0},{1,0,0}};Logic_Manager logic;auto a=w.access();
   const glm::ivec3 lo{33,10,7},hi{33,11,7},input=pair?hi:lo;
   w.set(lo,gate,1);if(pair)w.set(hi,gate,9);
   std::vector<int> writes;bool reject=mode==3,consistent=true;
   const auto normal=a.write;
   a.write=[&](int x,int y,int z,B t,uint8_t m){
    if(t==gate){if(reject)return;consistent&=!pair;writes.push_back(m);}
    normal(x,y,z,t,m);
   };
   a.write_pair=[&](glm::ivec3 p,glm::ivec3 q,B t,uint8_t m,uint8_t n){
    if(reject)return false;
    consistent&=p==lo&&q==hi&&t==gate&&n==(m|8u);
    auto old=w.blocks[key(p)],upper=w.blocks[key(q)];
    writes.push_back(m);w.set(p,t,m);w.set(q,t,n);
    logic.notify_block_changed(p,t,m,a,old);logic.notify_block_changed(q,t,n,a,upper);
    return true;
   };
   auto put=[&](glm::ivec3 p,B t,uint8_t m=0){
    auto prev=w.blocks[key(p)];w.set(p,t,m);logic.notify_block_changed(p,t,m,a,prev);
   };
   const auto obs=lo+glm::ivec3(0,0,1);
   w.set(obs,B::Observer,0);logic.track(obs);
   int x=32;
   if(mode==1||mode==2){
    if(mode==2)w.set({x--,input.y,7},B::Stone);
    while(x>=29){w.set({x,input.y-1,7},B::Stone);put({x--,input.y,7},B::Copper_Wire);}
   }
   logic.step(a);
   put({x,input.y,7},B::Copper_Cell);put({x,input.y,7},B::Air);
   if(mode==4){put(input,B::Air);put(input,gate,pair?9:1);}
   std::stringstream s;logic.save(s);Logic_Manager copy;
   check(copy.load(s),"gate pulse roundtrip before execution",total,passed);logic=std::move(copy);
   logic.step(a);
   if(reject){
    check(writes.empty()&&a.meta(33,10,7)==1,"rejected pulse preserves gate geometry",total,passed);
    for(int tick=0;tick<4;++tick){
     logic.step(a);
     check(!(a.meta(obs.x,obs.y,obs.z)&Block_Meta::active_bit),"rejected gate writes do not wake observers",total,passed);
    }
    reject=false;logic.step(a);
   }
   check(consistent&&(mode==4?writes.empty():writes==std::vector<int>{21,1})&&a.meta(33,10,7)==1&&
         (!pair||a.meta(33,11,7)==9),"gate and atomic door pair replay the pulse only on original block",total,passed);
   // Replacing a single gate edits the watched block. Replacing only an
   // upper half does not change the lower block watched by the observer.
   const bool expected=mode!=4||!pair;
   bool trace=true;
   for(int tick=0;tick<6;++tick){
    trace&=bool(a.meta(obs.x,obs.y,obs.z)&Block_Meta::active_bit)==(expected&&(tick==2||tick==3));
    logic.step(a);
   }
   check(trace,"observer reports committed gate transitions and physical replacement exactly once",total,passed);
  }
 }
 {
  using B=Block_Types;
  for(bool resume:{false,true})for(int mode=0;mode<4;++mode){
   World w;w.loaded_chunks={{0,0,0},{1,0,0}};Logic_Manager logic;auto a=w.access();
   auto put=[&](glm::ivec3 p,B t,uint8_t m=0){
    auto old=w.blocks[key(p)];w.set(p,t,m);logic.notify_block_changed(p,t,m,a,old);
   };
   for(int x=26;x<=41;++x){w.set({x,9,10},B::Stone);put({x,10,10},B::Copper_Wire);}
   for(int x:{29,33,40,41})put({x,10,11},B::Observer,0);
   put({37,10,11},B::Observer,2);
   if(mode)put({25,10,10},B::Copper_Cell);
   if(mode==2)put({27,11,10},B::Copper_Cell);
   if(mode==3)put({41,11,10},B::Copper_Cell);
   for(int i=0;i<8;++i)logic.step(a);
   if(mode)put({25,10,10},B::Air);
   put({25,10,10},B::Copper_Cell);
   if(!mode)put({25,10,10},B::Air);
   if(resume){
    std::stringstream s;logic.save(s);Logic_Manager copy;
    check(copy.load(s),"restore pending transient wire observation",total,passed);logic=std::move(copy);
   }
   bool correct=true,quiet=true;
   for(int tick=0;tick<8;++tick){
    logic.step(a);
    for(int x:{29,33,40})correct&=bool(a.meta(x,10,11)&Block_Meta::active_bit)==
        (mode!=2&&(mode!=3||x!=40)&&(tick==2||tick==3));
    quiet&=!(a.meta(41,10,11)&Block_Meta::active_bit)&&!(a.meta(37,10,11)&Block_Meta::active_bit);
    if(!mode)quiet&=logic.wire_signal({33,10,10}).value_or(0)==0;
   }
   check(correct,"observer sees a transient wire rise or real interruption but ignores a masked edit",total,passed);
   check(quiet,"no transient observation past attenuation limit, on a wrong face or stale wire level",total,passed);
  }
 }
 if(std::getenv("OPTICRAFT_COPPER_SKIP_BENCH")){
  std::cout<<"RESULT "<<passed<<"/"<<total<<"\n";
  return passed==total?0:1;
 }
 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto access=w.access();
  for(int z:{3,7,10,13,16}){
   for(int x=29;x<=36;++x)w.set({x,9,z},B::Stone);
   for(int x=30;x<=34;++x)if(z!=7||x!=32){
    const glm::ivec3 p{x,10,z};w.set(p,B::Copper_Wire);logic.track(p);
   }
   const glm::ivec3 p{35,10,z};
   w.set(p,B::Repeater,uint8_t((z==13?Block_Meta::facing_west:Block_Meta::facing_east)|((z==10?3u:0u)<<2)));
   logic.track(p);
  }
  // An already-active north-output diode on the side keeps the rear-input fixture locked.
  w.set({35,9,17},B::Stone);
  w.set({35,10,17},B::Repeater_On,Block_Meta::facing_north);logic.track({35,10,17});
  w.set({35,10,18},B::Copper_Cell);

  logic.step(access);
  const auto set=[&](int z,bool on){
   const glm::ivec3 p{29,10,z};
   const auto previous=w.blocks[key(p)];
   auto t=on?B::Copper_Cell:B::Air;
   w.set(p,t);logic.notify_block_changed(p,t,0,access,previous);
  };
  bool delay1=true,delay4=true,gap=true,reversed=true,locked=true;
  for(int tick=0;tick<50;++tick){
   for(int z:{3,7,10,13,16}){
    if(tick==0||tick==12){set(z,true);set(z,false);}
    if(tick==25||tick==40)set(z,true);
    if(tick==36||tick==41)set(z,false);
   }
   logic.step(access);
   const auto active=[&](int z){return w.blocks[key({35,10,z})].first==B::Repeater_On;};
   const auto within=[&](int begin,int end){return tick>=begin&&tick<=end;};
   delay1&=active(3)==(within(2,3)||within(14,15)||within(27,37)||within(42,43));
   delay4&=active(10)==(within(8,15)||within(33,43));
   gap&=!active(7);reversed&=!active(13);locked&=!active(16);
   for(int z:{3,7,10})
    std::cout<<"REF wire_repeaters "<<tick<<' '<<z<<' '<<active(z)<<'\n';
  }
  check(delay1,"Java 26.4 rear wire pulse reaches delay-1 repeater at two ticks",total,passed);
  check(delay4,"Java 26.4 delay-4 captures pulse without duplicating while held",total,passed);
  check(gap,"a broken line cannot schedule its downstream repeater",total,passed);
  check(reversed,"a transient line cannot feed the repeater's output face",total,passed);
  check(locked,"a stable side lock suppresses transient back input",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto access=w.access();
  for(int z:{3,7,10}){
   for(int x=29;x<=36;++x)w.set({x,9,z},B::Stone);
   for(int x=30;x<=34;++x){
    const glm::ivec3 p{x,10,z};w.set(p,B::Copper_Wire);logic.track(p);
   }
  }
  w.set({29,10,7},B::Copper_Cell);
  logic.step(access);
  const auto set=[&](glm::ivec3 p,B type,uint8_t meta=0){
   const auto previous=w.blocks[key(p)];
   w.set(p,type,meta);logic.notify_block_changed(p,type,meta,access,previous);
  };
  const auto place=[&](int z){set({35,10,z},B::Repeater,Block_Meta::facing_east);};
  const auto pulse=[&](int z){set({29,10,z},B::Copper_Cell);set({29,10,z},B::Air);};
  place(3);pulse(3);
  pulse(10);place(10);
  place(7);set({29,10,7},B::Air);

  // A real checkpoint between the edits and the first update must keep the front.
  Logic_Manager resumed;
  std::stringstream checkpoint;logic.save(checkpoint);
  const bool restored=resumed.load(checkpoint);
  auto clone=w;auto resumed_access=clone.access();
  check(restored,"repeater placement with ordered wire input serializes before the first tick",total,passed);
  bool after=true,before=true,held=true,replay=restored;
  for(int tick=0;tick<50;++tick){
   logic.step(access);
   if(restored)resumed.step(resumed_access);
   for(int z:{3,7,10}){
    const auto state=w.blocks[key({35,10,z})];
    replay&=state==clone.blocks[key({35,10,z})];
    std::cout<<"REF wire_repeaters_placement "<<tick<<' '<<z<<' '<<(state.first==B::Repeater_On)<<'\n';
   }
   after&=(w.blocks[key({35,10,3})].first==B::Repeater_On)==(tick==2||tick==3);
   before&=w.blocks[key({35,10,10})].first==B::Repeater;
   held&=w.blocks[key({35,10,7})].first==B::Repeater;
  }
  check(replay,"checkpoint preserves the first repeater pulse and both control cases",total,passed);
  check(after,"Java 26.4 a wire front follows a fresh repeater placement",total,passed);
  check(before,"Java 26.4 a front before placement cannot schedule a repeater",total,passed);
  check(held,"Java 26.4 silent held source at placement does not create an edge",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto access=w.access();
  const auto slow=uint8_t(Block_Meta::facing_east|(3u<<2));
  for(int z:{3,7,10,11}){
   for(int x=29;x<=36;++x)w.set({x,9,z},B::Stone);
   for(int x=30;x<=34;++x){
    const glm::ivec3 p{x,10,z};w.set(p,B::Copper_Wire);logic.track(p);
   }
   const glm::ivec3 p{35,10,z};
   w.set(p,B::Repeater,slow);logic.track(p);
  }
  logic.step(access);
  const auto set=[&](glm::ivec3 p,B t,uint8_t meta=0){
   const auto previous=w.blocks[key(p)];
   w.set(p,t,meta);logic.notify_block_changed(p,t,meta,access,previous);
  };
  const auto edits=[&](int tick){
   for(int z:{3,7,10,11}){
    if(tick==0){set({29,10,z},B::Copper_Cell);set({29,10,z},B::Air);}
    if(tick==1)set({35,10,z},B::Air);
   }
   if(tick==3){
    set({35,10,3},B::Repeater,slow);
    set({35,10,7},B::Repeater,Block_Meta::facing_east);
   }
   if(tick==10)set({35,10,11},B::Repeater,slow);
  };
  bool exact_same=true,exact_fast=true,no_return=true,late=true;
  for(int tick=0;tick<50;++tick){
   edits(tick);logic.step(access);
   if(tick==1){
    std::stringstream checkpoint;logic.save(checkpoint);
    const auto bytes=checkpoint.str();
    check(bytes.starts_with("OC_COPPER 22 ")&&bytes.find("\nJ 35 10 3 7 ")!=std::string::npos&&
          bytes.find("\nN 35 10 3\n")==std::string::npos,"checkpoint keeps deadline after a loaded empty tick",total,passed);
    Logic_Manager hydrated;
    const bool ok=hydrated.load(checkpoint);
    check(ok,"checkpoint with separately parked repeater deadline loads",total,passed);
    if(ok)logic=std::move(hydrated);
   }
   const auto state=[&](int z){const auto id=w.blocks[key({35,10,z})].first;
      return id==B::Air?-1:id==B::Repeater_On?1:0;};
   const auto expect=[&](int return_at,int end){return tick>=1&&tick<return_at?-1:(tick>=8&&tick<=end?1:0);};
   exact_same&=state(3)==expect(3,15);exact_fast&=state(7)==expect(3,9);
   no_return&=state(10)==(tick<1?0:-1);late&=state(11)==(tick>=1&&tick<10?-1:0);
   for(int z:{3,7,10,11})
    std::cout<<"REF wire_repeater_gap "<<tick<<' '<<z<<' '<<state(z)<<'\n';
  }
  check(exact_same,"Java 26.4 parked repeater tick survives two genuinely empty loaded ticks",total,passed);
  check(exact_fast,"Java 26.4 original scheduled tick uses restored repeater delay for fall",total,passed);
  check(no_return&&late,"expired repeater event never triggers absent or late replacements",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto access=w.access();
  const auto slow=uint8_t(Block_Meta::facing_east|(3u<<2));
  for(int z:{3,7,10,11}){
   for(int x=29;x<=36;++x)w.set({x,9,z},B::Stone);
   for(int x=30;x<=34;++x){
    const glm::ivec3 p{x,10,z};w.set(p,B::Copper_Wire);logic.track(p);
   }
   const glm::ivec3 p{35,10,z};
   w.set(p,B::Repeater,slow);logic.track(p);
  }
  logic.step(access);
  const auto set=[&](glm::ivec3 p,B t,uint8_t meta=0){
   const auto previous=w.blocks[key(p)];
   w.set(p,t,meta);logic.notify_block_changed(p,t,meta,access,previous);
  };
  const auto edits=[&](int tick){
   for(int z:{3,7,10,11}){
    if(tick==0){set({29,10,z},B::Copper_Cell);set({29,10,z},B::Air);set({35,10,z},B::Air);}
   }
   if(tick==3){
    set({35,10,3},B::Repeater,slow);
    set({35,10,7},B::Repeater,Block_Meta::facing_east);
   }
   if(tick==10)set({35,10,11},B::Repeater,slow);
  };
  bool exact_same=true,exact_fast=true,no_return=true,late=true;
  for(int tick=0;tick<50;++tick){
   edits(tick);
   if(tick==0){
    std::stringstream checkpoint;logic.save(checkpoint);
    const auto bytes=checkpoint.str();
    Logic_Manager restored;
    const bool ok=restored.load(checkpoint);
    check(ok&&bytes.starts_with("OC_COPPER 23 ")&&bytes.find("\nJ 35 10 3 9 ")!=std::string::npos,
       "snapshot before first tick retains delay plus the edit tick",total,passed);
    if(ok)logic=std::move(restored);
   }
   logic.step(access);
   if(tick==1){
    std::stringstream checkpoint;logic.save(checkpoint);
    const auto bytes=checkpoint.str();
    check(bytes.starts_with("OC_COPPER 22 ")&&bytes.find("\nJ 35 10 3 7 ")!=std::string::npos&&
          bytes.find("\nN 35 10 3\n")==std::string::npos,"pre-tick removal leaves a checkpointable deadline",total,passed);
    Logic_Manager hydrated;
    const bool ok=hydrated.load(checkpoint);
    check(ok,"pre-tick removal checkpoint reloads",total,passed);
    if(ok)logic=std::move(hydrated);
   }
   const auto state=[&](int z){const auto id=w.blocks[key({35,10,z})].first;
      return id==B::Air?-1:id==B::Repeater_On?1:0;};
   const auto expect=[&](int return_at,int end){return tick<return_at?-1:(tick>=8&&tick<=end?1:0);};
   exact_same&=state(3)==expect(3,15);exact_fast&=state(7)==expect(3,9);
   no_return&=state(10)==(-1);late&=state(11)==(tick<10?-1:0);
   for(int z:{3,7,10,11})
    std::cout<<"REF wire_repeater_pre_tick "<<tick<<' '<<z<<' '<<state(z)<<'\n';
  }
  check(exact_same,"Java 26.4 restored repeater remembers an input removed before first step",total,passed);
  check(exact_fast,"Java 26.4 pre-tick removal retains due tick and restored fall delay",total,passed);
  check(no_return&&late,"pre-tick removal does not leave a stale pulse after deadline",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto access=w.access();
  for(int z:{3,7,10}){
   for(int x=29;x<=36;++x)w.set({x,9,z},B::Stone);
   for(int x=30;x<=34;++x){
    const glm::ivec3 p{x,10,z};w.set(p,B::Copper_Wire);logic.track(p);
   }
   for(int dz:{-1,-2})w.set({35,9,z+dz},B::Stone);
   w.set({35,10,z-2},B::Copper_Cell);
   w.set({35,10,z-1},B::Repeater_On,Block_Meta::facing_south);
   w.set({35,10,z},B::Repeater,Block_Meta::facing_east);
   logic.track({35,10,z-1});logic.track({35,10,z});
  }
  logic.step(access);
  const auto set=[&](glm::ivec3 p,B type,uint8_t meta=0){
   const auto previous=w.blocks[key(p)];
   w.set(p,type,meta);logic.notify_block_changed(p,type,meta,access,previous);
  };
  const auto pulse=[&](int z){set({29,10,z},B::Copper_Cell);set({29,10,z},B::Air);};
  bool locked_first=true,unlocked_first=true,stable_lock=true,snapshot=false;
  for(int tick=0;tick<50;++tick){
   if(tick==0){
    pulse(3);set({35,10,2},B::Air);
    set({35,10,9},B::Air);pulse(10);
    pulse(7);
   }
   if(tick==11)for(int z:{3,10})
    set({35,10,z},B::Repeater,uint8_t(Block_Meta::facing_east|(3u<<2)));
   if(tick==12){
    for(int z:{3,10}){
     pulse(z);set({35,10,z-1},B::Repeater_On,Block_Meta::facing_south);
    }
    std::stringstream state;logic.save(state);
    const auto bytes=state.str();Logic_Manager hydrated;
    snapshot=bytes.starts_with("OC_COPPER 24 ")&&hydrated.load(state);
    if(snapshot)logic=std::move(hydrated);
   }
   if(tick==16)set({35,10,2},B::Air);
   logic.step(access);
   const auto on=[&](int z){return w.blocks[key({35,10,z})].first==B::Repeater_On;};
   locked_first&=on(3)==(tick>=20&&tick<=27);
   unlocked_first&=on(10)==(tick==2||tick==3);
   stable_lock&=!on(7);
   for(int z:{3,7,10})std::cout<<"REF wire_repeater_lock_order "<<tick<<' '<<z<<' '<<on(z)<<'\n';
  }
  check(locked_first,"Java 26.4 locked input is ignored but an earlier armed input survives a temporary lock",total,passed);
  check(unlocked_first,"Java 26.4 input after unlocking is accepted but a later locked deadline is suppressed",total,passed);
  check(stable_lock,"Java 26.4 stable lock suppresses short rear input",total,passed);
  check(snapshot,"wire edge qualification survives a checkpoint before the next tick",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto access=w.access();
  for(int z:{3,7,10}){
   for(int x=29;x<=36;++x)w.set({x,9,z},B::Stone);
   for(int dz:{-1,-2})w.set({35,9,z+dz},B::Stone);
   w.set({35,10,z-2},B::Copper_Cell);
   w.set({35,10,z-1},B::Repeater_On,Block_Meta::facing_south);
   w.set({35,10,z},B::Repeater,Block_Meta::facing_east);
   logic.track({35,10,z-1});logic.track({35,10,z});
  }
  logic.step(access);
  const auto set=[&](glm::ivec3 p,B type,uint8_t meta=0){
   const auto previous=w.blocks[key(p)];
   w.set(p,type,meta);logic.notify_block_changed(p,type,meta,access,previous);
  };
  const auto pulse=[&](int z){set({34,10,z},B::Copper_Cell);set({34,10,z},B::Air);};
  bool locked_first=true,unlocked_first=true,stable_lock=true,snapshot=false;
  for(int tick=0;tick<50;++tick){
   if(tick==0){
    pulse(3);set({35,10,2},B::Air);
    set({35,10,9},B::Air);pulse(10);
    pulse(7);
   }
   if(tick==11)for(int z:{3,10})
    set({35,10,z},B::Repeater,uint8_t(Block_Meta::facing_east|(3u<<2)));
   if(tick==12){
    for(int z:{3,10}){
     pulse(z);set({35,10,z-1},B::Repeater_On,Block_Meta::facing_south);
    }
    std::stringstream state;logic.save(state);
    const auto bytes=state.str();Logic_Manager hydrated;
    snapshot=bytes.starts_with("OC_COPPER 24 ")&&hydrated.load(state);
    if(snapshot)logic=std::move(hydrated);
   }
   if(tick==16)set({35,10,2},B::Air);
   logic.step(access);
   const auto on=[&](int z){return w.blocks[key({35,10,z})].first==B::Repeater_On;};
   locked_first&=on(3)==(tick>=20&&tick<=27);
   unlocked_first&=on(10)==(tick==2||tick==3);
   stable_lock&=!on(7);
   for(int z:{3,7,10})std::cout<<"REF direct_repeater_lock_order "<<tick<<' '<<z<<' '<<on(z)<<'\n';
  }
  check(locked_first,"Java 26.4 a locked direct input is ignored but an earlier armed input survives a temporary lock",total,passed);
  check(unlocked_first,"Java 26.4 direct input after unlocking is accepted but a later locked deadline is suppressed",total,passed);
  check(stable_lock,"Java 26.4 stable lock suppresses a short direct rear input",total,passed);
  check(snapshot,"direct edge qualification survives a checkpoint before the next tick",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto access=w.access();
  for(int z:{3,7,10}){
   for(int x=29;x<=36;++x)w.set({x,9,z},B::Stone);
   for(int x=30;x<=34;++x)if(z!=7||x!=32){
    const glm::ivec3 p{x,10,z};w.set(p,B::Copper_Wire);logic.track(p);
   }
   w.set({35,10,z},B::Stone);
   w.set({36,10,z},B::Repeater,Block_Meta::facing_east);logic.track({36,10,z});
   if(z==10){w.set({35,11,z},B::Copper_Wire);logic.track({35,11,z});}
  }
  logic.step(access);
  const auto set=[&](int z,B t){
   const glm::ivec3 p{29,10,z};const auto prev=w.blocks[key(p)];
   w.set(p,t);logic.notify_block_changed(p,t,0,access,prev);
  };
  bool line=true,above=true,gap=true,snapshot=false;
  for(int tick=0;tick<50;++tick){
   for(int z:{3,7,10}){
    if(tick==0||tick==12){set(z,B::Copper_Cell);set(z,B::Air);}
    if(tick==22)set(z,B::Copper_Cell);
    if(tick==25)set(z,B::Air);
   }
   if(tick==0){
    std::stringstream state;logic.save(state);const auto bytes=state.str();
    Logic_Manager restored;snapshot=bytes.starts_with("OC_COPPER 24 ")&&restored.load(state);
    if(snapshot)logic=std::move(restored);
   }
   logic.step(access);
   const auto on=[&](int z){return w.blocks[key({36,10,z})].first==B::Repeater_On;};
   const auto expected=(tick==2||tick==3||tick==14||tick==15||(tick>=24&&tick<=26));
   line&=on(3)==expected;above&=on(10)==expected;gap&=!on(7);
   for(int z:{3,7,10})std::cout<<"REF wire_repeater_solid_rear "<<tick<<' '<<z<<' '<<on(z)<<'\n';
  }
  check(line,"Java 26.4 rear solid passes a short side-fed wire pulse",total,passed);
  check(above,"Java 26.4 rear solid passes a short pulse from a wire on its top",total,passed);
  check(gap,"rear solid cannot invent a signal across a broken wire",total,passed);
  check(snapshot,"a solid-coupled rear pulse survives its first checkpoint",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto access=w.access();
  const glm::ivec3 dropper{36,10,3},bulb{36,10,10},note{36,10,7},sensor{37,11,8},lamp{36,10,13};
  int tick=-1;std::vector<int> transfers,notes;
  access.fire_actuator=[&](glm::ivec3 p,B,uint8_t){if(p==dropper)transfers.push_back(tick);return true;};
  access.play_resonator=[&](glm::ivec3 p,unsigned){if(p==note)notes.push_back(tick);};
  w.set(sensor,B::Echo_Sensor);logic.track(sensor);
  w.set(dropper,B::Copper_Dropper);w.set(bulb,B::Memory_Lantern);w.set(note,B::Copper_Resonator);w.set(lamp,B::Copper_Lamp);
  for(const auto end:{dropper,bulb,note,lamp}){
   logic.track(end);
   w.set({35,10,end.z},B::Stone);
   for(int x=30;x<=34;++x){
    const glm::ivec3 p{x,10,end.z};w.set(p+glm::ivec3(0,-1,0),B::Stone);
    w.set(p,B::Copper_Wire);logic.track(p);
   }
  }
  logic.step(access);
  const auto set=[&](int z,B t){
   const glm::ivec3 p{29,10,z};const auto prev=w.blocks[key(p)];
   w.set(p,t);logic.notify_block_changed(p,t,0,access,prev);
  };
  bool bulb_trace=true,lamp_trace=true,no_echo=true;
  for(tick=0;tick<50;++tick){
   if(tick==0||tick==12)for(int z:{3,7,10,13}){set(z,B::Copper_Cell);set(z,B::Air);}
   logic.step(access);
   const bool lit=w.blocks[key(bulb)].first==B::Memory_Lantern_On;
   const bool glow=w.blocks[key(lamp)].first==B::Copper_Lamp_On;
   const bool echo=Echo_Sensor::output(w.blocks[key(sensor)].second)>0;
   bulb_trace&=lit==(tick<12);
   lamp_trace&=glow==(tick<4||(tick>=12&&tick<16));
   no_echo&=!echo;
   std::cout<<"REF wire_solid_receivers "<<tick<<" dropper "<<transfers.size()<<'\n';
   std::cout<<"REF wire_solid_receivers "<<tick<<" bulb "<<lit<<'\n';
   std::cout<<"REF wire_solid_receivers "<<tick<<" lamp "<<glow<<'\n';
   std::cout<<"REF wire_solid_receivers "<<tick<<" note_echo "<<echo<<'\n';
  }
  check(transfers==std::vector<int>{4,16},"Java 26.4 dropper receives two brief signals through one solid",total,passed);
  check(bulb_trace,"Java 26.4 a bulb toggles once per solid-coupled pulse",total,passed);
  check(lamp_trace,"Java 26.4 a lamp holds four ticks after a solid-coupled pulse",total,passed);
  check(no_echo&&notes.empty(),"solid-coupled short pulse does not create a spurious note or echo",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto access=w.access();
  for(int z:{3,7,10}){
   for(int x=29;x<=36;++x)w.set({x,9,z},B::Stone);
   for(int x=30;x<=34;++x){
    const glm::ivec3 p{x,10,z};w.set(p,B::Copper_Wire);logic.track(p);
   }
   w.set({35,10,z},B::Stone);
   w.set({36,10,z},B::Memory_Lantern);logic.track({36,10,z});
  }
  w.set({35,10,11},B::Copper_Cell);
  w.set({35,11,7},B::Copper_Wire);logic.track({35,11,7});
  logic.step(access);
  const auto set=[&](glm::ivec3 p,B t){
   const auto prev=w.blocks[key(p)];w.set(p,t);logic.notify_block_changed(p,t,0,access,prev);
  };
  const auto pulse=[&](int z){set({29,10,z},B::Copper_Cell);set({29,10,z},B::Air);};
  bool guarded=true,dual=true,fork=true;
  for(int tick=0;tick<50;++tick){
   if(tick==0){pulse(3);pulse(3);pulse(7);pulse(10);}
   if(tick==10)set({35,10,11},B::Air);
   if(tick==12){pulse(3);pulse(7);pulse(10);}
   logic.step(access);
   const auto on=[&](int z){return w.blocks[key({36,10,z})].first==B::Memory_Lantern_On;};
   dual&=on(3)==(tick>=12);fork&=on(7)==(tick<12);guarded&=on(10)==(tick<12);
   for(int z:{3,7,10})std::cout<<"REF wire_solid_ordered_bulb "<<tick<<' '<<z<<' '<<on(z)<<'\n';
  }
  check(dual,"Java 26.4 two pulses through one solid toggle a bulb twice",total,passed);
  check(fork,"Java 26.4 one source pulse via two wires into one solid toggles once",total,passed);
  check(guarded,"Java 26.4 a second driver on the same solid masks false bulb edges",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};
  Logic_Manager logic;auto access=w.access();
  const glm::ivec3 bulb{36,10,3},wire3{34,10,3},wire5{36,10,5},src{29,10,3};
  for(int x=29;x<=36;++x)for(int z=3;z<=6;++z)w.set({x,9,z},B::Stone);
  w.set({35,10,3},B::Stone);w.set({36,10,4},B::Stone);
  w.set(bulb,B::Memory_Lantern);logic.track(bulb);
  const auto wire=[&](int x,int z){const glm::ivec3 p{x,10,z};w.set(p,B::Copper_Wire);logic.track(p);};
  for(int x=30;x<=34;++x)wire(x,3);
  for(int z=4;z<=6;++z)wire(30,z);
  for(int x=31;x<=36;++x)wire(x,6);
  wire(36,5);
  logic.step(access);
  const auto set=[&](B t){const auto prev=w.blocks[key(src)];w.set(src,t);logic.notify_block_changed(src,t,0,access,prev);};
  const auto pulse=[&]{set(B::Copper_Cell);set(B::Air);};
  bool bulb_ok=true,powers=true;
  for(int tick=0;tick<50;++tick){
   if(tick==0){pulse();pulse();}
   if(tick==12)pulse();
   if(tick==24)set(B::Copper_Cell);
   if(tick==32)set(B::Air);
   logic.step(access);
   const bool lit=w.blocks[key(bulb)].first==B::Memory_Lantern_On;
   const int a=logic.wire_signal(wire3).value_or(0),b=logic.wire_signal(wire5).value_or(0);
   bulb_ok&=lit==(tick>=12&&tick<24);
   powers&=a==(tick>=24&&tick<32?11:0)&&b==(tick>=24&&tick<32?5:0);
   std::cout<<"REF wire_solid_multiface "<<tick<<" bulb "<<lit<<'\n';
   std::cout<<"REF wire_solid_multiface "<<tick<<" wire3 "<<a<<'\n';
   std::cout<<"REF wire_solid_multiface "<<tick<<" wire5 "<<b<<'\n';
  }
  check(bulb_ok,"Java 26.4 a two-face bulb sees two pulses even when each pulse feeds both faces",total,passed);
  check(powers,"both solid-fed branches receive only their measured steady power",total,passed);
 }

 {

 using B=Block_Types;
 World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;auto access=w.access();
 const auto set=[&](glm::ivec3 p,B t,uint8_t meta=0){
  const auto previous=w.blocks[key(p)];w.set(p,t,meta);
  logic.notify_block_changed(p,t,meta,access,previous);
 };
 for(int z:{3,7,10,13}){
  w.set({14,9,z},B::Stone);
  w.set({15,9,z},B::Stone);
  w.set({14,10,z},B::Copper_Meter,Block_Meta::facing_east);logic.track({14,10,z});
  w.set({15,10,z},B::Copper_Wire);logic.track({15,10,z});
 }
 logic.step(access);
 bool exact=true,checkpoint_ok=false;
 for(int tick=0;tick<10;++tick){
  if(tick==0){
   for(int z:{3,7,10,13})set({13,10,z},B::Copper_Cell);
   set({14,10,7},B::Air);
  }
  if(tick==1){
   set({14,10,7},B::Copper_Meter,Block_Meta::facing_east);
   set({14,10,10},B::Air);set({13,10,10},B::Air);
   set({13,10,13},B::Air);
  }
  if(tick==3)set({14,10,10},B::Copper_Meter,Block_Meta::facing_east);
  if(tick==4)set({13,10,10},B::Copper_Cell);
  logic.step(access);
  if(tick==0){
   std::stringstream checkpoint;logic.save(checkpoint);
   const auto b=checkpoint.str();
   Logic_Manager restored;
   checkpoint_ok=b.starts_with("OC_COPPER 25 ")&&
    b.find("\nK 14 10 7 2 ")!=std::string::npos&&
    b.find("\nN 14 10 7\n")==std::string::npos&&restored.load(checkpoint);
   if(checkpoint_ok)logic=std::move(restored);
  }
  for(int z:{3,7,10,13}){
   const auto [t,m]=w.blocks[key({14,10,z})];
   const int got=t==B::Air?-1:((m>>4u)>0);
   const int want=z==13?0:z==3?(tick>=2):z==7?(tick==0?-1:(tick>=2)):
       (tick==1||tick==2?-1:(tick>=6));
   exact&=got==want;
   std::cout<<"REF comparator_queued_gap "<<tick<<' '<<z<<' '<<got<<'\n';
  }
 }
  check(exact,"Java 26.4 comparator deadline survives removal and expires in its original slot",total,passed);
  check(checkpoint_ok,"a parked comparator deadline survives checkpoint while its cell is empty",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  auto access=w.access();bool filled=false;
  access.container_signal=[&](glm::ivec3 p)->std::optional<int>{
   if(p.y!=10||p.x!=(p.z>=10?12:13))return std::nullopt;
   return filled?1:0;
  };
  const auto set=[&](glm::ivec3 p,B t,uint8_t meta=0){
   const auto previous=w.blocks[key(p)];w.set(p,t,meta);
   logic.notify_block_changed(p,t,meta,access,previous);
  };
  for(int z:{3,7,10,13}){
   w.set({14,9,z},B::Stone);
   w.set({15,9,z},B::Stone);
   w.set({z>=10?12:13,10,z},B::Chest);
   if(z>=10)w.set({13,10,z},B::Stone);
   w.set({14,10,z},B::Copper_Meter,Block_Meta::facing_east);logic.track({14,10,z});
   w.set({15,10,z},B::Copper_Wire);logic.track({15,10,z});
  }
  logic.step(access);
  bool exact=true,checkpoint_ok=false;
  for(int tick=0;tick<10;++tick){
   if(tick==0){
    filled=true;
    for(int z:{7,13})set({14,10,z},B::Air);
   }
   if(tick==1)for(int z:{7,13})set({14,10,z},B::Copper_Meter,Block_Meta::facing_east);
   logic.step(access);
   if(tick==0){
    std::stringstream snapshot;logic.save(snapshot);const auto saved=snapshot.str();
    Logic_Manager restored;
    checkpoint_ok=saved.find("\nK 14 10 7 2 ")!=std::string::npos&&
                  saved.find("\nK 14 10 13 2 ")!=std::string::npos&&restored.load(snapshot);
    if(checkpoint_ok)logic=std::move(restored);
   }
   for(int z:{3,7,10,13}){
    const auto [t,m]=w.blocks[key({14,10,z})];
    const int got=t==B::Air?-1:((m>>4u)>0);
    const int want=tick==0&&(z==7||z==13)?-1:(tick>=2);
    exact&=got==want;
    std::cout<<"REF analog_comparator_queued_gap "<<tick<<' '<<z<<' '<<got<<'\n';
   }
  }
  check(exact,"Java 26.4 queued comparator inventory sample can cross one solid and survive removal",total,passed);
  check(checkpoint_ok,"direct and through-solid analog deadlines survive a checkpoint",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  auto access=w.access();std::set<int> filled;
  access.container_signal=[&](glm::ivec3 p)->std::optional<int>{
   if(p.y!=10||p.x!=(p.z>=10?12:13))return std::nullopt;
   return filled.contains(p.z)?1:0;
  };
  const auto set=[&](glm::ivec3 p,B t,uint8_t meta=0){
   const auto previous=w.blocks[key(p)];w.set(p,t,meta);
   logic.notify_block_changed(p,t,meta,access,previous);
  };
  const auto fill=[&](int z,bool value){
   if(value)filled.insert(z);else filled.erase(z);
   logic.notify_chest_signal(access,{z>=10?12:13,10,z});
  };
  for(int z:{3,7,10,13}){
   w.set({14,9,z},B::Stone);
   w.set({15,9,z},B::Stone);
   w.set({z>=10?12:13,10,z},B::Chest);
   if(z>=10)w.set({13,10,z},B::Stone);
   w.set({14,10,z},B::Copper_Meter,Block_Meta::facing_east);logic.track({14,10,z});
   w.set({15,10,z},B::Copper_Wire);logic.track({15,10,z});
  }
  logic.step(access);
  bool exact=true,checkpoint_ok=false;
  for(int tick=0;tick<10;++tick){
   if(tick==0){
    for(int z:{7,13}){fill(z,true);fill(z,false);set({14,10,z},B::Air);}
    std::stringstream snapshot;logic.save(snapshot);const auto saved=snapshot.str();
    Logic_Manager restored;
    checkpoint_ok=saved.find("\nK 14 10 7 3 ")!=std::string::npos&&
                  saved.find("\nK 14 10 13 3 ")!=std::string::npos&&restored.load(snapshot);
    if(checkpoint_ok)logic=std::move(restored);
   }
   if(tick==1){
    for(int z:{7,13})set({14,10,z},B::Copper_Meter,Block_Meta::facing_east);
    for(int z:{3,7,10,13})fill(z,true);
   }
   logic.step(access);
   for(int z:{3,7,10,13}){
    const auto [t,m]=w.blocks[key({14,10,z})];
    const int got=t==B::Air?-1:((m>>4u)>0);
    const bool removed=z==7||z==13;
    const int want=removed&&tick==0?-1:(tick>=(removed?2:3));
    exact&=got==want;
    std::cout<<"REF analog_comparator_edit_order "<<tick<<' '<<z<<' '<<got<<'\n';
   }
  }
  check(exact,"Java 26.4 comparator keeps the first chest event after same-tick reversal",total,passed);
  check(checkpoint_ok,"a reversed inventory edit preserves both deadlines in a pre-tick checkpoint",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  auto access=w.access();std::set<int> filled;
  std::set<int> primed{3,10};
  access.container_signal=[&](glm::ivec3 p)->std::optional<int>{
   if(p.y!=10||p.x!=(p.z>=10?12:13))return std::nullopt;
   return filled.contains(p.z)?1:0;
  };
  const auto set=[&](glm::ivec3 p,B t,uint8_t meta=0){
   const auto previous=w.blocks[key(p)];w.set(p,t,meta);
   logic.notify_block_changed(p,t,meta,access,previous);
  };
  for(int z:{3,7,10,13}){
   const int cx=z>=10?12:13;
   w.set({14,9,z},B::Stone);
   w.set({cx,10,z},B::Chest);
   if(z>=10)w.set({13,10,z},B::Stone);
   if(primed.contains(z)){w.set({cx-1,10,z},B::Hopper);w.set({cx-2,10,z},B::Copper_Cell);}
   w.set({14,10,z},B::Copper_Meter,Block_Meta::facing_east);logic.track({14,10,z});
  }
  int tick=-1;
  bool exact=true;
  const auto chest_phase=[&](const std::function<bool(glm::ivec3)>& powered,
                             const std::function<void(glm::ivec3)>& chest_changed){
   // Compare the Java checkpoint before block entities run; this callback
   // supplies a deterministic successful transfer at the actual hopper phase.
   if(tick>=0)for(int z:{3,7,10,13}){
    const auto [t,m]=w.blocks[key({14,10,z})];
    const int got=(m>>4u)>0;
    const bool has=filled.contains(z);
    exact&=got==(tick>=2)&&has==(z==3||z==10?tick>=1:true);
    std::cout<<"REF analog_hopper_timing "<<tick<<' '<<z<<' '<<got<<' '<<has<<'\n';
   }
   for(int z:{3,10}){
    const int cx=z>=10?12:13;
    if(primed.contains(z)&&!powered({cx-1,10,z})){
     primed.erase(z);filled.insert(z);chest_changed({cx,10,z});
    }
   }
  };
  access.update_hoppers=chest_phase;
  logic.step(access);
  for(tick=0;tick<10;++tick){
   if(tick==0){
    set({11,10,3},B::Air);set({10,10,10},B::Air);
    for(int z:{7,13}){filled.insert(z);logic.notify_chest_signal(access,{z>=10?12:13,10,z});}
   }
   logic.step(access);
  }
  check(exact,"Java 26.4 chest comparator uses same deadline for hopper and direct insertion",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  auto access=w.access();std::set<int> filled;
  access.container_signal=[&](glm::ivec3 p)->std::optional<int>{
   if(p.y!=10||p.x!=(p.z>=10?12:13))return std::nullopt;
   return filled.contains(p.z)?1:0;
  };
  const auto set=[&](glm::ivec3 p,B t,uint8_t meta=0){
   const auto previous=w.blocks[key(p)];w.set(p,t,meta);
   logic.notify_block_changed(p,t,meta,access,previous);
  };
  for(int z:{3,7,10,13}){
   const int cx=z>=10?12:13;
   w.set({14,9,z},B::Stone);
   w.set({cx,10,z},B::Chest);
   if(z>=10)w.set({13,10,z},B::Stone);
   if(z==3||z==10){
    w.set({cx-1,10,z},B::Copper_Dropper,Block_Meta::facing_east);
    logic.track({cx-1,10,z});
   }
   w.set({14,10,z},B::Copper_Meter,Block_Meta::facing_east);
   logic.track({14,10,z});
  }
  access.fire_actuator=[&](glm::ivec3 p,B t,uint8_t){
   Logic_Manager::Actuator_Result result{true};
   if(t==B::Copper_Dropper){filled.insert(p.z);result.container=p+glm::ivec3(1,0,0);}
   return result;
  };
  logic.step(access);
  bool exact=true;
  for(int tick=0;tick<10;++tick){
   if(tick==0){set({11,10,3},B::Copper_Cell);set({10,10,10},B::Copper_Cell);}
   if(tick==4)for(int z:{7,13}){filled.insert(z);logic.notify_chest_signal(access,{z>=10?12:13,10,z});}
   logic.step(access);
   for(int z:{3,7,10,13}){
    const auto [t,m]=w.blocks[key({14,10,z})];
    const int got=(m>>4u)>0;
    const bool has=filled.contains(z);
    exact&=got==(tick>=6)&&has==(tick>=4);
    std::cout<<"REF analog_dropper_timing "<<tick<<' '<<z<<' '<<got<<' '<<has<<'\n';
   }
  }
  check(exact,"Java 26.4 comparator uses the dropper commit tick, not the next inventory poll",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  auto access=w.access();std::set<int> filled;
  access.container_signal=[&](glm::ivec3 p)->std::optional<int>{
   if(p.y!=10||p.x!=(p.z>=10?12:13))return std::nullopt;
   return filled.contains(p.z)?1:0;
  };
  const auto set=[&](glm::ivec3 p,B t,uint8_t meta=0){
   const auto previous=w.blocks[key(p)];w.set(p,t,meta);
   logic.notify_block_changed(p,t,meta,access,previous);
  };
  for(int z:{3,7,10,13}){
   const int cx=z>=10?12:13;
   w.set({14,9,z},B::Stone);
   w.set({cx,10,z},B::Chest);
   if(z>=10)w.set({13,10,z},B::Stone);
   if(z==3||z==10){
    w.set({cx-1,10,z},B::Copper_Assembler,Block_Meta::facing_east);
    logic.track({cx-1,10,z});
   }
   w.set({14,10,z},B::Copper_Meter,Block_Meta::facing_east);
   logic.track({14,10,z});
  }
  access.fire_actuator=[&](glm::ivec3 p,B t,uint8_t){
   Logic_Manager::Actuator_Result result{true};
   if(t==B::Copper_Assembler){filled.insert(p.z);result.container=p+glm::ivec3(1,0,0);}
   return result;
  };
  logic.step(access);
  bool exact=true;
  for(int tick=0;tick<10;++tick){
   if(tick==0){set({11,10,3},B::Copper_Cell);set({10,10,10},B::Copper_Cell);}
   if(tick==4)for(int z:{7,13}){filled.insert(z);logic.notify_chest_signal(access,{z>=10?12:13,10,z});}
   logic.step(access);
   for(int z:{3,7,10,13}){
    const auto [t,m]=w.blocks[key({14,10,z})];
    const int got=(m>>4u)>0;
    const bool has=filled.contains(z);
    exact&=got==(tick>=6)&&has==(tick>=4);
    std::cout<<"REF analog_crafter_timing "<<tick<<' '<<z<<' '<<got<<' '<<has<<'\n';
   }
  }
  check(exact,"Java 26.4 comparator uses the crafter commit tick, not the next inventory poll",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  auto access=w.access();std::set<int> filled;
  access.container_signal=[&](glm::ivec3 p)->std::optional<int>{
   if(p.y!=10||p.x!=(p.z>=10?12:13))return std::nullopt;
   return filled.contains(p.z)?1:0;
  };
  const auto set=[&](glm::ivec3 p,B t,uint8_t meta=0){
   const auto previous=w.blocks[key(p)];w.set(p,t,meta);
   logic.notify_block_changed(p,t,meta,access,previous);
  };
  for(int z:{3,10}){
   const int cx=z>=10?12:13;
   w.set({14,9,z},B::Stone);
   w.set({cx,10,z},B::Furnace);
   if(z>=10)w.set({13,10,z},B::Stone);
   if(z==3||z==10){
    w.set({cx-1,10,z},B::Copper_Dropper,Block_Meta::facing_east);
    logic.track({cx-1,10,z});
   }
   w.set({14,10,z},B::Copper_Meter,Block_Meta::facing_east);
   logic.track({14,10,z});
  }
  access.fire_actuator=[&](glm::ivec3 p,B t,uint8_t){
   Logic_Manager::Actuator_Result result{true};
   if(t==B::Copper_Dropper){filled.insert(p.z);result.container=p+glm::ivec3(1,0,0);}
   return result;
  };
  logic.step(access);
  bool exact=true;
  for(int tick=0;tick<10;++tick){
   if(tick==0){set({11,10,3},B::Copper_Cell);set({10,10,10},B::Copper_Cell);}
   logic.step(access);
   for(int z:{3,10}){
    const auto [t,m]=w.blocks[key({14,10,z})];
    const int got=(m>>4u)>0;
    const bool has=filled.contains(z);
    exact&=got==(tick>=6)&&has==(tick>=4);
    std::cout<<"REF analog_furnace_fill "<<tick<<' '<<z<<' '<<got<<' '<<has<<'\n';
   }
  }
  check(exact,"Java 26.4 furnace comparator runs two ticks after the dropper adds fuel",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  auto access=w.access();std::set<int> filled;
  std::set<int> primed{3,10};
  access.container_signal=[&](glm::ivec3 p)->std::optional<int>{
   if(p.y!=10||p.x!=(p.z>=10?12:13))return std::nullopt;
   return filled.contains(p.z)?1:0;
  };
  const auto set=[&](glm::ivec3 p,B t,uint8_t meta=0){
   const auto previous=w.blocks[key(p)];w.set(p,t,meta);
   logic.notify_block_changed(p,t,meta,access,previous);
  };
  for(int z:{3,10}){
   const int cx=z>=10?12:13;
   w.set({14,9,z},B::Stone);
   w.set({cx,10,z},B::Furnace);
   if(z>=10)w.set({13,10,z},B::Stone);
   if(primed.contains(z)){w.set({cx-1,10,z},B::Hopper);w.set({cx-2,10,z},B::Copper_Cell);}
   w.set({14,10,z},B::Copper_Meter,Block_Meta::facing_east);logic.track({14,10,z});
  }
  int tick=-1;
  bool exact=true;
  const auto chest_phase=[&](const std::function<bool(glm::ivec3)>& powered,
                             const std::function<void(glm::ivec3)>& container_changed){
   // Compare the Java checkpoint before block entities run; this callback
   // supplies a deterministic successful transfer at the actual hopper phase.
   if(tick>=0)for(int z:{3,10}){
    const auto [t,m]=w.blocks[key({14,10,z})];
    const int got=(m>>4u)>0;
    const bool has=filled.contains(z);
    exact&=got==(tick>=2)&&has==(tick>=1);
    std::cout<<"REF analog_furnace_hopper "<<tick<<' '<<z<<' '<<got<<' '<<has<<'\n';
   }
   for(int z:{3,10}){
    const int cx=z>=10?12:13;
    if(primed.contains(z)&&!powered({cx-1,10,z})){
     primed.erase(z);filled.insert(z);container_changed({cx,10,z});
    }
   }
  };
  access.update_hoppers=chest_phase;
  logic.step(access);
  for(tick=0;tick<10;++tick){
   if(tick==0){
    set({11,10,3},B::Air);set({10,10,10},B::Air);
   }
   logic.step(access);
  }
  check(exact,"Java 26.4 furnace comparator runs from the hopper fuel transfer tick",total,passed);
 }

 {
  using namespace Block_Meta;
  const bool ordered=Hopper::paired_partner_first(facing_north,facing_north,1,0)&&
   Hopper::paired_partner_first(facing_south,facing_south,-1,0)&&
   Hopper::paired_partner_first(facing_east,facing_east,0,1)&&
   Hopper::paired_partner_first(facing_west,facing_west,0,-1)&&
   !Hopper::paired_partner_first(facing_north,facing_south,1,0)&&
   !Hopper::paired_partner_first(facing_north,facing_north,0,-1)&&
   !Hopper::paired_partner_first(facing_north,facing_north,-1,0);
  check(ordered,"paired chest automation chooses the right half from either side, preserving legacy pairs",total,passed);

 }

 {
  Block_Entity src,first,second;
  src.type=Block_Entity_Type::Hopper;first.type=second.type=Block_Entity_Type::Chest;
  src.slots={{Block_Types::Stone,1},{Block_Types::Gold_Ingot,1}};
  first.slots={{Block_Types::Gold_Ingot,1}};
  second.slots.resize(1);
  const bool retained_order=Hopper::push_paired_chest(src,first,second)&&src.slots[0].is_empty()&&
   src.slots[1].count==1&&first.slots[0].count==1&&second.slots[0].type==Block_Types::Stone;
  check(retained_order,"source slot order wins even if a later slot could insert in the first half",total,passed);

  first.type=second.type=Block_Entity_Type::Signal_Chest;
  first.slots.assign(1,{Block_Types::Gold_Ingot,63});
  second.slots.assign(1,{Block_Types::Air,0});
  src.slots={{Block_Types::Stone,1},{Block_Types::Gold_Ingot,1}};
  const bool gave_to_second=Hopper::push_paired_chest(src,first,second)&&
   src.slots[0].is_empty()&&src.slots[1].count==1&&first.slots[0].count==63&&
   second.slots[0].type==Block_Types::Stone&&second.slots[0].count==1;
  const bool filled_first=Hopper::push_paired_chest(src,first,second)&&
   src.slots[1].is_empty()&&first.slots[0].count==64;
  check(gave_to_second&&filled_first,"hopper uses both halves of a signal chest in source and destination slot order",total,passed);

  second.type=Block_Entity_Type::Chest;
  second.slots.assign(1,{Block_Types::Air,0});
  src.slots={{Block_Types::Stone,1}};
  const bool rejected= !Hopper::push_paired_chest(src,first,second)&&
   src.slots[0].count==1&&second.slots[0].is_empty();
  check(rejected,"paired hopper never transfers into a mixed signal and ordinary chest",total,passed);
 }

 {
  using B=Block_Types;
  using F=Hopper::Infusion_Face;
  using namespace Block_Entity_Slots;
  auto stand=Block_Entity::make(Block_Entity_Type::Infusion_Station);
  auto hopper=Block_Entity::make(Block_Entity_Type::Hopper);
  Item_Stack ember{B::Nether_Ember,2},water{B::Water_Flask,4},fuel{B::Cinder_Salt,2},
      stone{B::Stone,2},glass{B::Empty_Flask,1};
  check(!Hopper::insert_infusion(water,stand,F::Top)&&!Hopper::insert_infusion(glass,stand,F::Top)&&
   !Hopper::insert_infusion(ember,stand,F::Side)&&
   Hopper::insert_infusion(stone,stand,F::Top)&&stand.slots[infusion_reagent].type==B::Stone&&stone.count==1,
   "Java 26.4 brewing stand: top accepts material but not flasks; side rejects ingredients",total,passed);
  stand.slots[infusion_reagent]={};
  bool flask_levels=Copper_Meter::infusion_fullness(stand)==0;
  for(const auto level:{3,6,9}){
    flask_levels=flask_levels&&Hopper::insert_infusion(water,stand,F::Side)&&Copper_Meter::infusion_fullness(stand)==level;
  }
  check(flask_levels&&!Hopper::insert_infusion(water,stand,F::Side)&&water.count==1,
   "Java 26.4 brewing stand: side fills three separate vessels; comparator levels are 3/6/9",total,passed);
  const bool fuel_and_ingredient=Hopper::insert_infusion(fuel,stand,F::Side)&&Hopper::insert_infusion(ember,stand,F::Top);
  for(int i=0;i<3;++i)flask_levels=flask_levels&&Hopper::pull(stand,hopper);
  check(fuel_and_ingredient&&flask_levels&&!Hopper::pull(stand,hopper)&&hopper.slots[0].count==3&&
   stand.slots[infusion_reagent].count==1&&stand.slots[infusion_fuel].count==1,
   "Java 26.4 brewing stand: lower hopper takes vessels but not ingredients or fuel",total,passed);
  stand.slots[infusion_reagent]=stand.slots[infusion_fuel]={};
  stand.slots[infusion_legacy]={B::Alchemy_Base,64};
  check(Copper_Meter::infusion_fullness(stand)==0&&Hopper::insert_infusion(glass,stand,F::Side)&&
   Copper_Meter::infusion_fullness(stand)==1&&Hopper::pull(stand,hopper),
   "Java 26.4 brewing stand: empty glass fits sideways, comparator reports 1; legacy lane stays manual",total,passed);

  Item_Stack top_fuel{B::Cinder_Salt,1},bottom_fuel{B::Cinder_Salt,1};
  bool other_faces=Hopper::insert_infusion(top_fuel,stand,F::Top)&&stand.slots[infusion_reagent].type==B::Cinder_Salt&&
   stand.slots[infusion_fuel].is_empty()&&top_fuel.is_empty();
  stand.slots[infusion_reagent]={};
  other_faces=other_faces&&Hopper::insert_infusion(bottom_fuel,stand,F::Bottom)&&
   stand.slots[infusion_reagent].type==B::Cinder_Salt&&stand.slots[infusion_fuel].is_empty()&&
   Hopper::insert_infusion(water,stand,F::Bottom)&&stand.slots[infusion_vessels[0]].type==B::Water_Flask;
  check(other_faces,"Java 26.4 brewing stand: lower dropper can supply a flask, top and bottom feed powder to ingredient lane",total,passed);
  stand.slots[infusion_reagent]={B::Empty_Flask,1};
  check(Hopper::pull(stand,hopper)&&stand.slots[infusion_reagent].count==1&&
   Hopper::pull(stand,hopper)&&stand.slots[infusion_reagent].is_empty(),
   "Java 26.4 brewing stand: lower hopper collects an empty flask returned to the ingredient slot after vessels",total,passed);
 }

 {
  using B=Block_Types;
  auto dispenser=Block_Entity::make(Block_Entity_Type::Copper_Dispenser);
  dispenser.slots[4]={B::Empty_Flask,1};
  namespace DF=Dispenser_Flask;
  const auto plain=DF::plan(B::Empty_Flask,B::Water,1,Block_Shape::None);
  const auto wet=DF::plan(B::Empty_Flask,B::Stone_Slab,Waterlogged::fill(0),Block_Shape::Slab);
  const auto muddy=DF::plan(B::Water_Flask,B::Dirt,0,Block_Shape::None);
  check(plain&&wet&&muddy&&plain->replacement==B::Air&&wet->replacement==B::Air&&muddy->replacement==B::Mud&&
   !DF::plan(B::Empty_Flask,B::Stone_Slab,0,Block_Shape::Slab)&&
   !DF::plan(B::Empty_Flask,Cauldron_Logic::block,3,Block_Shape::Cauldron)&&
   !DF::plan(B::Empty_Flask,B::Lava,0,Block_Shape::None)&&
   !DF::plan(B::Water_Flask,B::Grass,0,Block_Shape::None)&&
   !DF::plan(B::Healing_Draught,B::Dirt,0,Block_Shape::None),
   "Java 26.4.1 flask target matrix uses water fluid states, not cauldrons; only water wets dirt",total,passed);
  auto refuse=[](const Item_Stack&,std::function<void()>&){return false;};
  auto no_edit=[](B){return false;};
  check(plain&&DF::commit(dispenser,4,*plain,refuse,no_edit)&&dispenser.slots[4].type==B::Water_Flask&&
   dispenser.slots[0].is_empty(),"Java 26.4 dispenser fills the only empty flask in place",total,passed);
  dispenser.slots[4]={B::Empty_Flask,2};
  dispenser.slots[0]={B::Water_Flask,1};
  check(wet&&DF::commit(dispenser,4,*wet,refuse,no_edit)&&dispenser.slots[4].type==B::Empty_Flask&&
   dispenser.slots[4].count==1&&dispenser.slots[0].count==1&&dispenser.slots[1].type==B::Water_Flask,
   "Java 26.4 dispenser places a filled flask from a stack in the first free slot",total,passed);
  for(auto& slot:dispenser.slots)slot={B::Stone,64};
  dispenser.slots[4]={B::Empty_Flask,2};
  int drops=0;
  const auto prepare=[&](const Item_Stack& item,std::function<void()>& publish){
   if(item.type!=B::Water_Flask||item.count!=1||dispenser.slots[4].count!=2)return false;
   publish=[&]{++drops;};return true;
  };
  const bool preserved=plain&&!DF::commit(dispenser,4,*plain,refuse,no_edit)&&dispenser.slots[4].count==2;
  const bool filled=plain&&DF::commit(dispenser,4,*plain,prepare,no_edit);
  check(preserved&&filled&&drops==1&&dispenser.slots[4].count==1,
   "full dispenser only removes a flask after its filled replacement is committed",total,passed);
  dispenser.slots[4]={B::Water_Flask,2};
  dispenser.slots[1]={B::Empty_Flask,5};
  B block=B::Dirt;int edits=0;
  auto wet_soil=[&](B converted){++edits;block=converted;return true;};
  const bool blocked=muddy&&!DF::commit(dispenser,4,*muddy,refuse,no_edit)&&dispenser.slots[4].count==2&&dispenser.slots[1].count==5;
  const bool merged=muddy&&DF::commit(dispenser,4,*muddy,refuse,wet_soil)&&dispenser.slots[4].count==1&&dispenser.slots[1].count==6;
  check(blocked&&merged&&block==B::Mud&&edits==1,
   "stacked mud conversion preserves inventory on edit refusal, then returns the empty bottle to a matching stack",total,passed);
  dispenser.slots[4]={B::Water_Flask,2};
  dispenser.slots[1].custom_name="test";
  block=B::Dirt;edits=0;drops=0;
  const auto empty_ejection=[&](const Item_Stack& item,std::function<void()>& publish){
    if(item.type!=B::Empty_Flask)return false;
    publish=[&]{if(block==B::Mud)++drops;};return true;
  };
  const bool no_room=muddy&&!DF::commit(dispenser,4,*muddy,refuse,wet_soil)&&edits==0&&block==B::Dirt&&dispenser.slots[4].count==2;
  const bool edit_refused=muddy&&!DF::commit(dispenser,4,*muddy,empty_ejection,no_edit)&&drops==0&&dispenser.slots[4].count==2;
  const bool completed=muddy&&DF::commit(dispenser,4,*muddy,empty_ejection,wet_soil)&&dispenser.slots[4].count==1;
  check(no_room&&edit_refused&&completed&&block==B::Mud&&edits==1&&drops==1&&dispenser.slots[1].count==6,
    "full dispenser reserves a mud flask remainder before edit and publishes once after successful edit",total,passed);
 }

 {
  using B=Block_Types;
  using Liquid_Bucket::dispenser;
  auto water=dispenser(B::Iron_Bucket,B::Water,0,false);
  auto lava=dispenser(B::Iron_Bucket,B::Lava,0,false);
  auto place_lava=dispenser(B::Lava_Bucket,B::Air,0,false);
  auto same=dispenser(B::Water_Bucket,B::Water,0,false);
  check(water&&water->result==B::Water_Bucket&&water->cell==B::Air&&
   lava&&lava->result==B::Lava_Bucket&&!dispenser(B::Iron_Bucket,B::Water,1,false)&&
   place_lava&&place_lava->cell==B::Lava&&place_lava->result==B::Iron_Bucket&&same&&
   same->cell==B::Water&&same->result==B::Iron_Bucket&&
   !dispenser(B::Water_Bucket,B::Stone,0,false)&&!dispenser(B::Water_Bucket,Cauldron_Logic::block,0,false),
   "Java 26.4 dispenser buckets collect sources, preserve flows and respect blocked destinations",total,passed);
  auto device=Block_Entity::make(Block_Entity_Type::Copper_Dispenser);
  for(auto& s:device.slots)s={B::Stone,64};
  device.slots[0]={B::Iron_Bucket,2};
  int edits=0,drops=0;
  const auto prepare=[&](const Item_Stack& item,std::function<void()>& pub){
   if(item.type!=B::Water_Bucket)return false;pub=[&]{++drops;};return true;
  };
  const auto deny=[](const Item_Stack&,std::function<void()>&){return false;};
  const auto edit=[&]{++edits;return true;};
  const bool preserved=!Dispenser_Exchange::exchange(device,0,B::Water_Bucket,deny,edit)&&
   !Dispenser_Exchange::exchange(device,0,B::Water_Bucket,prepare,[]{return false;})&&
   edits==0&&drops==0&&device.slots[0].count==2;
  const bool committed=Dispenser_Exchange::exchange(device,0,B::Water_Bucket,prepare,edit)&&
   edits==1&&drops==1&&device.slots[0].count==1&&device.slots[0].type==B::Iron_Bucket;
  check(preserved&&committed,"dispenser bucket exchanges edit the liquid and publish the filled bucket once or do neither",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  const glm::ivec3 chest{10,10,10},side_lamp{11,10,10},down_lamp{11,9,10},
      observer{10,10,9},meter{9,10,10},wire{10,10,11},second_wire{10,10,12};
  w.set(chest,B::Signal_Chest);
  w.set({10,9,10},B::Stone);
  w.set({9,9,10},B::Stone);
  w.set({10,9,11},B::Stone);w.set({10,9,12},B::Stone);
  w.set(side_lamp,B::Copper_Lamp);w.set(down_lamp,B::Copper_Lamp);
  w.set(observer,B::Observer,Block_Meta::facing_south);
  w.set(meter,B::Copper_Meter,Block_Meta::facing_west);
  w.set(wire,B::Copper_Wire);w.set(second_wire,B::Copper_Wire);
  for(auto p:{side_lamp,down_lamp,observer,meter,wire,second_wire})logic.track(p);
  auto access=w.access();int fill=0;
  access.container_signal=[&](glm::ivec3 p)->std::optional<int>{return p==chest?std::optional<int>{fill}:std::nullopt;};
  const auto lamp=[&](glm::ivec3 p){return w.blocks[key(p)].first==B::Copper_Lamp_On;};
  const auto observed=[&]{return (w.blocks[key(observer)].second&Block_Meta::active_bit)!=0;};
  bool observer_off=true;
  logic.step(access);
  logic.open_signal_chest(access,chest);
  for(int n=0;n<6;++n){logic.step(access);observer_off&=!observed();}
  check(lamp(side_lamp)&&lamp(down_lamp)&&logic.wire_signal(wire).value_or(0)==1&&logic.wire_signal(second_wire).value_or(0)==0,
        "single viewer supplies one signal, strongly downward, with ordinary wire attenuation",total,passed);
  check((w.blocks[key(meter)].second>>4u)==0&&observer_off,
        "opening a signal chest does not change comparator fullness or generate observer pulses",total,passed);
  fill=7; for(int n=0;n<4;++n)logic.step(access);
  check((w.blocks[key(meter)].second>>4u)==7,"a signal chest comparator reads inventory fullness",total,passed);
  std::stringstream saved;logic.save(saved);
  Logic_Manager restored;
  bool restored_off=restored.load(saved);
  check(w.blocks[key(chest)].second==0,"open signal never writes durable block metadata",total,passed);
  if(restored_off){
   for(int n=0;n<7;++n)restored.step(access);
   restored_off=!lamp(side_lamp)&&!lamp(down_lamp)&&restored.wire_signal(wire).value_or(0)==0;
  }
  check(restored_off,"reloading clears open-inventory signal without touching the items",total,passed);
  logic.open_signal_chest(access,std::nullopt);
  for(int n=0;n<7;++n){logic.step(access);observer_off&=!observed();}
  check(!lamp(side_lamp)&&!lamp(down_lamp)&&observer_off&&logic.wire_signal(wire).value_or(0)==0,
        "closing clears the signal without a block-state event",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0},{1,0,0}};Logic_Manager logic;
  const glm::ivec3 a{31,10,10},b{32,10,10},left_lamp{30,10,10},right_lamp{33,10,10};
  w.set(a,B::Signal_Chest);w.set(b,B::Signal_Chest);
  w.set(left_lamp,B::Copper_Lamp);w.set(right_lamp,B::Copper_Lamp);
  logic.track(left_lamp);logic.track(right_lamp);
  auto access=w.access();
  const auto is_on=[&](glm::ivec3 p){return w.blocks[key(p)].first==B::Copper_Lamp_On;};
  logic.step(access);
  logic.open_signal_chest(access,a,b);
  logic.step(access);
  check(is_on(left_lamp)&&is_on(right_lamp),"both halves of one open chest signal across a loaded chunk boundary",total,passed);
  w.set(b,B::Chest);
  logic.notify_block_changed(b,B::Chest,0,access,Logic_Manager::Previous_Block{B::Signal_Chest,0});
  for(int n=0;n<7;++n)logic.step(access);
  check(is_on(left_lamp)&&!is_on(right_lamp),"removing one signal block cannot power its replacement",total,passed);
  logic.open_signal_chest(access,a,b);
  logic.open_signal_chest(access,std::nullopt);
  for(int n=0;n<7;++n)logic.step(access);
  check(!is_on(left_lamp)&&!is_on(right_lamp),"closing unpowers both positions even after one half was replaced",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  auto a=w.access();
  for(int z:{3,9}){
   w.set({7,10,z},B::Signal_Chest);
   for(int x=7;x<=10;++x)w.set({x,9,z},B::Stone);
   w.set({8,10,z},B::Copper_Wire);logic.track({8,10,z});
   if(z==9){w.set({9,10,z},B::Copper_Wire);logic.track({9,10,z});}
   const int meter=z==3?9:10;
   w.set({meter,10,z},B::Repeater,Block_Meta::facing_east);logic.track({meter,10,z});
  }
  logic.step(a);
  for(int z:{3,9}){
   logic.open_signal_chest(a,glm::ivec3{7,10,z});
   logic.open_signal_chest(a,std::nullopt);
  }
  bool near_on=false,far_on=false,quiet=false;
  for(int tick=0;tick<8;++tick){
   logic.step(a);
   const bool close=w.blocks[key({9,10,3})].first==B::Repeater_On;
   const bool far=w.blocks[key({10,10,9})].first==B::Repeater_On;
   near_on|=close;far_on|=far;
   quiet=!close&&!far;
   std::cout<<"REF short_signal_chest "<<tick<<' '<<close<<' '<<far<<'\n';
  }
  check(near_on&&!far_on&&quiet,"transient signal chest pulses through one wire but cannot power a second",total,passed);
 }

 {
  using B=Block_Types;
  World w;w.loaded_chunks={{0,0,0}};Logic_Manager logic;
  auto a=w.access();
  for(int z:{3,9}){
   w.set({7,10,z},B::Signal_Chest);
   w.set({7,9,z},B::Stone);
   if(z==9)w.set({8,9,z},B::Stone);
   const int x=z==3?8:9;
   w.set({x,8,z},B::Stone);
   w.set({x,9,z},B::Repeater,Block_Meta::facing_east);logic.track({x,9,z});
  }
  logic.step(a);
  for(int z:{3,9}){
   logic.open_signal_chest(a,glm::ivec3{7,10,z});
   logic.open_signal_chest(a,std::nullopt);
  }
  bool near_on=false,far_on=false;
  for(int tick=0;tick<8;++tick){
   logic.step(a);
   const bool one=w.blocks[key({8,9,3})].first==B::Repeater_On;
   const bool two=w.blocks[key({9,9,9})].first==B::Repeater_On;
   near_on|=one;far_on|=two;
   std::cout<<"REF short_signal_chest_relay "<<tick<<' '<<one<<' '<<two<<'\n';
  }
  check(near_on&&!far_on,"short signal chest pulse reaches one supporting conductor but not two",total,passed);
 }

 World bench_world;bench_world.loaded_chunks.insert({0,0,0});
 Logic_Manager bench;
 for(int i=0;i<40000;++i)bench.track({(i+10)*32,0,0});
 for(int i=0;i<64;++i){glm::ivec3 p{i%8,0,(i/8)};bench_world.set(p,Block_Types::Copper_Wire);bench.track(p);}
 auto wa=bench_world.access();
 for(int i=0;i<4;++i)bench.step(wa);
 std::vector<double> timing;for(int sample=0;sample<7;++sample){
  auto t0=std::chrono::steady_clock::now();for(int i=0;i<6;++i)bench.step(wa);
  timing.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t0).count()/6.0);
 }
 std::sort(timing.begin(),timing.end());
 std::cout<<"BENCH dormant=40000 active=64 median_us="<<timing[3]<<" p95_sample_us="<<timing[6]<<" loaded_queries="<<bench_world.load_calls<<"\n";
 // Worst-case control: all tracked nodes are resident; extra indexing must
 // not catastrophically regress the ordinary small-machine workload.
 World dense_world; dense_world.loaded_chunks.insert({0,0,0});Logic_Manager dense;
 for(int x=0;x<16;++x)for(int z=0;z<8;++z){glm::ivec3 p{x,0,z};dense_world.set(p,Block_Types::Copper_Wire);dense.track(p);}
 auto da=dense_world.access();for(int i=0;i<3;++i)dense.step(da);
 std::vector<double> dense_samples;
 for(int sample=0;sample<5;++sample){auto start=std::chrono::steady_clock::now();
   for(int tick=0;tick<5;++tick)dense.step(da);
   dense_samples.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/5.0);
 }
 std::sort(dense_samples.begin(),dense_samples.end());
 std::cout<<"BENCH_DENSE active=128 dormant=0 median_us="<<dense_samples[2]<<"\n";
 std::cout<<"RESULT "<<passed<<"/"<<total<<"\n";
 return passed==total?0:1;
}
