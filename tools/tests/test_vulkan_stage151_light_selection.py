#!/usr/bin/env python3
"""Compile the exact Chunk_Manager::collect_visual_block_lights body with tiny test doubles."""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[2]
cpp=(root/'src/world/chunks/Chunk_Manager.cpp').read_text()
needle='std::vector<Chunk_Manager::Visual_Block_Light> Chunk_Manager::collect_visual_block_lights('
body=cpp[cpp.index(needle):]
assert body.rstrip().endswith('}')
fixture=r'''
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>
#include <cassert>
#include <iostream>
namespace glm {
struct ivec3{int x,y,z;bool operator==(const ivec3&)const=default;};
struct vec3{float x,y,z;};
vec3 operator-(vec3 a,vec3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
float dot(vec3 a,vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
}
struct Chunk_Key_Hash{size_t operator()(glm::ivec3 p)const noexcept {
 return (uint64_t(uint32_t(p.x))*0x9e3779b1u)^(uint64_t(uint32_t(p.y))*0x85ebca6bu)^(uint64_t(uint32_t(p.z))*0xc2b2ae35u);}};
struct Config {static constexpr int chunk_size=32,chunk_height=32;};
int floor_div_chunk(int v,int step){int q=v/step;if(v%step<0)--q;return q;}
glm::ivec3 light_source_local(uint16_t idx){return {idx%32,idx/1024,(idx/32)%32};}
using Block_ID=uint16_t;
enum class Block_Types:uint16_t {Air=0,Sun_Stone=11,Lava=44,Torch=125};
struct Block_Registry{std::array<uint8_t,65536> table{};
 static Block_Registry&get_instance(){static Block_Registry r;return r;}
 const uint8_t* light_emission_table()const{return table.data();}};
struct Chunk {std::unordered_map<uint16_t,uint16_t> voxels;uint16_t defaultBlock=0;
 uint16_t get_block(int x,int y,int z)const{auto it=voxels.find(uint16_t((y*32+z)*32+x));return it==voxels.end()?defaultBlock:it->second;}};
struct Chunk_Manager{
 struct Visual_Block_Light{std::array<float,4> center_radius{};std::array<float,4> color_intensity{};};
 std::unordered_map<glm::ivec3,std::vector<uint16_t>,Chunk_Key_Hash>m_light_sources;
 std::unordered_map<glm::ivec3,Chunk,Chunk_Key_Hash>m_chunks;
 const Chunk*get_chunk(int x,int y,int z)const{auto it=m_chunks.find({x,y,z});return it==m_chunks.end()?nullptr:&it->second;}
 std::vector<Visual_Block_Light>collect_visual_block_lights(const glm::vec3&,size_t=16)const;
};
'''
main=r'''
int main(){
 auto& r=Block_Registry::get_instance();
 r.table[125]=10;r.table[11]=14;r.table[44]=5;
 Chunk_Manager mgr;
 // Torch at negative chunk coordinates (-1,5,-1), exact local index 31/5/31.
 uint16_t t=uint16_t((5*32+31)*32+31);
 mgr.m_chunks[{-1,0,-1}].voxels[t]=125;
 mgr.m_light_sources[{-1,0,-1}]={t};
 auto found=mgr.collect_visual_block_lights({0,5,0});
 assert(found.size()==1 && found[0].center_radius[0]==-.5f && found[0].center_radius[2]==-.5f);
 assert(found[0].color_intensity[1]==.66f);
 assert(mgr.collect_visual_block_lights({0,0,0},0).empty());
 // Removing a torch must not resurrect a stale emitter index.
 mgr.m_chunks[{-1,0,-1}].voxels[t]=0;
 assert(mgr.collect_visual_block_lights({0,5,0}).empty());
 // Two ranked emitters: closest and stronger at equal distance.
 mgr.m_chunks[{0,0,0}].voxels[0]=125;
 mgr.m_chunks[{0,0,0}].voxels[1]=11;
 mgr.m_light_sources[{0,0,0}]={0,1};
 assert(mgr.collect_visual_block_lights({1.5f,.5f,.5f},1)[0].color_intensity[1]==.95f);
 // Thousands of lava sources cannot cause an unbounded result list or full scan.
 mgr.m_chunks[{0,0,1}].defaultBlock=44;
 auto& lava=mgr.m_light_sources[{0,0,1}];
 for(unsigned k=0;k<32768;++k)lava.push_back(uint16_t(k));
 auto sample=mgr.collect_visual_block_lights({0,0,31},16);
 assert(sample.size()<=16 && sample.size()>=1);
 std::cout<<"Stage151 C++ selection: negative coords, stale IDs, top-N, 32768 lava emitters PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
 p=Path(d)/'scene.cpp';p.write_text(fixture+body+'\n'+main)
 cmd=['g++','-std=c++20','-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all',str(p),'-o',str(Path(d)/'scene')]
 subprocess.run(cmd,check=True,timeout=60)
 subprocess.run([str(Path(d)/'scene')],check=True,timeout=30)
