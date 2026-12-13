#!/usr/bin/env python3
"""Fault injection using real grid, entity/index code and extracted world-owner edit.
Baseline uses actual old sync_block_entity and models the former grid-then-sync
primary ordering, not the entire former setter. Light/mesh/disk are fixtures.
"""
import argparse, subprocess, tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));p.add_argument('--glm-include',default='/usr/include');p.add_argument('--sanitize',action='store_true');a=p.parse_args();r=a.project.resolve()
h=(r/'src/world/chunks/Chunk.h').read_text();c=(r/'src/world/chunks/Chunk.cpp').read_text();mh=(r/'src/world/chunks/Chunk_Manager.h').read_text();mc=(r/'src/world/chunks/Chunk_Manager.cpp').read_text()
modern='bool Chunk_Manager::set_entity_block_world(' in mc
meta_header=r/'src/world/chunks/Chunk_MetaWord.h'
meta_code=(meta_header.read_text().replace('#pragma once','')+'\n') if meta_header.exists() else ''
grid=meta_code+h[h.index('class Chunk_Block_Grid {'):h.index('// Each voxel stores BOTH')];methods=c[c.index('void Chunk_Block_Grid::apply_bits'):c.index('Chunk::Chunk(')]
journal=mh[mh.index('    struct Pair_Edit_Cell {'):mh.index('    struct Chunk_Job {')].replace('void refresh_chest_visual_neighbors(glm::ivec3 pos);','void refresh_chest_visual_neighbors(glm::ivec3){}')
sync=mc[mc.index('void Chunk_Manager::index_processing_entity('):mc.index('void Chunk_Manager::update_fluids(')]
setter=mc[mc.index('bool Chunk_Manager::set_entity_block_world('):mc.index('bool Chunk_Manager::place_coffer_world(')] if modern else ''
resume=mc[mc.index('bool Chunk_Manager::resume_pair_edit('):mc.index('void Chunk_Manager::set_blocks_world_batch(')]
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
#include "world/blocks/Block_Entity_Store.h"
#include "world/blocks/Resident_Tick_Index.h"
#include "world/logic/Hopper_Schedule.h"
#if MODERN
#include "world/blocks/Block_Entity_Admission.h"
#endif
using B=Block_Types; using E=Block_Entity_Type; using K=std::array<int,3>;
static long fail=-1;
void* operator new(size_t n){if(fail==0){fail=-1;throw std::bad_alloc();}if(fail>0)--fail;if(void* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void* p)noexcept{std::free(p);}void operator delete(void* p,size_t)noexcept{std::free(p);}
void* operator new[](size_t n){return ::operator new(n);}void operator delete[](void* p)noexcept{::operator delete(p);}void operator delete[](void* p,size_t)noexcept{::operator delete(p);}
Block_Registry::Block_Registry(){m_properties.resize(1024);m_sky_transparent_flat[0]=true;m_transparent_flat[0]=true;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<size_t>(t));}
'''+grid+methods+r'''
struct Generator{struct D{bool has_sky_light=true;}; D get_dimension(){return {};}};
struct Chunk {Chunk_Block_Grid grid; B get_block(int x,int y,int z){return grid.get(x,y,z);}uint8_t get_meta(int x,int y,int z){return grid.get_meta(x,y,z);}void set_block(int x,int y,int z,B t){grid.set(x,y,z,t);}void set_meta(int x,int y,int z,uint8_t m){grid.set_meta(x,y,z,m);}void prepare_meta_write(int x,int y,int z,uint8_t m){grid.prepare_meta_write(x,y,z,m);}void prepare_pair_write(B t,size_t n){grid.prepare_pair_write(t,n);}};
class Chunk_Manager{public:
 struct Listener {
  std::function<void(glm::ivec3)> callback;
  explicit operator bool()const{return bool(callback);}
  void operator()(glm::ivec3 p,std::nullopt_t=std::nullopt)const{callback(p);}
  template<class F> Listener& operator=(F&& f){callback=std::forward<F>(f);return *this;}
 } m_block_change_listener;
'''+journal+r'''
 Block_Entity_Map m_block_entities;
 Resident_Tick_Index<Block_Entity> m_processing_entities;
 std::set<K> m_hoppers;
 Hopper_Schedule::Resident_Order m_hoppers_resident;
 std::map<K,uint64_t> m_hopper_ready,m_hopper_paused_at;
 Chunk chunk; bool loaded=true; Generator* m_world_generator=nullptr;
 int effect_failure=-1,effect_calls=0,notifications=0,saves=0;bool reject_save=false;
 void hit(){if(effect_calls++==effect_failure)throw std::bad_alloc();}
 struct Fluids{void notify_changed(Chunk_Manager& m,const glm::ivec3&){m.hit();}}m_fluids;
 static int div(int x,int n){return x>=0?x/n:(x+1)/n-1;}
 glm::ivec3 get_chunk_coords_for_world(int x,int y,int z){return {div(x,32),div(y,32),div(z,32)};}
 Chunk* get_chunk(int x,int y,int z){return !x&&!y&&!z&&loaded?&chunk:nullptr;}
 bool is_chunk_loaded(int x,int y,int z){return get_chunk(x,y,z)!=nullptr;}
 int sunlight_height_at(int,int){return 0;}
 void request_urgent_mesh_rebuild(int,int,int){hit();}
 void remove_light_source(glm::ivec3,Block_Types=Block_Types::Air){hit();}void add_light_source(glm::ivec3,Block_Types=Block_Types::Air){hit();}
 void queue_local_block_light_edit(int,int,int){hit();}void queue_sunlight_edit(int,int,int){hit();}
 bool save_chunk_to_disk(const Chunk&){hit();if(reject_save)return false;++saves;return true;}
 void index_processing_entity(const glm::ivec3&,Block_Entity&);
 void sync_block_entity(int,int,int,B,B);
 bool set_entity_block_world(glm::ivec3,Chunk&,glm::ivec3,B,B,uint8_t,std::vector<Item_Stack>* = nullptr);
 bool set_plant_block_world(glm::ivec3,B,uint8_t);
 bool place_player_block_world(glm::ivec3,B,uint8_t);
 bool edit(glm::ivec3 p,B t,uint8_t meta){
  if(!loaded)return false;
  auto old=chunk.get_block(p.x,p.y,p.z);
#if MODERN
  return set_entity_block_world(p,chunk,p,old,t,meta);
#else
  // Baseline: exact primary ordering of the old setter, not its secondary work.
  chunk.prepare_meta_write(p.x,p.y,p.z,meta);chunk.set_block(p.x,p.y,p.z,t);
  if(chunk.get_meta(p.x,p.y,p.z)!=meta)chunk.set_meta(p.x,p.y,p.z,meta);
  sync_block_entity(p.x,p.y,p.z,old,t);return true;
#endif
 }
};
'''+sync+setter+resume+r'''
static int passed=0,total=0;
static void check(bool b,const char*label){++total;passed+=b;if(!b)std::cout<<"FAIL "<<label<<'\n';}
static bool coherent(Chunk_Manager& m,glm::ivec3 p,B t,uint8_t meta,bool committed){
 auto it=m.m_block_entities.find(p);K key{p.x,p.y,p.z};bool proc=false;bool ptr=true;size_t count=0;
 m.m_processing_entities.visit([&](auto k,Block_Entity& e){if(k==key){proc=true;++count;ptr&=it!=m.m_block_entities.end()&& &it->second==&e;}});
 auto type=block_entity_type_for(t);bool needs_proc=type==E::Furnace||type==E::Infusion_Station;
 bool needs_hopper=type==E::Hopper;
 return ptr&&count<=1&&m.chunk.get_block(p.x,p.y,p.z)==(committed?t:B::Air)&&m.chunk.get_meta(p.x,p.y,p.z)==(committed?meta:0)&&
  (it!=m.m_block_entities.end())==committed&&(!committed||it->second.type==type)&&
  proc==(committed&&needs_proc)&&m.m_hoppers.contains(key)==(committed&&needs_hopper)&&m.m_hoppers_resident.contains(key)==(committed&&needs_hopper);
}
int main(){
 (void)Block_Registry::get_instance();
 const glm::ivec3 p{12,3,4},neighbor{13,3,4};
 const B types[]={B::Chest,B::Furnace,B::Alchemy_Station,B::Hopper,B::Crafting_Table,B::Anvil,B::Enchanting_Table_I,B::Copper_Dispenser,B::Copper_Dropper};
 for(B t:types)for(int n=0;n<20;++n){
  Chunk_Manager m;bool ok=false;
  fail=n;try{ok=m.edit(p,t,5);}catch(const std::bad_alloc&){}fail=-1;
  check(coherent(m,p,t,5,ok),"primary grid/entity/index consistent after allocation failure");
 }
 // Chest pairing must not be changed until both blocks exist.
 for(int n=0;n<20;++n){Chunk_Manager m; m.edit(neighbor,B::Chest,0);m.resume_pair_edit();bool ok=false;
  fail=n;try{ok=m.edit(p,B::Chest,4);}catch(const std::bad_alloc&){}fail=-1;
  auto &other=m.m_block_entities.at(neighbor);
  check(coherent(m,p,B::Chest,4,ok)&&other.has_pair()==ok&&(!ok||(other.paired_dx==-1&&m.m_block_entities.at(p).paired_dx==1)),"double chest pairing rollback");
 }
 std::cout<<"COMPARABLE "<<passed<<'/'<<total<<'\n';
#if MODERN
 // Re-run all primary fault cases then retry. A completed journal must never
 // expose the block without its entity, even if a secondary callback throws.
 for(B t:types)for(int n=0;n<20;++n){Chunk_Manager m;bool observed=true;int delivered=0;
  m.m_block_change_listener=[&](glm::ivec3 q){observed &= q==p&&coherent(m,p,t,5,true);++delivered;};
  fail=n;bool ok=m.edit(p,t,5);fail=-1;
  if(!ok)ok=m.edit(p,t,5);
  check(ok&&m.resume_pair_edit()&&observed&&delivered==1&&coherent(m,p,t,5,true),"retry exactly one primary registration and listener");
 }
 // Existing active bucket, inactive bucket and pointer replacement under failure.
 for(int n=0;n<12;++n){Resident_Tick_Index<Block_Entity> index;Block_Entity a,b;K c{0,0,0},k1{1,2,3},k2{2,3,4};index.insert(c,k1,a,false);
  bool ok=false;fail=n;try{index.insert(c,k2,b,true);ok=true;}catch(const std::bad_alloc&){}fail=-1;
  check(index.contains(c,k1)&&index.contains(c,k2)==ok&&index.active_count()==(ok?2u:0u),"inactive bucket insertion strong guarantee");
 }
 for(int n=0;n<12;++n){Resident_Tick_Index<Block_Entity> index;Block_Entity a,b;K c{0,0,0},p{1,2,3};index.insert(c,p,a,false);
  bool ok=false;fail=n;try{index.insert(c,p,b,true);ok=true;}catch(const std::bad_alloc&){}fail=-1;
  if(!ok)index.set_resident(c,true);Block_Entity* found=nullptr;index.visit([&](auto,Block_Entity& e){found=&e;});
  check(index.active_count()==1&&found==(ok?&b:&a),"failed activation preserves old pointer");
 }
 for(B t:types)for(int n=0;n<8;++n){Chunk_Manager m; m.effect_failure=n;bool ok=m.edit(p,t,5);m.effect_failure=-1;
  check(ok&&coherent(m,p,t,5,true)&&m.resume_pair_edit()&&m.saves==1,"secondary failure recovers without lost entity");
 }
 // Destruction clears owner, active index, hopper cooldown and double chest link.
 for(B t:types){Chunk_Manager m;m.edit(p,t,5);m.resume_pair_edit();if(t==B::Hopper){m.m_hopper_ready[{p.x,p.y,p.z}]=10;m.m_hopper_paused_at[{p.x,p.y,p.z}]=1;}
  if(t==B::Chest){m.edit(neighbor,B::Chest,0);m.resume_pair_edit();}
  m.effect_failure=m.effect_calls;bool ok=m.edit(p,B::Air,0);m.effect_failure=-1;
  check(ok&&m.resume_pair_edit()&&coherent(m,p,t,5,false)&&m.m_hopper_ready.empty()&&m.m_hopper_paused_at.empty()&&(t!=B::Chest||!m.m_block_entities.at(neighbor).has_pair()),"removal atomically removes owner and indices");
 }
 {Chunk_Manager m;m.edit(p,B::Chest,0);m.resume_pair_edit();m.m_block_entities.at(p).slots[0]={B::Stone,7};
  check(!m.edit(p,B::Furnace,0)&&m.chunk.get_block(p.x,p.y,p.z)==B::Chest&&m.m_block_entities.at(p).slots[0].count==7,"reject direct stateful replacement without losing contents");}
 {Chunk_Manager m;m.reject_save=true;check(m.edit(p,B::Hopper,5)&&m.m_pair_edit.has_value()&&coherent(m,p,B::Hopper,5,true),"commit keeps journal on save refusal");m.reject_save=false;check(m.resume_pair_edit()&&!m.m_pair_edit,"save refusal retry");}
 {Chunk_Manager m;m.loaded=false;check(!m.edit(p,B::Hopper,0)&&m.m_block_entities.empty(),"unloaded edit rejected");}
 // Lazy registration uses the same actual sync helper, without a grid write.
 for(int n=0;n<12;++n){Chunk_Manager m;m.chunk.set_block(p.x,p.y,p.z,B::Hopper);bool ok=false;
  fail=n;try{m.sync_block_entity(p.x,p.y,p.z,B::Air,B::Hopper);ok=true;}catch(const std::bad_alloc&){}fail=-1;
  K key{p.x,p.y,p.z};check(m.m_block_entities.contains(p)==ok&&m.m_hoppers.contains(key)==ok&&m.m_hoppers_resident.contains(key)==ok,"lazy hopper registration rollback");
  if(!ok)m.sync_block_entity(p.x,p.y,p.z,B::Air,B::Hopper);
  check(coherent(m,p,B::Hopper,0,true),"lazy hopper retry");
 }
#endif
#if PLAYER_PLACEMENT
 int bp=passed,bt=total;
 for(int n=0;n<16;++n){Chunk_Manager m;bool ok=false;
  fail=n;try{ok=m.place_player_block_world(p,B::Stone,5);}catch(const std::bad_alloc&){}fail=-1;
  check(m.chunk.get_block(p.x,p.y,p.z)==(ok?B::Stone:B::Air)&&m.chunk.get_meta(p.x,p.y,p.z)==(ok?5:0),"ordinary placement allocation atomicity");
  if(!ok)ok=m.place_player_block_world(p,B::Stone,5);
  check(ok&&m.resume_pair_edit()&&m.saves==1,"ordinary placement eventual completion");
 }
 for(int n=0;n<10;++n){Chunk_Manager m;m.effect_failure=n;bool ok=m.place_player_block_world(p,B::Stone,5);m.effect_failure=-1;
  check(ok&&m.chunk.get_block(p.x,p.y,p.z)==B::Stone&&m.resume_pair_edit()&&m.saves==1,"secondary failure does not turn commit into rejection");
 }
 for(B t:types)for(int n=0;n<12;++n){Chunk_Manager m;bool ok=false;
  fail=n;try{ok=m.place_player_block_world(p,t,5);}catch(const std::bad_alloc&){}fail=-1;
  check(coherent(m,p,t,5,ok),"player stateful placement atomicity");
 }
 {Chunk_Manager m;m.reject_save=true;check(m.place_player_block_world(p,B::Stone,5)&&m.m_pair_edit.has_value(),"primary succeeds even when writer rejects snapshot");
  check(!m.place_player_block_world(neighbor,B::Stone,0)&&m.chunk.get_block(neighbor.x,neighbor.y,neighbor.z)==B::Air,"uncompleted journal rejects subsequent placement");
  m.reject_save=false;check(m.resume_pair_edit()&&!m.place_player_block_world(p,B::Stone,0)&&m.chunk.get_meta(p.x,p.y,p.z)==5,"no-op placement not charged");}
 {Chunk_Manager m;m.place_player_block_world(p,B::Chest,0);m.resume_pair_edit();m.m_block_entities.at(p).slots[0]={B::Stone,7};
  check(!m.place_player_block_world(p,B::Stone,0)&&m.m_block_entities.at(p).slots[0].count==7,"reject overwrite existing chest");}
 {Chunk_Manager m;m.loaded=false;check(!m.place_player_block_world(p,B::Stone,0),"unloaded placement rejected");}
 std::cout<<"PLAYER_PLACEMENT "<<passed-bp<<'/'<<total-bt<<'\n';
#endif
 std::cout<<"TOTAL "<<passed<<'/'<<total<<'\n';return passed==total?0:1;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    tmp=Path(tmp);src=tmp/'test.cpp';src.write_text(code);exe=tmp/'test'
    flags=['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'] if a.sanitize else ['-O2']
    subprocess.run(['g++','-std=c++20',*flags,'-DMODERN='+str(int(modern)), '-DPLAYER_PLACEMENT='+str(int('bool Chunk_Manager::place_player_block_world(' in mc)), '-I'+a.glm_include,'-I'+str(r/'src'),str(src),str(r/'src/world/blocks/Block_Entity.cpp'),'-o',str(exe)],check=True)
    raise SystemExit(subprocess.run([str(exe)]).returncode)
