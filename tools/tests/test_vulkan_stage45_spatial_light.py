#!/usr/bin/env python3
"""Production source bounds / tiled dispatch vs exact BFS, with scratch reuse.
EGL shader execution and UBSan scheduler checks; not a hardware benchmark."""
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
 std::vector<uint32_t> base(block_words);std::array<uint8_t,65536> emission{};
 std::cin.read(reinterpret_cast<char*>(base.data()),base.size()*4);
 std::cin.read(reinterpret_cast<char*>(emission.data()),emission.size());
 uint32_t n;std::cin.read(reinterpret_cast<char*>(&n),4);std::vector<uint32_t> ops(n);
 std::cin.read(reinterpret_cast<char*>(ops.data()),n*4);assert(std::cin);
 Gpu_Overlay_Work work;assert(work.prepare(0,base,ops));work.prepare_propagation(emission.data());
 assert(work.propagation_passes==(work.max_emission(emission.data())>1?work.max_emission(emission.data())-1:0));
 std::cout<<work.propagation_passes<<'\n';
 for(unsigned p=0;p<work.propagation_passes;++p){
  auto d=work.light_bounds.dispatch(p);assert(d.x*d.y*d.z<=128);
  if(p<2) assert(!d.origin&&d.x==128&&d.y==1&&d.z==1);
  if(d.origin){assert(d.origin&tiled_flag);assert((d.origin&15u)+d.x<=2&&((d.origin>>4u)&15u)+d.y<=8&&((d.origin>>8u)&15u)+d.z<=8);}
  std::cout<<d.x<<' '<<d.y<<' '<<d.z<<' '<<d.origin<<'\n';
 }
 // Diagnostic disable keeps Stage44 pass count but selects full dispatch.
 const auto count=work.propagation_passes;
 work.prepare_propagation(emission.data(),false);
 assert(work.propagation_passes==count&&!work.light_bounds.valid());
 for(unsigned p=0;p<count;++p)assert(!work.light_bounds.dispatch(p).origin);
 // Reused work must not retain old bounds.
 std::fill(base.begin(),base.end(),0);uint32_t meta=0x8000ffffu;
 assert(work.prepare(0,base,std::span(&meta,1)));work.prepare_propagation(emission.data());
 assert(!work.propagate&&!work.light_bounds.valid());
}
'''
import struct
with tempfile.TemporaryDirectory() as td:
 p=Path(td);f=p/'bounds.cpp';f.write_text(cpp)
 subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(root/'src'),str(f),'-o',str(p/'bounds')],check=True)
 transparent=[True]*65536;transparent[1]=False;transparent[65534]=False
 bits=[sum(int(transparent[i+j])<<j for j in range(32)) for i in range(0,65536,32)]
 emission=bytearray(65536)
 for level in range(1,15):emission[100+level]=level
 emission[65534]=14;emission[65535]=14
 def idx(x,y,z):return y*1024+z*32+x
 cases=[('corner',[(0,0,0,14)],[]),('opposite corner',[(31,31,31,14)],[]),('center',[(15,15,15,14)],[]),('edge',[(0,17,31,10)],[]),('face',[(31,15,15,12)],[]),('weak',[(3,5,7,4)],[]),('two passes',[(6,7,8,3)],[]),('one pass',[(31,0,31,2)],[]),('level one',[(1,1,1,1)],[]),('none',[],[]),('separated',[(0,0,0,14),(31,31,31,12)],[]),('cluster',[(24,26,25,13),(26,27,26,8)],[]),('overlay only',[],[(idx(29,2,30),65534)]),('removed source',[(30,30,30,14)],[(idx(30,30,30),0),(idx(29,29,29),106)]),('overwritten',[],[(idx(4,5,6),65535),(idx(4,5,6),103)]),('metadata only',[],[(idx(31,31,31),0x80000000|65535)])]
 for level in (5,6,7,8,9,11,13):cases.append((f'random {level}',[(rng.randrange(32),rng.randrange(32),rng.randrange(32),level)],[]))
 total_old=total_new=0
 for name,sources,over in cases:
  ids=[0 if rng.random()>.12 else 1 for _ in range(N)]
  for x,y,z,e in sources:ids[idx(x,y,z)]=100+e
  base=[ids[i]|ids[i+1]<<16 for i in range(0,N,2)]
  ops=[(i<<16)|v for i,v in over] or [0x8000ffff]
  for i,v in over:
   if not v&0x80000000:ids[i]=v
  blocks=[ids[i]|ids[i+1]<<16 for i in range(0,N,2)]
  seeds=[(rng.randrange(16)<<4)|emission[v] for v in ids]
  seed_words=packed(seeds);expected=packed([(a&240)|(b&15) for a,b in zip(seeds,bfs(ids,transparent,seeds))])
  result=subprocess.check_output([str(p/'bounds')],input=pack(base)+bytes(emission)+pack([len(ops)]+ops)).decode().splitlines()
  count=int(result[0]);shapes=[tuple(map(int,r.split())) for r in result[1:]];assert len(shapes)==count
  bo=3;to=5;ro=7;wa=ro+W+13;wb=wa+W+11
  b=buffer(0,[guard]*bo+blocks+[guard]*9);t=buffer(3,[guard]*to+bits+[guard]*9)
  l=buffer(4,[guard]*ro+seed_words+[guard]*13+[guard]*W+[guard]*11+[guard]*W+[guard]*9)
  u1ui(loc(prog,b'blockBase'),bo);u1ui(loc(prog,b'transparencyBase'),to|0x80000000)
  r=ro;groups=0
  for step,(dx,dy,dz,origin) in enumerate(shapes):
   w=wb if (count-step)&1 else wa
   u1ui(loc(prog,b'readBase'),r);u1ui(loc(prog,b'writeBase'),w);u1ui(loc(prog,b'tileOrigin'),origin)
   dispatch(dx,dy,dz);barrier(0x2000);r=w;groups+=dx*dy*dz
  barrier(0x2000|0x0200);assert err()==0
  out=read(l,wb+W+9);assert out[r:r+W]==expected,name
  assert r==(wb if count else ro)
  assert out[:ro]==[guard]*ro and out[ro:ro+W]==seed_words and out[ro+W:wa]==[guard]*13 and out[wa+W:wb]==[guard]*11 and out[-9:]==[guard]*9
  assert read(b,bo+B+9)==[guard]*bo+blocks+[guard]*9 and read(t,to+T+9)==[guard]*to+bits+[guard]*9
  for h in (b,t,l):delete(1,C.byref(h))
  if name in ('corner','opposite corner','cluster','overlay only'):assert groups<count*128
  if name=='separated':assert groups==count*128
  total_old+=count*128;total_new+=groups
  print(f'{name}: {count} passes, {groups}/{count*128} groups, {N} bytes PASS',flush=True)
 print(f'Stage45: {len(cases)*N} bytes, {total_new}/{total_old} workgroups, {len(cases)} cases PASS')
