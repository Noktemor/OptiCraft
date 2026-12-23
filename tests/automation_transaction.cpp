// Ограниченный тестовый стенд: реальный Logic_Manager::step и сериализация.
// Заглушки только для GLM, реестра блоков и памяти мира; нет GPU или физики.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <new>
#include "world/logic/Hopper.h"
#include "world/logic/Hopper_Schedule.h"
#include "world/logic/Copper_Automation.h"
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <vector>
#include "world/logic/Logic_Manager.h"
#include "world/blocks/Block_Entity.h"
using K=std::array<int,3>;
Block_Entity_Type block_entity_type_for(Block_Types){return Block_Entity_Type::None;}
Smelting_Registry::Smelting_Registry()=default;
Smelting_Registry& Smelting_Registry::get_instance(){static Smelting_Registry r;return r;}
const Smelting_Recipe* Smelting_Registry::find(Block_Types) const{return nullptr;}
float Smelting_Registry::get_fuel_time(Block_Types)const{return 0.f;}
static int allocation_fail=-1;
void* operator new(std::size_t n){if(allocation_fail==0)throw std::bad_alloc{};if(allocation_fail>0)--allocation_fail;if(auto p=std::malloc(n?n:1))return p;throw std::bad_alloc{};}
void operator delete(void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}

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

using B=Block_Types;using E=Block_Entity_Type;
using Deadlines=std::map<K,uint64_t>;
static void push(Deadlines& deadlines,Block_Entity& src,Block_Entity& dst,bool receiver_ticked,const Hopper_Schedule::Resident_Order& resident){
 const K sender{0,0,0}, receiver{1,0,0};
#ifdef BASELINE
 if(Hopper::push(src,dst,false,Smelting_Registry::get_instance())){deadlines[receiver]=receiver_ticked?107:108;deadlines[sender]=108;}
#else
 Hopper_Schedule::Deadline_Admission a(deadlines,sender),b(deadlines,receiver);
 if(Hopper::push(src,dst,false,Smelting_Registry::get_instance())){
  a.commit(108);b.commit(100+Hopper_Schedule::empty_receiver_delay(resident,receiver,100));
 }
#endif
}
static bool pending(Logic_Manager& logic){std::stringstream s;logic.save(s);return s.good()&&s.str().find("\nA ")!=std::string::npos;}
static bool valid_save(Logic_Manager& logic){std::stringstream s;logic.save(s);Logic_Manager other;return s.good()&&other.load(s);}
int main(){int total=0,passed=0;auto ck=[&](bool b,const char* n){check(b,n,total,passed);};
 // Instantiate fixture registry before arming allocation failure.
 (void)Smelting_Registry::get_instance();(void)get_block_props(B::Stone);
 for(int budget=0;budget<4;++budget){auto src=Block_Entity::make(E::Hopper),dst=Block_Entity::make(E::Hopper);src.slots[0]={B::Stone,2};src.slots[0].custom_name=std::string(100,'x');src.slots[0].enchant_fortune=2;Deadlines deadlines;
 bool failed=false;Hopper_Schedule::Resident_Order resident;resident.insert({0,0,0});resident.insert({1,0,0});
 resident.tick(100,[&](const K& at){if(at!=K{0,0,0})return;
  allocation_fail=budget;try{push(deadlines,src,dst,false,resident);}catch(const std::bad_alloc&){failed=true;}allocation_fail=-1;
 });
 ck(!failed||(src.slots[0].count==2&&dst.slots[0].is_empty()&&deadlines.empty()),"allocation failure preserves stacks and deadlines");
 ck(failed||(src.slots[0].count==1&&dst.slots[0].count==1&&Item_Stack_Transfer::same(src.slots[0],dst.slots[0])&&deadlines.size()==2),"metadata and deadlines committed");
 }
 // Oracle: both real visit orders receive seven remaining absolute ticks,
 // while sender's deadline remains eight.
 for(bool ticked:{false,true}){auto src=Block_Entity::make(E::Hopper),dst=Block_Entity::make(E::Hopper);src.slots[0]={B::Stone,1};Deadlines deadlines;Hopper_Schedule::Resident_Order resident;
 if(ticked)resident.insert({1,0,0});resident.insert({0,0,0});if(!ticked)resident.insert({1,0,0});
 resident.tick(100,[&](const K& at){if(at==K{0,0,0})push(deadlines,src,dst,ticked,resident);});
 ck(src.slots[0].is_empty()&&dst.slots[0].count==1&&deadlines.at({0,0,0})==108&&deadlines.at({1,0,0})==107,"absolute seven-tick receiver deadline");}
 {auto src=Block_Entity::make(E::Hopper),dst=Block_Entity::make(E::Hopper);Deadlines deadlines;Hopper_Schedule::Resident_Order resident;push(deadlines,src,dst,false,resident);ck(deadlines.empty(),"no idle deadline leak");}
 {auto src=Block_Entity::make(E::Hopper),dst=Block_Entity::make(E::Hopper);src.slots[0]={B::Stone,1};for(auto& x:dst.slots)x={B::Stone,64};Deadlines deadlines;Hopper_Schedule::Resident_Order resident;push(deadlines,src,dst,false,resident);ck(deadlines.empty()&&src.slots[0].count==1,"full destination no mutation");}
 // Exercise the REAL scheduler on fixture worlds. The callback models item publication.
 for(auto type:{B::Copper_Dropper,B::Copper_Dispenser})for(int mode=0;mode<3;++mode){
   World world;world.loaded_chunks.insert({0,0,0});Logic_Manager logic;
   const glm::ivec3 p{31,1,1}, lever{30,1,1};world.set(p,type,1);world.set(lever,B::Lever_On);logic.track(p);logic.track(lever);
   int attempts=0,commits=0;bool available=false;auto w=world.access();
   auto fire=[&](glm::ivec3, B, uint8_t)->bool{++attempts;if(!available){if(mode==1)throw std::bad_alloc{};return false;}++commits;return true;};
#ifdef BASELINE
   w.fire_actuator=[&](glm::ivec3 pos,B t,uint8_t meta){(void)fire(pos,t,meta);};
#else
   w.fire_actuator=fire;
#endif
   bool escaped=false;for(int i=0;i<8;++i){try{logic.step(w);}catch(const std::bad_alloc&){escaped=true;} }
   ck(attempts>0,"powered actuator scheduled");ck(!escaped,"allocation failure contained");ck(commits==0,"no unavailable publication");ck(pending(logic),"temporary failure keeps pending pulse");ck(valid_save(logic),"pending state serializable");
   if(mode==2){std::stringstream save;logic.save(save);Logic_Manager restored;bool ok=restored.load(save);ck(ok&&pending(restored),"pending restored");if(ok){available=true;for(int i=0;i<8;++i)restored.step(w);ck(commits==1&&!pending(restored),"restored pulse exactly once");}}
   else{available=true;for(int i=0;i<8;++i){try{logic.step(w);}catch(const std::bad_alloc&){escaped=true;}}ck(commits==1&&!pending(logic),"recovered pulse exactly once");}
 }
 std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
}
