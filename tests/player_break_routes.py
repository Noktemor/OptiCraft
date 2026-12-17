#!/usr/bin/env python3
"""Exercise the real mining route with a minimal resident-world fixture."""
import argparse, subprocess, tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));p.add_argument('--glm-include',default='/usr/include');p.add_argument('--baseline-source',type=Path);p.add_argument('--sanitize',action='store_true');a=p.parse_args();r=a.project.resolve();s=(a.baseline_source or r/'src/world/blocks/Block_Interaction.cpp').read_text();start=s.index('bool furniture_companion_resident(');end=s.index('\n}\n\nBlock_Interaction::Block_Interaction',start)
code=r'''
#include "world/blocks/Bed_Mechanics.h"
#include "world/blocks/Block_Entity.h"
#include "world/crafting/Crop_Manager.h"
#include "world/logic/Copper_Automation.h"
#include <map>
#include <set>
#include <array>
#include <iostream>
#include <optional>
using B=Block_Types; using K=std::array<int,3>;
Block_Registry::Block_Registry(){m_properties.resize(1024);m_properties[1000].shape=Block_Shape::Door;m_properties[1001].shape=Block_Shape::Bed;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<size_t>(t));}
bool Crop_Manager::is_crop_block(B t){return t==B::Wheat_Crop_3;}
class Chunk_Manager {public:
 std::map<K,std::pair<B,uint8_t>> blocks; std::set<K> unavailable; int route=0; bool reject=false;
 static K key(glm::ivec3 p){return {p.x,p.y,p.z};}
 static int div(int x,int n){return x>=0?x/n:(x+1)/n-1;}
 glm::ivec3 get_chunk_coords_for_world(int x,int y,int z)const{return {div(x,Config::chunk_size),div(y,Config::chunk_height),div(z,Config::chunk_size)};}
 bool is_chunk_loaded(int x,int y,int z)const{return !unavailable.contains({x,y,z});}
 B get_block_world(int x,int y,int z)const{auto it=blocks.find({x,y,z});return it==blocks.end()?B::Air:it->second.first;}
 uint8_t get_block_meta_world(int x,int y,int z)const{auto it=blocks.find({x,y,z});return it==blocks.end()?0:it->second.second;}
 void put(glm::ivec3 p,B b,uint8_t m=0){blocks[key(p)]={b,m};}
 bool set_block_world(int x,int y,int z,B b){route=1;if(reject)return false;put({x,y,z},b);return true;}
 bool set_plant_block_world(glm::ivec3 p,B b,uint8_t m){route=2;if(reject)return false;put(p,b,m);return true;}
 bool set_block_pair_world(glm::ivec3 a,glm::ivec3 b,B t,uint8_t ma,uint8_t mb){route=3;if(reject)return false;put(a,t,ma);put(b,t,mb);return true;}
 bool set_blast_blocks_world(const std::vector<std::pair<glm::ivec3,B>>& v,const std::vector<uint8_t>& m){route=4;if(reject)return false;for(size_t i=0;i<v.size();++i)put(v[i].first,v[i].second,m[i]);return true;}
 bool set_structure_blocks_world(const std::vector<std::pair<glm::ivec3,B>>& v,std::vector<glm::ivec3>& changed){route=5;if(reject)return false;for(auto [p,t]:v){put(p,t);changed.push_back(p);}return true;}
};
'''+s[start:end]+('''
bool break_with_report(glm::ivec3 p,B b,uint8_t meta,Chunk_Manager& m,bool survival,std::optional<std::pair<glm::ivec3,B>>& report){report.reset();return break_furniture_or_block(p,b,meta,m,survival);}
''' if a.baseline_source else '''
bool break_with_report(glm::ivec3 p,B b,uint8_t meta,Chunk_Manager& m,bool survival,std::optional<std::pair<glm::ivec3,B>>& report){return break_furniture_or_block(p,b,meta,m,survival,&report);}
''')+r'''
int main(){int passed=0,total=0;auto check=[&](bool b,const char* msg){++total;passed+=b;if(!b)std::cout<<"FAIL "<<msg<<'\n';};
 Chunk_Manager m;const glm::ivec3 p{31,4,4};const auto dir=uint8_t(Block_Meta::facing_east);const auto q=p+Copper_Automation::direction(dir);const auto active=uint8_t(dir|Block_Meta::active_bit);
 for(bool reject:{true,false}){m.blocks.clear();m.reject=reject;m.put(p,B::Piston,active);m.put(q,B::Piston_Head,dir);check(break_furniture_or_block(p,B::Piston,active,m,true)==!reject&&m.route==3,"base + head one pair");check(m.get_block_world(p.x,p.y,p.z)==(reject?B::Piston:B::Air)&&m.get_block_world(q.x,q.y,q.z)==(reject?B::Piston_Head:B::Air),"base/head consistent");
 m.put(p,B::Piston,active);m.put(q,B::Piston_Head,dir);check(break_furniture_or_block(q,B::Piston_Head,dir,m,true)==!reject&&m.route==4,"head + base retraction one mixed edit");check(m.get_block_meta_world(p.x,p.y,p.z)==(reject?active:dir)&&m.get_block_world(q.x,q.y,q.z)==(reject?B::Piston_Head:B::Air),"head and base metadata consistent");}
 m.reject=false;m.put(p,B::Piston,active);m.put(q,B::Piston_Head,dir);m.unavailable.insert(Chunk_Manager::key(m.get_chunk_coords_for_world(q.x,q.y,q.z)));m.route=0;check(!break_furniture_or_block(p,B::Piston,active,m,true)&&m.route==0,"unloaded companion rejects");m.unavailable.clear();
 const glm::ivec3 crop{0,32,0},soil{0,31,0};for(bool reject:{true,false}){m.reject=reject;m.put(crop,B::Wheat_Crop_3);m.put(soil,B::Wild_Farmland);check(break_furniture_or_block(crop,B::Wheat_Crop_3,0,m,true)==!reject&&m.route==5,"wild farmland uses structure transaction");check(m.get_block_world(soil.x,soil.y,soil.z)==(reject?B::Wild_Farmland:B::Grass),"wild soil consistent");}
 m.reject=false;m.put(crop,B::Wheat_Crop_3);m.put(soil,B::Wild_Farmland);check(break_furniture_or_block(crop,B::Wheat_Crop_3,0,m,false)&&m.route==2&&m.get_block_world(soil.x,soil.y,soil.z)==B::Wild_Farmland,"creative preserves wild soil");
 m.put(p,B::Chest);check(break_furniture_or_block(p,B::Chest,0,m,true)&&m.route==1,"container uses entity transaction");m.put(p,B::Stone);check(break_furniture_or_block(p,B::Stone,0,m,true)&&m.route==2,"ordinary block uses journal");check(!break_furniture_or_block(p,B::Stone,0,m,true),"stale target rejected");
 const auto door=static_cast<B>(1000),bed=static_cast<B>(1001);
 std::optional<std::pair<glm::ivec3,B>> report;
 for(bool survival:{false,true})for(bool reject:{false,true})for(bool reverse:{false,true})for(B type:{door,bed,B::Piston,B::Sticky_Piston}){
   if(reverse&&(type==B::Piston||type==B::Sticky_Piston))continue;
   m.blocks.clear();m.reject=reject;
   glm::ivec3 first=type==door?glm::ivec3(0,31,0):p;
   glm::ivec3 second=first+(type==door?glm::ivec3(0,1,0):glm::ivec3(1,0,0));
   auto first_meta=type==door?uint8_t(0):type==bed?dir:active;
   auto second_type=type==B::Piston||type==B::Sticky_Piston?B::Piston_Head:type;
   auto second_meta=type==door||type==bed?uint8_t(first_meta|8):dir;
   m.put(first,type,first_meta);m.put(second,second_type,second_meta);
   report.emplace(glm::ivec3(999),B::Stone);
   bool ok=reverse?break_with_report(second,second_type,second_meta,m,survival,report):break_with_report(first,type,first_meta,m,survival,report);
   check(ok==!reject,"pair edit result");
   check(reject?!report:report&&report->first==(reverse?first:second)&&report->second==(reverse?type:second_type),"only committed companion reported");
 }
 m.blocks.clear();m.reject=false;m.put(p,B::Piston,active);m.put(q,B::Piston_Head,dir);report.emplace(p,B::Stone);
 check(break_with_report(q,B::Piston_Head,dir,m,true,report)&&!report,"retracted base is not removed");
 m.put(p,bed,dir);m.unavailable.insert(Chunk_Manager::key(m.get_chunk_coords_for_world(q.x,q.y,q.z)));report.emplace(q,bed);
 check(!break_with_report(p,bed,dir,m,true,report)&&!report,"unloaded companion not reported");m.unavailable.clear();
 m.put(p,bed,dir);m.put(q,B::Stone);report.emplace(q,bed);check(break_with_report(p,bed,dir,m,true,report)&&!report,"orphan no companion");
 std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;}
'''
with tempfile.TemporaryDirectory() as d:
 d=Path(d);(d/'test.cpp').write_text(code);subprocess.run(['g++','-std=c++20','-O1',*(['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'] if a.sanitize else []),'-I'+str(r/'src'),'-I'+a.glm_include,str(d/'test.cpp'),str(r/'src/world/blocks/Block_Entity.cpp'),'-ffunction-sections','-Wl,--gc-sections','-o',str(d/'test')],check=True);subprocess.run([str(d/'test')],check=True)
