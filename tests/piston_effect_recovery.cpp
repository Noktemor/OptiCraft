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

#include <new>
static long fail_after=-1;
static bool injected=false;
void* operator new(std::size_t n){
 if(fail_after>=0&&fail_after--==0){injected=true;throw std::bad_alloc();}
 if(auto* p=std::malloc(n?n:1))return p;throw std::bad_alloc();
}
void* operator new[](std::size_t n){return ::operator new(n);}
void* operator new(std::size_t n,const std::nothrow_t&) noexcept {try{return ::operator new(n);}catch(...){return nullptr;}}
void* operator new[](std::size_t n,const std::nothrow_t&) noexcept {try{return ::operator new(n);}catch(...){return nullptr;}}
void operator delete(void* p,const std::nothrow_t&) noexcept {std::free(p);}
void operator delete[](void* p,const std::nothrow_t&) noexcept {std::free(p);}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete[](void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}
void operator delete[](void* p,std::size_t) noexcept {std::free(p);}
struct Run {int moves=0,drops=0,writes=0,hopper_at_step=0,hopper_at_flush=0,hopper_after_resume=0;bool threw=false,failed=false,flushed=true;std::vector<std::string> rows;};
static Run run(int failure){
 Run result;World world;Logic_Manager logic;
 // Two unloaded diodes on opposite sides of the piston transaction. Their
 // NC rows are retained rather than consumed by the simulated tick.
 const glm::ivec3 base{31,31,0},lever{30,31,0},front{32,31,0};
 world.loaded_chunks.insert(ck(base));world.loaded_chunks.insert(ck(front));
 world.set(base,Block_Types::Piston,1);world.set(lever,Block_Types::Lever_On);world.set(front,Block_Types::Copper_Wire,7);
 std::istringstream input("OC_COPPER 8 0 0 0\nN 31 31 0\nN 30 31 0\nN 31 32 0\nN 32 32 0\nI 31 32 0\nI 32 32 0\nEND\n");
 if(!logic.load(input))std::abort();
 auto a=world.access();
 int hopper_calls=0;
 a.update_hoppers=[&](auto,auto){++hopper_calls;};
 a.piston_entities=[&](const auto&,const auto&,glm::ivec3,bool,std::function<void()>& commit){commit=[&]{++result.moves;};return true;};
#ifdef OPTICRAFT_PISTON_EFFECTS
 a.prepare_piston_drops=[&](const auto& edits,std::function<void()>& commit){const int count=int(edits.size());commit=[&,count]{result.drops+=count;};return true;};
#else
 a.piston_drop=[&](const auto&){++result.drops;};
#endif
 a.write_batch=[&](const auto& edits){++result.writes;for(const auto& e:edits)world.set(e.pos,e.type,e.meta);injected=false;fail_after=failure;return true;};
 try {logic.step(a);}catch(const std::bad_alloc&){result.threw=true;}
 fail_after=-1;result.failed=injected;result.hopper_at_step=hopper_calls;
#ifdef OPTICRAFT_PISTON_EFFECTS
 result.flushed=logic.flush_piston_effects();
#endif
 result.hopper_at_flush=hopper_calls;
 std::ostringstream out;try{logic.save(out);}catch(const std::out_of_range&){result.flushed=false;}
 if(!out)result.flushed=false;
 std::istringstream saved(out.str());std::string line;
 while(std::getline(saved,line))if(line.starts_with("E 31 32 0 ")||line.starts_with("E 32 32 0 "))result.rows.push_back(line);
 Logic_Manager restored;std::istringstream restore(out.str());
 if(restored.load(restore)){restored.step(a);result.hopper_after_resume=hopper_calls;}
 return result;
}
int main(){
 int total=0,passed=0;
 const auto baseline=run(-1);
 check(baseline.moves==1&&baseline.drops==1&&baseline.writes==1&&baseline.rows.size()==2,"baseline two retained NC rows and immediate effects",total,passed);
 check(baseline.hopper_at_step==1&&baseline.hopper_at_flush==1&&baseline.hopper_after_resume==2,"ordinary hopper callback once on step and once on next restored step",total,passed);
 for(int n=0;n<8;++n){
    const auto r=run(n);
    // First eight post-commit allocations are in the NC publication path.
    check(r.failed,"fault reached",total,passed);
    check(!r.threw&&r.flushed,"recoverable postcommit allocation failure",total,passed);
    check(r.moves==1&&r.drops==1&&r.writes==1,"entities and loot committed once",total,passed);
    check(r.hopper_at_step==0&&r.hopper_at_flush==0&&r.hopper_after_resume==1,"partial piston journal never ticks hopper until next complete restored step",total,passed);
    check(r.rows==baseline.rows,"no lost or duplicate dormant NC rows",total,passed);
 }
 std::cout<<"RESULT_EFFECTS "<<passed<<"/"<<total<<"\n";
 return passed==total?0:1;
}
