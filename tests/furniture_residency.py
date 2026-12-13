#!/usr/bin/env python3
"""Test the real furniture companion residency helper, with a minimal world fixture."""
import argparse,subprocess,tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));p.add_argument('--glm-include',default='/usr/include');a=p.parse_args();r=a.project.resolve();s=(r/'src/world/blocks/Block_Interaction.cpp').read_text()
start=s.index('bool furniture_companion_resident(');end=s.index('\n}',start)+2
code=r'''
#include "world/blocks/Bed_Mechanics.h"
#include <iostream>
#include <optional>
constexpr auto door=static_cast<Block_Types>(1000),bed=static_cast<Block_Types>(1001);
Block_Registry::Block_Registry(){m_properties.resize(1002);m_properties[1000].shape=Block_Shape::Door;m_properties[1001].shape=Block_Shape::Bed;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types t)const{return m_properties[static_cast<Block_ID>(t)];}
class Chunk_Manager {public: std::optional<glm::ivec3> loaded; static int div(int x,int n){return x>=0?x/n:(x+1)/n-1;}
 glm::ivec3 get_chunk_coords_for_world(int x,int y,int z)const{return {div(x,Config::chunk_size),div(y,Config::chunk_height),div(z,Config::chunk_size)};}
 bool is_chunk_loaded(int x,int y,int z)const{return loaded&&*loaded==glm::ivec3{x,y,z};}};
'''+s[start:end]+r'''
int main(){int passed=0,total=0;auto check=[&](bool b,const char* label){++total;passed+=b;std::cout<<(b?"PASS ":"FAIL ")<<label<<'\n';};Chunk_Manager m;
 for(int y:{-33,-1,31,63}){glm::ivec3 low{0,y,0},high{0,y+1,0};m.loaded=m.get_chunk_coords_for_world(low.x,low.y,low.z);check(!furniture_companion_resident(low,door,0,m),"door missing upper");check(furniture_companion_resident(high,door,8,m),"door lower available");m.loaded=m.get_chunk_coords_for_world(high.x,high.y,high.z);check(furniture_companion_resident(low,door,0,m),"door upper available");check(!furniture_companion_resident(high,door,8,m),"door missing lower");}
 for(auto meta:{Block_Meta::facing_east,Block_Meta::facing_west,Block_Meta::facing_south,Block_Meta::facing_north}){auto d=Bed_Mechanics::forward(meta);glm::ivec3 foot{d.x>0?31:d.x<0?0:15,0,d.z>0?31:d.z<0?0:15};auto head=Bed_Mechanics::companion(foot,meta);m.loaded=m.get_chunk_coords_for_world(foot.x,foot.y,foot.z);check(!furniture_companion_resident(foot,bed,meta,m),"bed missing head");check(furniture_companion_resident(head,bed,meta|8,m),"bed foot available");m.loaded=m.get_chunk_coords_for_world(head.x,head.y,head.z);check(furniture_companion_resident(foot,bed,meta,m),"bed head available");check(!furniture_companion_resident(head,bed,meta|8,m),"bed missing foot");}
 m.loaded.reset();check(furniture_companion_resident({0,0,0},Block_Types::Stone,0,m),"ordinary block unchanged");check(furniture_companion_resident({0,Config::world_max_y,0},door,0,m),"orphan at world limit removable");std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;}
'''
with tempfile.TemporaryDirectory() as d:
    d=Path(d);(d/'test.cpp').write_text(code);subprocess.run(['g++','-std=c++20','-O2','-I'+str(r/'src'),'-I'+a.glm_include,str(d/'test.cpp'),'-o',str(d/'test')],check=True);subprocess.run([str(d/'test')],check=True)
