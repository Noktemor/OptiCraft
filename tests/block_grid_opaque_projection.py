#!/usr/bin/env python3
"""Exact opaque tops from the production packed-grid code, with both projection paths."""
import argparse, os, subprocess, tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));p.add_argument('--compiler',default='g++');a=p.parse_args()
r=a.project.resolve()
h=(r/'src/world/chunks/Chunk.h').read_text();c=(r/'src/world/chunks/Chunk.cpp').read_text()
meta=(r/'src/world/chunks/Chunk_MetaWord.h').read_text().replace('#pragma once','')
grid=meta+'\n'+h[h.index('class Chunk_Block_Grid {'):h.index('using Chunk_Neighbor_Lookup')]
methods=c[c.index('void Chunk_Block_Grid::apply_bits'):c.index('Chunk::Chunk(')]
code=r'''
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <mutex>
#include <random>
#include <span>
#include <unordered_map>
#include <utility>
#include <limits>
#include <vector>
using Block_ID=uint16_t;enum class Block_Types:Block_ID{Air=0,Stone=5};
namespace Config{constexpr int chunk_size=32,chunk_height=32;}
constexpr size_t k_max_block_types=65536;
namespace Initial_Sky_Cache{using Snapshot=std::shared_ptr<const std::vector<uint8_t>>;}
namespace Chunk_Residency{enum class HeapKind:uint8_t{Blocks,Proof};struct SharedHeap{const void* ptr;size_t bytes;HeapKind kind;};}

'''+grid+methods+r'''
using Grid=Chunk_Block_Grid;
using Clock=std::chrono::steady_clock;
int main(){
 std::mt19937 rng(31337);uint64_t cases=0,hash=1469598103934665603ull;
 std::array<Block_ID,Grid::voxel_count> ids{};
 for(int palette:{1,2,3,4,5,16,17,128,256,257})for(int pattern=0;pattern<12;++pattern){
  for(size_t i=0;i<ids.size();++i){
   if(pattern%3==0)ids[i]=uint16_t((i/128)%palette);
   else if(pattern%3==1)ids[i]=uint16_t((i/64+i%32)%palette);
   else ids[i]=uint16_t(rng()%palette);
  }
  std::array<uint16_t,32> counts{};for(size_t i=0;i<ids.size();++i)counts[i/1024]+=ids[i]!=0;
  Grid g;g.assign_flat(ids.data());
  std::vector<uint8_t> opacity(palette);
  for(int i=1;i<palette;++i)opacity[i]=uint8_t((pattern%4==0?0:pattern%4==1?1:rng()%2)*2);
  std::vector<uint8_t> map;for(auto id:g.palette())map.push_back(opacity[id]);
  std::array<int8_t,1024> expected,actual;expected.fill(-1);
  for(int y=31;y>=0;--y)if(counts[y])for(int k=0;k<1024;++k)
   if(expected[k]<0&&(opacity[ids[y*1024+k]]&2))expected[k]=int8_t(y);
  for(int compressed:{0,1}){
   if(compressed)g.compress_readmostly();
   assert(g.project_opaque_tops(map,actual,counts)&&actual==expected);
   if(map.size()>1)assert(!g.project_opaque_tops(std::span(map).first(map.size()-1),actual,counts));
   for(auto v:actual)hash=(hash^uint8_t(v))*1099511628211ull;
   ++cases;
  }
 }
 std::cout<<"EXACT "<<cases<<" grids and "<<cases*1024<<" columns hash "<<std::hex<<hash<<std::dec<<" PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    d=Path(d);(d/'test.cpp').write_text(code)
    subprocess.run([a.compiler,'-std=c++20','-O3',str(d/'test.cpp'),'-o',str(d/'test')],check=True)
    outputs=[]
    for mode in ('0','1'):
        env={**os.environ,'OPTICRAFT_GRID_OPAQUE_BIT_PROJECTION':mode}
        outputs.append(subprocess.check_output([str(d/'test')],env=env,text=True))
    assert outputs[0]==outputs[1],outputs
    print(outputs[0],end='')
