#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Actual Game handler and Copper Logic support predicates on a resident model world."""
import argparse, subprocess, tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--glm-include',default='/usr/include');p.add_argument('--sanitize',action='store_true');p.add_argument('--baseline-game');a=p.parse_args();r=Path(__file__).resolve().parents[1]
game=Path(a.baseline_game).read_text() if a.baseline_game else read_game_sources(Path(__file__).resolve().parents[1]); logic=(r/'src/world/logic/Logic_Manager.cpp').read_text()
handler=game[game.index('bool Game::handle_broken_block('):game.index('// Инструмент с "impulse_speed"')]
classify=logic[logic.index('bool Logic_Manager::is_wire('):logic.index('// --- Установка ',logic.index('bool Logic_Manager::is_wire('))]
support=logic[logic.index('bool Logic_Manager::has_support_for('):logic.index('std::vector<glm::ivec3> Logic_Manager::nodes_without_support(')]
code=r'''
#include "world/blocks/Block_Interaction.h"
#include "world/blocks/Deferred_Break_Effects.h"
#include <sstream>
#include "world/logic/Logic_Manager.h"
#include "world/logic/Copper_Automation.h"
#include "physics/Falling_Blocks.h"
#include "physics/Tnt_Queue.h"
#include <map>
#include <set>
#include <array>
#include <memory>
#include <iostream>
using B=Block_Types;using K=std::array<int,3>;
Block_Registry::Block_Registry(){m_properties.resize(1024);m_properties.at(static_cast<size_t>(B::Stone)).is_solid=true;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<size_t>(t));}
const glm::ivec3 kDirs[6]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
constexpr uint8_t kAttachMask=7;
class Chunk_Manager {public:
 std::map<K,std::pair<B,uint8_t>> blocks;std::set<K> absent;K reject{999,0,0};int edits=0,invalid_reads=0;
 static K key(glm::ivec3 p){return {p.x,p.y,p.z};}
 static int div(int x,int n){return x>=0?x/n:(x+1)/n-1;}
 glm::ivec3 get_chunk_coords_for_world(int x,int y,int z)const{return {div(x,Config::chunk_size),div(y,Config::chunk_height),div(z,Config::chunk_size)};}
 bool is_chunk_loaded(int x,int y,int z)const{return !absent.contains({x,y,z});}
 B get_block_world(int x,int y,int z){auto c=get_chunk_coords_for_world(x,y,z);if(y>=Config::world_min_y&&y<=Config::world_max_y&&!is_chunk_loaded(c.x,c.y,c.z))++invalid_reads;auto it=blocks.find({x,y,z});return it==blocks.end()?B::Air:it->second.first;}
 uint8_t get_block_meta_world(int x,int y,int z){auto it=blocks.find({x,y,z});return it==blocks.end()?0:it->second.second;}
 void put(glm::ivec3 p,B b,uint8_t m=0){blocks[key(p)]={b,m};}
 bool set_plant_block_world(glm::ivec3 p,B b,uint8_t m){if(key(p)==reject)return false;put(p,b,m);++edits;return true;}
};
Logic_Manager::World_Access make_chunk_world(Chunk_Manager& c){Logic_Manager::World_Access w{};w.type=[&](int x,int y,int z){return c.get_block_world(x,y,z);};w.meta=[&](int x,int y,int z){return c.get_block_meta_world(x,y,z);};return w;}
class Crop_Manager {public:static bool is_crop_block(B b){return b==B::Wheat_Crop_3;}int removed=0;void remove(glm::ivec3){++removed;}};
class Sapling_Manager {public:static bool is_sapling(B b){return b==B::Oak_Sapling;}int removed=0;bool reject=false;void remove(glm::ivec3){if(reject)throw std::bad_alloc();++removed;}};
class Dropped_Item_Manager {public:std::vector<B> loot;bool reject=false;
 bool prepare_piston_drops(const std::vector<std::pair<glm::ivec3,B>>& drops,std::function<void()>& publish){if(reject)return false;loot.reserve(loot.size()+drops.size());publish=[this,drops]{for(auto [p,b]:drops)loot.push_back(b);};return true;}};
namespace Audio {enum class Sound{BlockCrack};}
Audio::Sound audio_material(B){return Audio::Sound::BlockCrack;}
struct Audio_Model{bool reject=false;int calls=0;bool available(){return true;}void play(Audio::Sound,glm::vec3,float,int){++calls;if(reject)throw std::bad_alloc();}};
class Game {public:
 std::unique_ptr<Chunk_Manager> m_chunk_manager_ptr=std::make_unique<Chunk_Manager>();
 std::unique_ptr<Crop_Manager> m_crops_ptr=std::make_unique<Crop_Manager>();
 std::unique_ptr<Sapling_Manager> m_saplings_ptr=std::make_unique<Sapling_Manager>();
 std::unique_ptr<Dropped_Item_Manager> m_dropped_items_ptr=std::make_unique<Dropped_Item_Manager>();
 Falling_Blocks m_falling_blocks;Tnt_Queue m_tnt;Audio_Model m_audio;
 Deferred_Break_Effects m_deferred_break_effects;
 Deferred_Break_Effects::Result check_broken_neighbor(glm::ivec3,int,bool);
 void retry_deferred_break_effects() noexcept;
 bool handle_broken_block(Broken_Block_Event&);
};
'''+classify+support+handler+('void Game::retry_deferred_break_effects() noexcept {}\n' if a.baseline_game else '')+r'''
int main(){int passed=0,total=0;auto check=[&](bool b,const char* msg){++total;passed+=b;if(!b)std::cout<<"FAIL "<<msg<<'\n';};
 const glm::ivec3 p{4,4,4},right=p+glm::ivec3(1,0,0),left=p-glm::ivec3(1,0,0),above=p+glm::ivec3(0,1,0),front=p+glm::ivec3(0,0,1);
 auto event=[&](B t=B::Stone,bool drops=true){Broken_Block_Event e;e.position=p;e.type=t;e.allow_drops=drops;return e;};
 {Game g;auto& c=*g.m_chunk_manager_ptr;auto& loot=*g.m_dropped_items_ptr;c.put(right,B::Lever_On,1);c.put(left,B::Lever_On,0);c.put(above,B::Piston);c.put(front,B::Copper_Wire,0);c.put(front-glm::ivec3(0,1,0),B::Stone);
 auto e=event();loot.reject=true;check(!g.handle_broken_block(e)&&e.effects_cursor==4&&c.edits==0&&loot.loot.empty(),"drop prepare rejects before removal");
 loot.reject=false;c.reject=Chunk_Manager::key(left);check(!g.handle_broken_block(e)&&e.effects_cursor==5&&c.edits==1&&loot.loot.size()==1&&loot.loot[0]==B::Lever,"first committed, second rejected");
 c.reject={999,0,0};check(g.handle_broken_block(e)&&e.effects_cursor==10&&c.edits==2&&loot.loot.size()==2,"retry removes second only");
 check(c.get_block_world(above.x,above.y,above.z)==B::Piston&&c.get_block_world(front.x,front.y,front.z)==B::Copper_Wire,"full cube and supported wire unchanged");
 check(g.handle_broken_block(e)&&c.edits==2&&loot.loot.size()==2&&g.m_audio.calls==2,"completed event idempotent");}
 {Game g;auto& c=*g.m_chunk_manager_ptr;c.put(right,B::Lever_On,1);auto e=event(B::Stone,false);g.m_audio.reject=true;g.m_dropped_items_ptr->reject=true;
 check(g.handle_broken_block(e)&&c.edits==1&&g.m_dropped_items_ptr->loot.empty(),"creative no loot, audio failure irrelevant");}
 {Game g;auto& c=*g.m_chunk_manager_ptr;auto e=event();e.position={Config::chunk_size-1,4,4};auto q=e.position+glm::ivec3(1,0,0);c.put(q,B::Lever_On,1);c.absent.insert(Chunk_Manager::key(c.get_chunk_coords_for_world(q.x,q.y,q.z)));
 check(g.handle_broken_block(e)&&c.invalid_reads==0&&c.edits==0,"unloaded neighbor not read or edited");}
 {Game g;auto& c=*g.m_chunk_manager_ptr;auto e=event();e.position={Config::chunk_size,4,4};auto q=e.position-glm::ivec3(1,0,0);c.put(q,B::Lever_On,0);c.absent.insert(Chunk_Manager::key(c.get_chunk_coords_for_world(e.position.x,e.position.y,e.position.z)));
 check(g.handle_broken_block(e)&&c.invalid_reads==0&&c.edits==0,"unloaded support not read or edited");}
 {Game g;auto e=event(B::Oak_Sapling);g.m_saplings_ptr->reject=true;check(!g.handle_broken_block(e)&&e.effects_cursor==2&&g.m_audio.calls==0,"plant failure retained");g.m_saplings_ptr->reject=false;check(g.handle_broken_block(e)&&g.m_saplings_ptr->removed==1,"plant retry");}
 {Game g;auto e=event(B::Oak_Sapling);g.m_chunk_manager_ptr->put(p,B::Oak_Sapling);check(g.handle_broken_block(e)&&g.m_saplings_ptr->removed==0,"new sapling protected");}
 {Game g;auto e=event(B::Wheat_Crop_3);check(g.handle_broken_block(e)&&g.m_crops_ptr->removed==1,"crop index removed");}
 {Game g;auto e=event(B::Wheat_Crop_3);g.m_chunk_manager_ptr->put(p,B::Wheat_Crop_3);check(g.handle_broken_block(e)&&g.m_crops_ptr->removed==0,"new crop protected");}
 {Game g;auto e=event(B::Dynamite);g.m_tnt.arm(p,0,4);check(g.handle_broken_block(e)&&!g.m_tnt.contains(p),"old TNT fuse cancelled");}
 {Game g;auto e=event(B::Dynamite);g.m_tnt.arm(p,0,4);g.m_chunk_manager_ptr->put(p,B::Dynamite);check(g.handle_broken_block(e)&&g.m_tnt.contains(p),"new TNT fuse protected");}
 {Game g;auto& c=*g.m_chunk_manager_ptr;auto first=event();auto second=event();second.position=p+glm::ivec3(1,0,0);second.play_sound=false;
 auto node=second.position+glm::ivec3(1,0,0);c.put(node,B::Lever_On,1);
 check(g.handle_broken_block(first)&&c.edits==0,"primary cannot see distant mount");
 g.m_dropped_items_ptr->reject=true;check(!g.handle_broken_block(second)&&c.edits==0&&g.m_audio.calls==2,"secondary retained without extra sound");
 g.m_dropped_items_ptr->reject=false;check(g.handle_broken_block(second)&&c.edits==1&&g.m_dropped_items_ptr->loot.size()==1&&g.m_audio.calls==2,"secondary retry detaches mount once");
 check(g.handle_broken_block(second)&&c.edits==1&&g.m_dropped_items_ptr->loot.size()==1,"secondary complete idempotent");}
 {Game g;auto& c=*g.m_chunk_manager_ptr;auto second=event(B::Stone,false);second.play_sound=false;c.put(right,B::Lever_On,1);
 check(g.handle_broken_block(second)&&c.edits==1&&g.m_dropped_items_ptr->loot.empty()&&g.m_audio.calls==0,"creative secondary no drop or sound");}

 // Check actual Game handler after streaming, not only the first skipped read.
 for(int axis=0;axis<3;++axis)for(int sign:{-1,1})for(bool drops:{false,true}){
   Game g;auto& c=*g.m_chunk_manager_ptr;auto e=event(B::Stone,drops);
   e.position={4,4,4};e.position[axis]=sign>0?31:0;glm::ivec3 dir(0);dir[axis]=sign;auto q=e.position+dir;
   int meta=axis*2+(sign>0?1:0);c.put(q,B::Lever_On,uint8_t(meta));
   auto key=Chunk_Manager::key(c.get_chunk_coords_for_world(q.x,q.y,q.z));c.absent.insert(key);
   check(g.handle_broken_block(e)&&g.m_deferred_break_effects.size()>0&&c.edits==0&&c.invalid_reads==0,"missing neighbour admitted");
   g.retry_deferred_break_effects();check(c.edits==0&&c.invalid_reads==0,"absent chunk untouched on retry");
   c.absent.erase(key);g.retry_deferred_break_effects();
   check(c.edits==1&&g.m_dropped_items_ptr->loot.size()==size_t(drops)&&g.m_deferred_break_effects.size()==0,"arrival removes mount with captured mode");
   g.retry_deferred_break_effects();check(c.edits==1&&g.m_dropped_items_ptr->loot.size()==size_t(drops),"arrival cannot duplicate loot");
 }
 {Game g;auto& c=*g.m_chunk_manager_ptr;auto e=event();e.position={31,4,4};auto q=e.position+glm::ivec3(1,0,0);c.put(q,B::Lever_On,1);
  auto key=Chunk_Manager::key(c.get_chunk_coords_for_world(q.x,q.y,q.z));c.absent.insert(key);g.handle_broken_block(e);
  c.put(e.position,B::Stone);c.absent.erase(key);g.retry_deferred_break_effects();check(c.edits==0&&g.m_deferred_break_effects.size()==0,"restored support cancels delayed removal");}
 {Game g;auto& c=*g.m_chunk_manager_ptr;auto e=event();e.position={31,4,4};auto q=e.position+glm::ivec3(1,0,0);c.put(q,B::Lever_On,1);
  auto key=Chunk_Manager::key(c.get_chunk_coords_for_world(q.x,q.y,q.z));c.absent.insert(key);g.handle_broken_block(e);
  c.put(q,B::Lever_On,0);c.put(q+glm::ivec3(1,0,0),B::Stone);c.absent.erase(key);g.retry_deferred_break_effects();check(c.edits==0&&g.m_deferred_break_effects.size()==0,"replacement with different support protected");}
 {Game g;auto& c=*g.m_chunk_manager_ptr;auto e=event();e.position={32,4,4};auto q=e.position-glm::ivec3(1,0,0);c.put(q,B::Lever_On,0);
  auto key=Chunk_Manager::key(c.get_chunk_coords_for_world(e.position.x,e.position.y,e.position.z));c.absent.insert(key);g.handle_broken_block(e);
  check(g.m_deferred_break_effects.size()>0&&c.invalid_reads==0,"missing support retained");c.absent.erase(key);
  g.m_dropped_items_ptr->reject=true;g.retry_deferred_break_effects();check(c.edits==0&&g.m_deferred_break_effects.size()>0,"failed delayed drop preparation retains event");
  g.m_dropped_items_ptr->reject=false;c.reject=Chunk_Manager::key(q);g.retry_deferred_break_effects();check(c.edits==0&&g.m_dropped_items_ptr->loot.empty()&&g.m_deferred_break_effects.size()>0,"failed delayed edit retains event");
  c.reject={999,0,0};g.retry_deferred_break_effects();check(c.edits==1&&g.m_dropped_items_ptr->loot.size()==1&&g.m_deferred_break_effects.size()==0,"support arrival eventually commits");}
 {Game g;auto& c=*g.m_chunk_manager_ptr;auto e=event(B::Stone,false);e.position={31,4,4};auto q=e.position+glm::ivec3(1,0,0);c.put(q,B::Lever_On,1);
  auto key=Chunk_Manager::key(c.get_chunk_coords_for_world(q.x,q.y,q.z));c.absent.insert(key);g.handle_broken_block(e);
  std::stringstream saved;g.m_deferred_break_effects.save(saved);g.m_deferred_break_effects.clear();
  check(g.m_deferred_break_effects.load(saved)&&g.m_deferred_break_effects.size()>0,"pending Creative event survives snapshot");c.absent.erase(key);g.retry_deferred_break_effects();check(c.edits==1&&g.m_dropped_items_ptr->loot.empty(),"restored Creative event never drops loot");}
 {Game g;auto& c=*g.m_chunk_manager_ptr;auto e=event();e.position={4,31,4};auto q=e.position+glm::ivec3(0,1,0);c.put(q,B::Sand);
  auto key=Chunk_Manager::key(c.get_chunk_coords_for_world(q.x,q.y,q.z));c.absent.insert(key);g.handle_broken_block(e);g.m_falling_blocks.clear();
  check(g.m_deferred_break_effects.size()>0,"granular wake retained across missing upper chunk");c.absent.erase(key);g.retry_deferred_break_effects();
  check(g.m_falling_blocks.pending()>0&&g.m_deferred_break_effects.size()>0,"gravity wake retried until settling");
  g.m_falling_blocks.clear();g.retry_deferred_break_effects();check(g.m_falling_blocks.pending()>0,"lost physics queue wakes again");
  c.put(q,B::Air);g.retry_deferred_break_effects();check(g.m_deferred_break_effects.size()==0,"settled gravity event retires");}
 std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;}
'''
with tempfile.TemporaryDirectory() as d:
 d=Path(d);(d/'test.cpp').write_text(code);flags=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'] if a.sanitize else []
 subprocess.run(['g++','-std=c++20','-O1',*flags,'-I'+str(r/'src'),'-I'+a.glm_include,str(d/'test.cpp'),'-o',str(d/'test')],check=True);subprocess.run([str(d/'test')],check=True)
