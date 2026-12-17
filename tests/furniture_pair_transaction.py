#!/usr/bin/env python3
"""Fault injection: actual grid and pair-manager methods with lightweight world fixture.
No GPU, game simulation, disk writer or Copper Logic implementation is linked.
"""
import argparse, subprocess, tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));p.add_argument('--glm-include',default='/usr/include');p.add_argument('--sanitize',action='store_true');a=p.parse_args();r=a.project.resolve()
h=(r/'src/world/chunks/Chunk.h').read_text();c=(r/'src/world/chunks/Chunk.cpp').read_text();mh=(r/'src/world/chunks/Chunk_Manager.h').read_text();mc=(r/'src/world/chunks/Chunk_Manager.cpp').read_text()
meta_header=r/'src/world/chunks/Chunk_MetaWord.h'
meta_code=(meta_header.read_text().replace('#pragma once','')+'\n') if meta_header.exists() else ''
grid=meta_code+h[h.index('class Chunk_Block_Grid {'):h.index('// Each voxel stores BOTH')];methods=c[c.index('void Chunk_Block_Grid::apply_bits'):c.index('Chunk::Chunk(')]
journal=mh[mh.index('    struct Pair_Edit_Cell {'):mh.index('    struct Chunk_Job {')].replace('void refresh_chest_visual_neighbors(glm::ivec3 pos);','void refresh_chest_visual_neighbors(glm::ivec3){}')
pair=mc[mc.index('bool Chunk_Manager::pair_edit_contains'):mc.index('void Chunk_Manager::set_blocks_world_batch')]
code=r'''
#include <algorithm>
#include <set>
#include <map>
#include <unordered_map>
#include <vector>
#include <array>
#include <optional>
#include <functional>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <glm/glm.hpp>
using Block_ID=uint16_t;enum class Block_Types:Block_ID {Air=0,Stone=5,Door=6,Bed=7,Container=8,Chest=8,NewA=9,NewB=10,Dynamite=11};
constexpr bool shared_chest_block(Block_Types t){return t==Block_Types::Chest;}
namespace Config{constexpr int chunk_size=32,chunk_height=32,world_min_y=-64,world_max_y=319;}
constexpr size_t k_max_block_types=65536;
static long fail=-1;
void* operator new(size_t n){if(fail==0){fail=-1;throw std::bad_alloc();}if(fail>0)--fail;if(void* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void* p)noexcept{std::free(p);}void operator delete(void* p,size_t)noexcept{std::free(p);}
void* operator new[](size_t n){return ::operator new(n);}void operator delete[](void* p)noexcept{::operator delete(p);}void operator delete[](void* p,size_t)noexcept{::operator delete(p);}
'''+grid+methods+r'''
struct Props{uint8_t light_emission;}; Props get_block_props(Block_Types t){return {static_cast<uint8_t>(t==Block_Types::Stone?1:0)};}
struct Block_Registry{bool table[65536]{};Block_Registry(){table[0]=true;}static Block_Registry& get_instance(){static Block_Registry r;return r;}const bool* sky_transparent_table()const{return table;}const bool* transparent_table()const{return table;}};
enum class Block_Entity_Type {None,Chest};Block_Entity_Type block_entity_type_for(Block_Types t){return t==Block_Types::Container?Block_Entity_Type::Chest:Block_Entity_Type::None;}
namespace Block_Entity_Slots{constexpr size_t chest=27;}
struct Block_Entity{Block_Entity_Type type=Block_Entity_Type::Chest;std::vector<int> slots=std::vector<int>(27);int8_t paired_dx=0,paired_dz=0;bool has_pair()const{return paired_dx||paired_dz;}};
struct KeyHash{size_t operator()(const glm::ivec3& p)const noexcept{return size_t(uint32_t(p.x))*1315423911u ^ size_t(uint32_t(p.y))*2654435761u ^ uint32_t(p.z);}};
using Block_Entity_Map=std::unordered_map<glm::ivec3,Block_Entity,KeyHash>;
'''+(r/'src/world/blocks/Prepared_Chest_Publication.h').read_text()+r'''
struct Generator{struct D{bool has_sky_light=true;}; D get_dimension(){return {};}};
struct Chunk{Chunk_Block_Grid grid;Block_Types get_block(int x,int y,int z){return grid.get(x,y,z);}uint8_t get_meta(int x,int y,int z){return grid.get_meta(x,y,z);}void set_block(int x,int y,int z,Block_Types t){grid.set(x,y,z,t);}void set_meta(int x,int y,int z,uint8_t m){grid.set_meta(x,y,z,m);}void prepare_pair_write(Block_Types t,size_t n,bool reuse=true){grid.prepare_pair_write(t,n,reuse);}};
class Chunk_Manager{public:
 struct Listener {
  std::function<void(glm::ivec3)> callback;
  explicit operator bool()const{return bool(callback);}
  void operator()(glm::ivec3 p,std::nullopt_t=std::nullopt)const{callback(p);}
  template<class F> Listener& operator=(F&& f){callback=std::forward<F>(f);return *this;}
 } m_block_change_listener;
'''+journal+r'''
 Block_Entity_Map m_block_entities;
 Chunk chunks[2]; bool loaded[2]{true,true};Generator* m_world_generator=nullptr;
 int effect_failure=-1,effect_calls=0,notifications=0,saves=0;bool reject_save=false;
 void hit(){if(effect_calls++==effect_failure)throw std::bad_alloc();}
 struct Fluids{void notify_changed(Chunk_Manager& m,const glm::ivec3&){m.hit();}}m_fluids;
 static int div(int x,int n){return x>=0?x/n:(x+1)/n-1;}
 glm::ivec3 get_chunk_coords_for_world(int x,int y,int z){return {div(x,32),div(y,32),div(z,32)};}
 Chunk* get_chunk(int x,int y,int z){if(x<0||x>1||y||z||!loaded[x])return nullptr;return &chunks[x];}
 int sunlight_height_at(int,int){return 0;}
 void request_urgent_mesh_rebuild(int,int,int){hit();}
 void remove_light_source(glm::ivec3,Block_Types=Block_Types::Air){hit();}void add_light_source(glm::ivec3,Block_Types=Block_Types::Air){hit();}
 void queue_local_block_light_edit(int,int,int){hit();}void queue_sunlight_edit(int,int,int){hit();}
 bool save_chunk_to_disk(const Chunk&){hit();if(reject_save)return false;++saves;return true;}
 bool set_block_pair_world(glm::ivec3,glm::ivec3,Block_Types,uint8_t,uint8_t);
 int removed_entities=0;
 void sync_block_entity(int,int,int,Block_Types old,Block_Types next){if(old==Block_Types::Container&&next==Block_Types::Air)++removed_entities;}
 bool set_structure_blocks_world(const std::vector<std::pair<glm::ivec3,Block_Types>>&,std::vector<glm::ivec3>&,Block_Entity_Map* =nullptr);
 bool set_blast_blocks_world(const std::vector<std::pair<glm::ivec3,Block_Types>>&,const std::vector<uint8_t>&);
 bool set_piston_blocks_world(const std::vector<std::pair<glm::ivec3,Block_Types>>&,const std::vector<uint8_t>&);
};
'''+pair+r'''
using Flat=std::array<Block_ID,Chunk_Block_Grid::voxel_count>;using Meta=std::array<uint8_t,Chunk_Block_Grid::voxel_count>;
struct Snap{Flat f;Meta m;bool operator==(const Snap&)const=default;};
Snap snap(Chunk& c){Snap s{};c.grid.unpack(s.f.data());c.grid.unpack_meta(s.m.data());return s;}
int main(){int passed=0,total=0;auto check=[&](bool b,const char*label){++total;passed+=b;if(!b)std::cout<<"FAIL "<<label<<'\n';};
 for(bool cross:{false,true})for(int action=0;action<3;action++)for(int n=0;n<12;n++){
  Chunk_Manager m;glm::ivec3 a{cross?31:12,3,4},b{cross?32:13,3,4};auto& g=m.chunks[0].grid;auto& g2=m.chunks[cross?1:0].grid;
  int bx=b.x%32;auto old=action==0?Block_Types::Air:Block_Types::Door;auto next=action==1?Block_Types::Air:Block_Types::Door;uint8_t ma=action==1?0:4,mb=action==1?0:12;
  if(action!=0){g.set(a.x,3,4,old);g2.set(bx,3,4,old);g2.set_meta(bx,3,4,8);}
  auto s0=snap(m.chunks[0]),s1=snap(m.chunks[1]);bool observed=true;
  m.m_block_change_listener=[&](glm::ivec3){observed &= g.get(a.x,3,4)==next&&g2.get(bx,3,4)==next&&g.get_meta(a.x,3,4)==ma&&g2.get_meta(bx,3,4)==mb;};
  fail=n;bool ok=m.set_block_pair_world(a,b,next,ma,mb);fail=-1;
  check(ok?(g.get(a.x,3,4)==next&&g2.get(bx,3,4)==next&&g.get_meta(a.x,3,4)==ma&&g2.get_meta(bx,3,4)==mb):(snap(m.chunks[0])==s0&&snap(m.chunks[1])==s1),"primary all or nothing");
  if(!ok)ok=m.set_block_pair_world(a,b,next,ma,mb);
  check(ok&&m.resume_pair_edit()&&observed&&!m.m_pair_edit,"retry and final notification");
 }
 // Reproduce the former sequential primary-write order (no secondary
 // effects): prepare/write one cell, then prepare/write its companion.
 int old_ok=0,new_ok=0,comparisons=0;
 for(bool cross:{false,true})for(int n=0;n<12;n++){
  for(bool modern:{false,true}){
   Chunk_Manager m;auto& g=m.chunks[0].grid;auto& h=m.chunks[cross?1:0].grid;int ax=cross?31:12,bx=cross?0:13;
   fail=n;try{if(modern)m.set_block_pair_world({ax,3,4},{cross?32:13,3,4},Block_Types::Door,4,12);else{
    g.prepare_meta_write(ax,3,4,4);g.set(ax,3,4,Block_Types::Door);g.set_meta(ax,3,4,4);
    h.prepare_meta_write(bx,3,4,12);h.set(bx,3,4,Block_Types::Door);h.set_meta(bx,3,4,12);
   }}catch(const std::bad_alloc&){}fail=-1;
   bool allold=g.get(ax,3,4)==Block_Types::Air&&h.get(bx,3,4)==Block_Types::Air&&g.get_meta(ax,3,4)==0&&h.get_meta(bx,3,4)==0;
   bool allnew=g.get(ax,3,4)==Block_Types::Door&&h.get(bx,3,4)==Block_Types::Door&&g.get_meta(ax,3,4)==4&&h.get_meta(bx,3,4)==12;
   if(modern){++comparisons;new_ok+=allold||allnew;}else old_ok+=allold||allnew;
  }
 }
 std::cout<<"SEQUENTIAL MODEL "<<old_ok<<'/'<<comparisons<<" TRANSACTION "<<new_ok<<'/'<<comparisons<<'\n';
 check(new_ok==comparisons,"comparative primary atomicity");
 for(int n=0;n<32;n++){
  Chunk_Manager m;glm::ivec3 a{31,3,4},b{32,3,4};m.effect_failure=n;
  m.m_block_change_listener=[&](glm::ivec3){m.hit();++m.notifications;};
  check(m.set_block_pair_world(a,b,Block_Types::Door,4,12),"commit before effects");
  check(m.chunks[0].get_block(31,3,4)==Block_Types::Door&&m.chunks[1].get_block(0,3,4)==Block_Types::Door,"both visible");
  if(m.m_pair_edit){check(m.pair_edit_contains(a)&&m.pair_edit_contains(b)&&m.pair_edit_pins({0,0,0})&&m.pair_edit_pins({1,0,0}),"pin pending pair");}
  m.effect_failure=-1;check(m.resume_pair_edit()&&m.notifications==2&&m.saves==2&&!m.m_pair_edit,"resume without repeating successful phase");
 }
 {Chunk_Manager m;m.loaded[1]=false;check(!m.set_block_pair_world({31,3,4},{32,3,4},Block_Types::Door,0,8)&&m.chunks[0].get_block(31,3,4)==Block_Types::Air,"missing chunk rejects");}
 {Chunk_Manager m;m.reject_save=true;check(m.set_block_pair_world({31,3,4},{32,3,4},Block_Types::Door,0,8)&&m.m_pair_edit.has_value()&&!m.resume_pair_edit(),"disk backpressure retained");m.reject_save=false;check(m.resume_pair_edit()&&m.saves==2,"disk retry");}
 {Chunk_Manager m;m.chunks[0].set_block(31,3,4,Block_Types::Container);check(!m.set_block_pair_world({31,3,4},{32,3,4},Block_Types::Air,0,0),"entity exclusion");}

 // A mixed-ID 12-block chain straddling a chunk boundary. Compare the
 // previous sequential primary-write model with the real piston setter.
 int old_safe=0,new_safe=0,scenarios=0;
 for(bool cross:{false,true})for(int n=0;n<60;++n)for(bool modern:{false,true}){
  Chunk_Manager m;const int start=cross?25:8;
  std::vector<std::pair<glm::ivec3,Block_Types>> writes;std::vector<uint8_t> meta;
  for(int i=0;i<14;++i){int x=start+i;auto& g=m.chunks[x/32].grid;
   g.set(x%32,3,4,i%2?Block_Types::Stone:Block_Types::Bed);if(i==0)g.set_meta(x%32,3,4,uint8_t(i+1));
   // Two absent target IDs in each palette exercise slot reuse.
   writes.push_back({{x,3,4},i%3==0?Block_Types::NewA:i%3==1?Block_Types::NewB:Block_Types::Stone});
   meta.push_back(uint8_t(i<2?0:15-i));
  }
  // An empty palette slot would otherwise be reused for each staged target ID.
  for(auto& chunk:m.chunks){chunk.grid.set(0,0,0,Block_Types::Container);chunk.grid.set(0,0,0,Block_Types::Air);}
  auto s0=snap(m.chunks[0]),s1=snap(m.chunks[1]);bool ok=false;
  fail=n;
  try{if(modern)ok=m.set_piston_blocks_world(writes,meta);else{
    for(size_t i=0;i<writes.size();++i){auto [p,t]=writes[i];auto& g=m.chunks[p.x/32].grid;
     g.prepare_meta_write(p.x%32,p.y,p.z,meta[i]);g.set(p.x%32,p.y,p.z,t);g.set_meta(p.x%32,p.y,p.z,meta[i]);}ok=true;
  }}catch(const std::bad_alloc&){}fail=-1;
  bool allold=snap(m.chunks[0])==s0&&snap(m.chunks[1])==s1,allnew=true;
  for(size_t i=0;i<writes.size();++i){auto [p,t]=writes[i];auto& g=m.chunks[p.x/32].grid;allnew &= g.get(p.x%32,p.y,p.z)==t&&g.get_meta(p.x%32,p.y,p.z)==meta[i];}
  if(modern){++scenarios;new_safe+=allold||allnew;check(ok?allnew:allold,"mixed transaction primary state");check(m.resume_pair_edit(),"mixed transaction journal drains");}
  else old_safe+=allold||allnew;
 }
 std::cout<<"PISTON SEQUENTIAL MODEL "<<old_safe<<'/'<<scenarios<<" TRANSACTION "<<new_safe<<'/'<<scenarios<<'\n';
 for(int n=0;n<100;++n){Chunk_Manager m;std::vector<std::pair<glm::ivec3,Block_Types>> w{{{30,3,4},Block_Types::Door},{{31,3,4},Block_Types::Stone},{{32,3,4},Block_Types::Bed}};std::vector<uint8_t> meta{3,4,5};
  m.effect_failure=n; m.m_block_change_listener=[&](glm::ivec3){++m.notifications;};
  check(m.set_piston_blocks_world(w,meta),"commit before world effects");
  if(m.m_pair_edit)check(m.pair_edit_contains({32,3,4})&&m.pair_edit_pins({1,0,0}),"all journal cells pinned");
  m.effect_failure=-1;check(m.resume_pair_edit()&&m.saves==2&&m.notifications==0,"effect retry, deduplicated save, no duplicate NC");
 }
 {Chunk_Manager m;std::vector<std::pair<glm::ivec3,Block_Types>> w{{{31,3,4},Block_Types::Stone},{{32,3,4},Block_Types::Door}};std::vector<uint8_t> meta{4,5};m.loaded[1]=false;
  check(!m.set_piston_blocks_world(w,meta)&&m.chunks[0].get_block(31,3,4)==Block_Types::Air,"missing destination rejects entire move");m.loaded[1]=true;
  w[1].first=w[0].first;check(!m.set_piston_blocks_world(w,meta),"duplicate coordinate rejected");w[1].first={32,3,4};w[1].second=Block_Types::Container;check(!m.set_piston_blocks_world(w,meta),"block entity rejected");
  w[1].second=Block_Types::Door;check(!m.set_piston_blocks_world(w,{1}),"metadata length rejected");
 }

 // Large blast: both chunks, more than fixed piston capacity, entity removal,
 // metadata and a retracted piston (same ID). Fail each of the first allocations.
 int blast_tests=0;
 for(int n=0;n<180;++n){
   Chunk_Manager m; std::vector<std::pair<glm::ivec3,Block_Types>> writes;std::vector<uint8_t> meta;
   for(int x=24;x<40;++x)for(int z=1;z<7;++z){auto& g=m.chunks[x/32].grid;
     auto t=x==24&&z==1?Block_Types::Container:Block_Types::Stone;
     g.set(x%32,3,z,t);g.set_meta(x%32,3,z,7);writes.push_back({{x,3,z},Block_Types::Air});meta.push_back(0);
   }
   m.chunks[1].grid.set(10,3,4,Block_Types::NewA);m.chunks[1].grid.set_meta(10,3,4,9);
   writes.push_back({{42,3,4},Block_Types::NewA});meta.push_back(1);
   auto a=snap(m.chunks[0]),b=snap(m.chunks[1]);
   fail=n;bool ok=m.set_blast_blocks_world(writes,meta);fail=-1;
   bool allnew=true;for(size_t i=0;i<writes.size();++i){auto [p,t]=writes[i];auto& g=m.chunks[p.x/32].grid;allnew &=g.get(p.x%32,p.y,p.z)==t&&g.get_meta(p.x%32,p.y,p.z)==meta[i];}
   check(ok?(allnew&&m.removed_entities==1):(snap(m.chunks[0])==a&&snap(m.chunks[1])==b&&m.removed_entities==0),"blast atomic primary and container removal");
   if(!ok)ok=m.set_blast_blocks_world(writes,meta);
   check(ok&&m.resume_pair_edit()&&m.saves==2&&m.removed_entities==1,"blast retry and one save per chunk");
   blast_tests+=2;
 }
 {Chunk_Manager m;std::vector<std::pair<glm::ivec3,Block_Types>> w;std::vector<uint8_t> meta;
  for(int x=0;x<32;++x)for(int z=0;z<16;++z){m.chunks[0].grid.set(x,3,z,Block_Types::Stone);w.push_back({{x,3,z},Block_Types::Air});meta.push_back(0);}
  check(m.set_blast_blocks_world(w,meta)&&m.m_pair_edit.has_value(),"large blast effects budgeted");
  check(m.pair_edit_contains({31,3,15})&&m.pair_edit_pins({0,0,0}),"large blast journal pins");
  check(m.resume_pair_edit()&&!m.m_pair_edit&&m.saves==1,"large blast journal drains once");blast_tests+=3;
 }
 {Chunk_Manager m;m.chunks[0].grid.set(31,3,4,Block_Types::Dynamite);m.chunks[0].grid.set_meta(31,3,4,4);
  check(m.set_blast_blocks_world({{{32,3,4},Block_Types::Dynamite},{{31,3,4},Block_Types::Air}},{4,0})&&m.chunks[1].get_block(0,3,4)==Block_Types::Dynamite&&m.chunks[1].get_meta(0,3,4)==4&&m.chunks[0].get_block(31,3,4)==Block_Types::Air,"primed TNT cross chunk move");++blast_tests;
 }
 {Chunk_Manager m;m.loaded[1]=false;m.chunks[0].grid.set(31,3,4,Block_Types::Stone);
  check(!m.set_blast_blocks_world({{{31,3,4},Block_Types::Air},{{32,3,4},Block_Types::Air}},{0,0})&&m.chunks[0].get_block(31,3,4)==Block_Types::Stone,"missing blast destination rejects before edits");++blast_tests;}
 std::cout<<"BLAST CHECKS "<<blast_tests<<'\n';
 int old_struct=0,new_struct=0,struct_count=0;
 for(int n=0;n<24;++n)for(bool modern:{false,true}){
  Chunk_Manager m;auto& a=m.chunks[0].grid;auto& b=m.chunks[1].grid;
  a.set(31,3,4,Block_Types::Stone);b.set(0,3,4,Block_Types::Stone);
  std::vector<std::pair<glm::ivec3,Block_Types>> w={{{31,3,4},Block_Types::Air},{{32,3,4},Block_Types::Air},{{31,3,4},Block_Types::NewA},{{32,3,4},Block_Types::NewB},{{30,3,4},Block_Types::Door}};
  std::vector<glm::ivec3> c;
  const auto s0=snap(m.chunks[0]),s1=snap(m.chunks[1]);
  fail=n;
  try {if(modern)m.set_structure_blocks_world(w,c);else for(const auto& [p,t]:w){m.chunks[p.x/32].grid.set(p.x%32,p.y,p.z,t);c.push_back(p);}} catch(const std::bad_alloc&){}
  fail=-1;
  bool good=(snap(m.chunks[0])==s0&&snap(m.chunks[1])==s1)||(a.get(31,3,4)==Block_Types::NewA&&b.get(0,3,4)==Block_Types::NewB&&a.get(30,3,4)==Block_Types::Door);
  if(modern){++struct_count;new_struct+=good;}else old_struct+=good;
 }
 std::cout<<"STRUCTURE SEQUENTIAL MODEL "<<old_struct<<'/'<<struct_count<<" TRANSACTION "<<new_struct<<'/'<<struct_count<<'\n';
 check(new_struct==struct_count,"structure comparative atomicity");
 int before_structure=total;
 for(int n=0;n<100;++n){
  Chunk_Manager m; auto& a=m.chunks[0].grid;auto& b=m.chunks[1].grid;
  a.set(31,3,4,Block_Types::Stone);a.set_meta(31,3,4,7);
  b.set(0,3,4,Block_Types::Stone);b.set_meta(0,3,4,9);
  std::vector<std::pair<glm::ivec3,Block_Types>> w={{{31,3,4},Block_Types::Air},{{32,3,4},Block_Types::Air},{{31,3,4},Block_Types::NewA},{{32,3,4},Block_Types::NewB},{{30,3,4},Block_Types::Door},{{29,3,4},Block_Types::Bed}};
  std::vector<glm::ivec3> changed{{1,1,1}};
  auto s0=snap(m.chunks[0]),s1=snap(m.chunks[1]);
  m.m_block_change_listener=[&](glm::ivec3){m.hit();++m.notifications;};
  fail=n;bool ok=m.set_structure_blocks_world(w,changed);fail=-1;
  auto allnew=[&]{return a.get(31,3,4)==Block_Types::NewA&&b.get(0,3,4)==Block_Types::NewB&&a.get(30,3,4)==Block_Types::Door&&a.get(29,3,4)==Block_Types::Bed&&a.get_meta(31,3,4)==0&&b.get_meta(0,3,4)==0;};
  check(ok?(allnew()&&changed.size()==5):(snap(m.chunks[0])==s0&&snap(m.chunks[1])==s1&&changed.size()==1),"structure all or nothing incl output");
  if(!ok)ok=m.set_structure_blocks_world(w,changed);
  check(ok&&m.resume_pair_edit()&&allnew()&&m.notifications==4&&m.saves==2&&changed.size()==5,"structure duplicate collapse, one save per chunk and retry");
 }
 {Chunk_Manager m;std::vector<glm::ivec3> c;auto& a=m.chunks[0].grid;a.set(31,3,4,Block_Types::Stone);m.loaded[1]=false;
  check(!m.set_structure_blocks_world({{{31,3,4},Block_Types::Air},{{32,3,4},Block_Types::NewB}},c)&&a.get(31,3,4)==Block_Types::Stone&&c.empty(),"missing chunk rejects entire structure");
  m.loaded[1]=true;m.chunks[1].grid.set(0,3,4,Block_Types::Container);
  check(!m.set_structure_blocks_world({{{31,3,4},Block_Types::Air},{{32,3,4},Block_Types::NewB}},c)&&a.get(31,3,4)==Block_Types::Stone&&c.empty(),"container preserved");
  check(!m.set_structure_blocks_world({{{31,3,4},Block_Types::Container}},c)&&c.empty(),"container creation rejected");
  check(!m.set_structure_blocks_world({{{31,3,4},Block_Types::Air},{{32,320,4},Block_Types::NewB}},c)&&a.get(31,3,4)==Block_Types::Stone&&c.empty(),"out of world rejects all");
  check(m.set_structure_blocks_world({{{31,3,4},Block_Types::Stone}},c)&&c.empty()&&!m.m_pair_edit,"unchanged structure no journal");
 }
 {Chunk_Manager m;std::vector<glm::ivec3> c;std::vector<std::pair<glm::ivec3,Block_Types>> w;
  for(int x=0;x<32;++x)for(int z=0;z<16;++z)w.push_back({{x,3,z},Block_Types::NewA});
  check(m.set_structure_blocks_world(w,c)&&c.size()==512&&m.m_pair_edit.has_value(),"large structure deferred effects");
  check(m.pair_edit_contains({31,3,15})&&m.pair_edit_pins({0,0,0}),"large structure pins");
  check(m.resume_pair_edit()&&m.saves==1&&!m.m_pair_edit,"large structure drains once");
 }
 std::cout<<"STRUCTURE CHECKS "<<total-before_structure<<'\n';
 int before_chests=total;
 int old_chest_ok=0,new_chest_ok=0;
 for(int n=0;n<40;++n)for(bool modern:{false,true}){
  Chunk_Manager m;glm::ivec3 a{31,3,4},b{32,3,4};
  std::vector<std::pair<glm::ivec3,Block_Types>> w{{a,Block_Types::Container},{b,Block_Types::Container}};
  std::vector<glm::ivec3> changed;Block_Entity_Map staged;staged[a].slots[0]=111;staged[b].slots[0]=222;
  fail=n;try{
   if(modern)m.set_structure_blocks_world(w,changed,&staged);
   else{ // Model the former sequential block then container publication.
    for(const auto& [p,t]:w){m.chunks[p.x/32].grid.set(p.x%32,p.y,p.z,t);m.m_block_entities.emplace(p,Block_Entity{});}
    m.m_block_entities.at(a).slots[0]=111;m.m_block_entities.at(b).slots[0]=222;
   }
  }catch(const std::bad_alloc&){}fail=-1;
  bool empty=m.chunks[0].get_block(31,3,4)==Block_Types::Air&&m.chunks[1].get_block(0,3,4)==Block_Types::Air&&m.m_block_entities.empty();
  bool full=m.chunks[0].get_block(31,3,4)==Block_Types::Container&&m.chunks[1].get_block(0,3,4)==Block_Types::Container&&m.m_block_entities.size()==2&&m.m_block_entities.at(a).slots[0]==111&&m.m_block_entities.at(b).slots[0]==222;
  if(modern)new_chest_ok+=empty||full;else old_chest_ok+=empty||full;
 }
 std::cout<<"CHEST SEQUENTIAL MODEL "<<old_chest_ok<<"/40 TRANSACTION "<<new_chest_ok<<"/40\n";
 check(new_chest_ok==40,"chest comparison atomicity");

 for(int n=0;n<70;++n){
  Chunk_Manager m;glm::ivec3 a{31,3,4},b{32,3,4},c{30,3,4};
  std::vector<std::pair<glm::ivec3,Block_Types>> w{{a,Block_Types::Container},{b,Block_Types::Container},{c,Block_Types::Stone}};
  Block_Entity_Map staged;staged[a].slots[0]=111;staged[b].slots[0]=222;
  std::vector<glm::ivec3> changed;auto s0=snap(m.chunks[0]),s1=snap(m.chunks[1]);bool observed=true;
  auto complete=[&]{return m.chunks[0].get_block(31,3,4)==Block_Types::Container&&m.chunks[1].get_block(0,3,4)==Block_Types::Container&&m.chunks[0].get_block(30,3,4)==Block_Types::Stone&&m.m_block_entities.size()==2&&m.m_block_entities.at(a).slots[0]==111&&m.m_block_entities.at(b).slots[0]==222&&m.m_block_entities.at(a).paired_dx==1&&m.m_block_entities.at(b).paired_dx==-1;};
  m.m_block_change_listener=[&](glm::ivec3){observed &= complete();};
  fail=n;bool ok=m.set_structure_blocks_world(w,changed,&staged);fail=-1;
  check(ok?(complete()&&staged.empty()&&changed.size()==3):(snap(m.chunks[0])==s0&&snap(m.chunks[1])==s1&&m.m_block_entities.empty()&&staged.size()==2&&changed.empty()),"structure chest atomicity");
  if(!ok)ok=m.set_structure_blocks_world(w,changed,&staged);
  check(ok&&m.resume_pair_edit()&&complete()&&observed&&staged.empty(),"chest retry before callbacks");
 }
 {Chunk_Manager m;glm::ivec3 a{31,3,4},b{32,3,4};std::vector<glm::ivec3> c;Block_Entity_Map staged;staged[a].slots[0]=99;
  check(!m.set_structure_blocks_world({{a,Block_Types::Container},{b,Block_Types::Container}},c,&staged)&&m.m_block_entities.empty(),"missing chest rejects");
  check(!m.set_structure_blocks_world({{a,Block_Types::Stone}},c,&staged)&&m.m_block_entities.empty(),"extra chest rejects");
  m.m_block_entities[a].slots[0]=123;
  check(!m.set_structure_blocks_world({{a,Block_Types::Container}},c,&staged)&&m.m_block_entities.at(a).slots[0]==123,"existing inventory protected");
  m.m_block_entities.clear();m.loaded[1]=false;
  check(!m.set_structure_blocks_world({{a,Block_Types::Container},{b,Block_Types::Stone}},c,&staged)&&staged.size()==1&&m.m_block_entities.empty(),"unloaded structure rejects");
 }
 {Block_Entity_Map live,staged;glm::ivec3 a{1,2,3},b{2,2,3};live[a].slots[0]=7;staged[b].slots[0]=9;
  check(Prepared_Chest_Publication::prepare(live,staged),"prepare detached node");
  fail=0;auto& e=Prepared_Chest_Publication::publish(live,staged,b);bool noalloc=fail==0;fail=-1;
  check(noalloc&&e.slots[0]==9&&live.at(a).slots[0]==7&&live.at(a).paired_dx==1&&e.paired_dx==-1&&staged.empty(),"publish with allocations forbidden");
 }
 std::cout<<"CHEST CHECKS "<<total-before_chests<<'\n';
 std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;}
'''
with tempfile.TemporaryDirectory() as d:
    d=Path(d);(d/'test.cpp').write_text(code);cmd=['g++','-std=c++20','-O1','-g','-I'+a.glm_include,str(d/'test.cpp'),'-o',str(d/'test')];
    if a.sanitize:cmd+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']
    subprocess.run(cmd,check=True);subprocess.run([str(d/'test')],check=True)
