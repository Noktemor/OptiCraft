#!/usr/bin/env python3
"""Adaptive block-only propagation: production GLSL vs scalar BFS, all pass
counts, seed preservation and production certificate/admission under UBSan."""
from pathlib import Path
helper=Path(__file__).with_name('test_vulkan_stage42_light_propagation.py').read_text()
exec(helper[:helper.index("cpp=r'''")],globals())
cpp=r'''
#include "world/generation/Gpu_Overlay_Work.h"
#include <array>
#include <cassert>
#include <iostream>
using namespace Generation_Light_Propagation;
int main(){
 std::array<uint32_t,block_words> blocks{};
 std::array<uint32_t,light_words> seeds{},result{};
 std::array<uint32_t,transparency_words> bits{};
 std::array<bool,65536> transparent{};
 auto read=[](auto& a){std::cin.read(reinterpret_cast<char*>(a.data()),a.size()*sizeof(a[0]));};
 read(blocks);read(bits);read(seeds);read(result);assert(std::cin);
 for(size_t i=0;i<transparent.size();++i)transparent[i]=(bits[i/32]>>(i%32))&1u;
 assert(matches<true>(seeds,result,blocks,transparent.data()));
 for(size_t i: {size_t(0),size_t(31),size_t(1024),voxels-1}) {
  for(unsigned shift:{0u,4u}) {
   result[i/4]^=1u<<((i&3u)*8u+shift);
   assert(!matches<true>(seeds,result,blocks,transparent.data()));
   result[i/4]^=1u<<((i&3u)*8u+shift);
  }
 }
 Gpu_Overlay_Work w;std::vector<uint32_t> base(block_words);std::array<uint8_t,65536> emission{};
 for(unsigned level=0;level<=255;++level){
  emission[65535]=uint8_t(level);emission[7]=uint8_t(level/2);base.back()=0xfffe0000u;
  emission[65534]=uint8_t(level);
  uint32_t cmd=0x8000ffffu;assert(w.prepare(0,base,std::span(&cmd,1)));
  w.prepare_propagation(emission.data());assert(w.propagation_passes==(level>1?std::min(level,14u)-1:0));
  assert(w.propagate==(level>1));
  base.back()=0;assert(w.prepare(0,base,std::span(&cmd,1)));w.prepare_propagation(emission.data());assert(!w.propagate);
  cmd=7;assert(w.prepare(0,base,std::span(&cmd,1)));w.prepare_propagation(emission.data());
  assert(w.propagation_passes==(level/2>1?std::min(level/2,14u)-1:0));
  cmd=65535;assert(w.prepare(0,base,std::span(&cmd,1)));w.prepare_propagation(emission.data());
  assert(w.propagation_passes==(level>1?std::min(level,14u)-1:0));
 }
 for(unsigned count=1;count<=max_block_passes;++count){
  unsigned read=100;
  for(unsigned p=0;p<count;++p){auto v=block_iteration(3,9,100,10000,20000,p,count);
   assert(v.readBase==read&&v.writeBase!=read&&v.writeBase!=100&&v.transparencyBase==(9|block_only_flag));read=v.writeBase;}
  assert(read==20000);
 }
}
'''
with tempfile.TemporaryDirectory() as td:
 p=Path(td);f=p/'verify.cpp';f.write_text(cpp)
 subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(root/'src'),str(f),'-o',str(p/'verify')],check=True)
 cases=0
 for level in range(1,15):
  for variant in range(2):
   ids,seeds=scene((level+variant*5)%12)
   # All block seeds <= level; include opaque source at max level, random sky
   # unchanged even where its independent BFS would spread.
   seeds=[(v&240)|min(v&15,level) for v in seeds]
   source_idx=(level*2371+variant*1024)%N;ids[source_idx]=65535;seeds[source_idx]=(seeds[source_idx]&240)|level
   transparent=[i%5!=1 for i in range(65536)];transparent[0]=True;transparent[65535]=False;transparent[65534]=False
   bits=[sum(int(transparent[i+j])<<j for j in range(32)) for i in range(0,65536,32)]
   blocks=[ids[i]|(ids[i+1]<<16) for i in range(0,N,2)]
   seed_words=packed(seeds);expected=packed([(a&240)|(b&15) for a,b in zip(seeds,bfs(ids,transparent,seeds))])
   bo=level+3;to=level+5;ro=level+7;wa=ro+W+13;wb=wa+W+11
   b=buffer(0,[guard]*bo+blocks+[guard]*9);t=buffer(3,[guard]*to+bits+[guard]*9)
   l=buffer(4,[guard]*ro+seed_words+[guard]*13+[guard]*W+[guard]*11+[guard]*W+[guard]*9)
   u1ui(loc(prog,b'blockBase'),bo);u1ui(loc(prog,b'transparencyBase'),to|0x80000000)
   count=level-1;r=ro
   for step in range(count):
    w=wb if (count-step)&1 else wa
    u1ui(loc(prog,b'readBase'),r);u1ui(loc(prog,b'writeBase'),w)
    dispatch(129,1,1);barrier(0x2000);r=w
   barrier(0x2000|0x0200);assert err()==0
   out=read(l,wb+W+9);assert out[r:r+W]==expected,(level,variant)
   assert r==(wb if count else ro)
   assert out[:ro]==[guard]*ro and out[ro:ro+W]==seed_words and out[ro+W:wa]==[guard]*13 and out[wa+W:wb]==[guard]*11 and out[-9:]==[guard]*9
   assert read(b,bo+B+9)==[guard]*bo+blocks+[guard]*9 and read(t,to+T+9)==[guard]*to+bits+[guard]*9
   subprocess.run([str(p/'verify')],input=pack(blocks+bits+seed_words+expected),check=True)
   for h in (b,t,l):delete(1,C.byref(h))
   cases+=1
  print(f'Stage44 emission {level}, {level-1} passes, 65536 bytes PASS',flush=True)
 print(f'Stage44: {cases*N} packed light bytes, {cases*8} corruption checks, all adaptive pass counts and seed preservation PASS')
