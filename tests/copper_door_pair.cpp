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
 shape(static_cast<Block_Types>(267),Block_Shape::Door);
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

// The pair adapter fixture owns notifications, just like Chunk_Manager's
// journal. Compile against the previous header too, where the adapter is absent.
template<class Access,class F> bool install_pair(Access& a,F f){
 if constexpr(requires{a.write_pair=f;}){a.write_pair=f;return true;}else return false;
}
int main(){
 int total=0,passed=0;
 auto test=[&](bool v,const char* n){check(v,n,total,passed);};
 constexpr auto door=static_cast<Block_Types>(267);
 for(bool cross:{false,true}) for(bool upper_source:{false,true}) {
  World w; Logic_Manager logic;
  const glm::ivec3 a{8,cross?31:12,8},b=a+glm::ivec3(0,1,0),lever=(upper_source?b:a)+glm::ivec3(1,0,0);
  w.loaded_chunks.insert(ck(a));w.loaded_chunks.insert(ck(b));w.loaded_chunks.insert(ck(lever));
  // Bits 0..1 must match. Bit 4 records power on both halves.
  // Use unrelated bits 5 and 6 to check preservation on each half.
  w.set(a,door,0x21);w.set(b,door,0x49);w.set(lever,Block_Types::Lever_On,0);logic.track(lever);
  auto access=w.access();int pair_calls=0, singles=0,notifications=0;bool reject=true,throw_failure=false,coherent=true;
  auto is_open=[&](glm::ivec3 p){return (w.blocks.at(key(p)).second&4)!=0;};
  auto both=[&](bool state){return is_open(a)==state&&is_open(b)==state;};
  access.write=[&](int x,int y,int z,Block_Types t,uint8_t m){glm::ivec3 p{x,y,z};if(p==a||p==b){++singles;if(reject&&p==b)return;}w.set(p,t,m);};
  auto callback=[&](glm::ivec3 x,glm::ivec3 y,Block_Types t,uint8_t mx,uint8_t my){
   ++pair_calls;if(throw_failure)throw std::bad_alloc();if(reject)return false;
   const bool cx=w.blocks.at(key(x)).second!=mx,cy=w.blocks.at(key(y)).second!=my;
   w.set(x,t,mx);w.set(y,t,my);
   coherent&=is_open(a)==is_open(b);
   if(cx){++notifications;logic.notify_block_changed(x,t,mx);}if(cy){++notifications;logic.notify_block_changed(y,t,my);}return true;
  };
  install_pair(access,callback);
  auto step=[&](){logic.step(access);return logic.take_changed();};
  auto latched=[&](){std::ostringstream s;logic.save(s);return s.str().find("C "+std::to_string(a.x)+" "+std::to_string(a.y)+" "+std::to_string(a.z)+"\n")!=std::string::npos;};
  auto power=[&](bool on){auto t=on?Block_Types::Lever_On:Block_Types::Lever;w.set(lever,t);logic.notify_block_changed(lever,t,0);};
  auto edits=step();test(both(false),"rejected opening leaves both closed");test(!latched(),"rejected opening does not latch");test(edits.empty(),"rejected opening not reported");
  reject=false;throw_failure=true;edits=step();test(both(false)&&!latched()&&edits.empty(),"allocation failure leaves door and latch intact");
  throw_failure=false;edits=step();test(both(true)&&latched(),"opening retried on next tick");test(edits.size()==2,"both changed cells reported");
  test(w.blocks.at(key(a)).second==0x35&&w.blocks.at(key(b)).second==0x5d,"unrelated metadata preserved");
  const int calls=pair_calls;edits=step();test(pair_calls==calls&&edits.empty(),"stable power does not rewrite door");
  power(false);reject=true;edits=step();test(both(true)&&latched(),"rejected closing retains latch");test(edits.empty(),"rejected closing not reported");
  // Remove the source completely. Only the latch can discover the door now.
  w.set(lever,Block_Types::Air);logic.notify_block_changed(lever,Block_Types::Air,0);
  reject=false;edits=step();test(both(false)&&!latched(),"closing retries without a source");
  test(edits.size()==2,"both closing edits reported");
  test(w.blocks.at(key(a)).second==0x21&&w.blocks.at(key(b)).second==0x49,"power bits cleared and other flags intact");test(singles==0&&notifications==4&&coherent,"pair-only coherent notifications");
  w.set(a,door,0x25);w.set(b,door,0x4d);edits=step();test(both(true)&&!latched()&&edits.empty(),"manual open remains unchanged");
  // Reload latch state while a powered door is open, then lose the source.
  power(true);logic.track(lever);step();test(latched(),"already open powered door latches");
  std::ostringstream saved;logic.save(saved);Logic_Manager restored;std::istringstream in(saved.str());test(restored.load(in),"latch reloads");
  w.set(lever,Block_Types::Air);restored.step(access);test(both(false),"restored latch closes without source");
 }
 // Missing adapter must not take the unsafe legacy sequential route.
 {World w;Logic_Manager logic;glm::ivec3 a{8,12,8},b{8,13,8},l{9,12,8};w.loaded_chunks.insert(ck(a));w.set(a,door,1);w.set(b,door,9);w.set(l,Block_Types::Lever_On);logic.track(l);auto access=w.access();logic.step(access);test(w.blocks[key(a)].second==1&&w.blocks[key(b)].second==9,"missing pair adapter fails closed");}
 std::cout<<"RESULT_DOOR "<<passed<<"/"<<total<<"\n";return passed==total?0:1;
}
