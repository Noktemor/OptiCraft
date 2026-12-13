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
template<class T> concept HasCleanupMetric = requires(const T& manager) { manager.nc_cleanup_scanned_last_step(); };
static bool check(bool ok,const char* name,int& total,int& passed){
 ++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';return ok;
}
int main(){
  int total=0,passed=0;
  constexpr int active=1920, sleeping=112;
  World world;
  world.loaded_chunks.insert({0,0,0});
  std::ostringstream snapshot;
  snapshot<<"OC_COPPER 8 "<<(active+sleeping+100)<<" 0 0\n";
  auto pos=[&](int i)->K{
    if(i<active)return {1+i%30,(i/30)%32,(i/960)%2};
    const int j=i-active;const int local=j%(sleeping/2);return {(j<sleeping/2?64:96)+(local%30), local/30, 1};
  };
  for(int i=0;i<active+sleeping;++i){auto p=pos(i);snapshot<<"N "<<p[0]<<" "<<p[1]<<" "<<p[2]<<"\n";}
  for(int i=0;i<active+sleeping;++i){auto p=pos(i);snapshot<<"I "<<p[0]<<" "<<p[1]<<" "<<p[2]<<"\n";}
  for(int i=0;i<active+sleeping;++i){auto p=pos(i);snapshot<<"W "<<p[0]<<" "<<p[1]<<" "<<p[2]<<" "<<i<<"\n";}
  for(int i=0;i<active+sleeping;++i){auto p=pos(i);snapshot<<"E "<<p[0]<<" "<<p[1]<<" "<<p[2]<<" "<<p[0]-1<<" "<<p[1]<<" "<<p[2]<<" "<<i<<" -1\n";}
  snapshot<<"END\n";
  Logic_Manager logic;
  std::istringstream source(snapshot.str());
  check(logic.load(source),"dense shared-chunk journal accepted",total,passed);
  for(int i=0;i<active;++i){auto p=pos(i);world.set({p[0],p[1],p[2]},Block_Types::Repeater);}
  auto access=world.access();
  check(logic.pending_neighbor_deliveries()==active+sleeping,"all deliveries present before tick",total,passed);
  const auto before=std::chrono::steady_clock::now();
  logic.step(access);
  const double first_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-before).count();
  std::cout<<"BENCH_DENSE_CLEANUP_US "<<first_us<<"\n";
  if constexpr(HasCleanupMetric<Logic_Manager>){
    const auto visited=logic.nc_cleanup_scanned_last_step();
    std::cout<<"DENSE_CLEANUP_ROWS_VISITED "<<visited<<"\n";
    check(visited<=active,"each chunk's NC journal scanned no more than once",total,passed);
  }
  check(logic.pending_neighbor_deliveries()==sleeping,"one chunk consumed, dormant deliveries preserved",total,passed);
  std::ostringstream saved;logic.save(saved);
  auto s=saved.str();
  size_t e_count=0,w_count=0;
  {std::istringstream reader(s);std::string line;while(std::getline(reader,line)){
      if(line.starts_with("E "))++e_count;else if(line.starts_with("W "))++w_count;}}
  check(e_count==sleeping,"consumed events absent from persisted journal",total,passed);
  check(w_count==sleeping,"only dormant NC wakes persist",total,passed);
  Logic_Manager restored;std::istringstream saved_in(s);
  check(restored.load(saved_in),"dense journal snapshot loads",total,passed);
  std::ostringstream saved_again;restored.save(saved_again);
  check(s==saved_again.str(),"dense journal snapshot roundtrips byte identical",total,passed);
  uint64_t hash=1469598103934665603ull;
  for(unsigned char c:s){hash^=c;hash*=1099511628211ull;}
  std::cout<<"DENSE_SNAPSHOT_HASH "<<hash<<"\n";
  for(int tick=0;tick<10;++tick)logic.step(access);
  check(logic.pending_neighbor_deliveries()==sleeping,"compaction preserves dormant events",total,passed);
  {std::ostringstream later;logic.save(later);
  auto only_nc=[](const std::string& text){std::istringstream in(text);std::string line,out;while(std::getline(in,line))if(line.starts_with("E ")||line.starts_with("W "))out+=line+"\n";return out;};
  check(only_nc(later.str())==only_nc(s),"physical compaction preserves NC entries",total,passed);}
  // Wake half of the dormant recipients in one additional loaded chunk.
  world.loaded_chunks.insert({2,0,0});
  for(int i=active;i<active+sleeping/2;++i){auto p=pos(i);world.set({p[0],p[1],p[2]},Block_Types::Repeater);}
  logic.step(access);
  check(logic.pending_neighbor_deliveries()==sleeping/2,"reload consumes exact dormant subset",total,passed);
  {std::ostringstream later;logic.save(later);std::istringstream verify(later.str());
   Logic_Manager replay;check(replay.load(verify),"reloaded partial journal is valid",total,passed);}
  std::cout<<"RESULT "<<passed<<"/"<<total<<"\n";
  return passed==total?0:1;
}
