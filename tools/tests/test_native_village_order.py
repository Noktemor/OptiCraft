#!/usr/bin/env python3
"""Deferred GPU plant markers preserve packet order and immutable-air predicates."""
from pathlib import Path
import random,struct,subprocess,tempfile
helper=Path(__file__).with_name('test_vulkan_stage38_overlay_packet.py')
exec(helper.read_text().split('# Actual production C++ compiler')[0],globals())
cpp=r'''
#include "world/generation/Gpu_Overlay_Work.h"
#include <iostream>
#include <cassert>
int main(){uint32_t n;std::cin.read(reinterpret_cast<char*>(&n),4);std::vector<uint32_t> ops(n);std::cin.read(reinterpret_cast<char*>(ops.data()),n*4);
 Gpu_Overlay_Work work;assert(work.prepare_certified_snapshot(0,ops));assert(work.valid_certified_snapshot_input());
 assert(!work.valid_snapshot_input());
 uint32_t counts[]{uint32_t(work.packet.tasks.size()),uint32_t(work.packet.commands.size())};std::cout.write(reinterpret_cast<char*>(counts),8);std::cout.write(reinterpret_cast<char*>(work.packet.tasks.data()),counts[0]*12);std::cout.write(reinterpret_cast<char*>(work.packet.commands.data()),counts[1]*4);
}
'''
with tempfile.TemporaryDirectory() as d:
 p=Path(d);(p/'test.cpp').write_text(cpp)
 subprocess.run(['c++','-std=c++20','-O2','-fsanitize=undefined','-I'+str(root/'src'),str(p/'test.cpp'),'-o',str(p/'test')],check=True)
 rng=random.Random(223);catalog=[0]*(597*2);templates={}
 for handle in range(576,596):
  entries=[]
  for _ in range(100):entries.append((rng.randrange(-2,3),rng.randrange(0,7),rng.randrange(-2,3),rng.randrange(0,32),rng.choice([0,256,256|rng.randrange(256)])))
  entries.sort(key=lambda b:(b[1],b[2],b[0]));templates[handle]=entries;catalog[handle*2]=len(catalog)
  for x,y,z,block,meta in entries:catalog.extend([(x&65535)|((y&65535)<<16),(z&65535)|(block<<16),meta])
  catalog[handle*2+1]=len(catalog)
 original=[rng.randrange(32) for _ in range(32768)];ids=original[:];metas=[0]*32768;ops=[]
 def write(v,block):
  if ids[v]!=block:ids[v]=block;metas[v]=0
 for _ in range(1000):
  v=rng.randrange(32768);meta=rng.randrange(256);ops.append((v<<16)|0x80000000|meta);metas[v]=meta
 placement=[]
 for code in range(1,22):placement.extend([rng.randrange(-62,-36),rng.randrange(65,77),rng.randrange(98,124),code])
 for group in range(8192):ops.append((group<<18)|0x80000400)
 def put(x,y,z,block,meta=0):
  if -64<=x< -32 and 64<=y<96 and 96<=z<128:
   v=(y-64)*1024+(z-96)*32+(x+64);write(v,block)
   if meta&256:metas[v]=meta&255
 for x,y,z,code in zip(placement[::4],placement[1::4],placement[2::4],placement[3::4]):
  if code==1:
   for dy in range(5):
    for dz in range(-1,2):
     for dx in range(-1,2):put(x+dx,y+dy,z+dz,5 if dy==0 else 0)
  else:
   for dx,dy,dz,block,meta in templates[576+code-2]:put(x+dx,y+dy,z+dz,block,meta)
 for _ in range(1000):
  v=rng.randrange(32768);block=rng.randrange(32);ops.append((v<<16)|block);write(v,block)
 raw=subprocess.check_output([str(p/'test')],input=pack([len(ops)]+ops));vals=list(struct.unpack('<%dI'%(len(raw)//4),raw));n,k=vals[:2];tasks=vals[2:2+n*3];cmd=vals[2+n*3:]
 treeOffset=146433;villageOffset=300000
 commands=cmd+[0]*(treeOffset-len(cmd))+catalog;commands.extend([0]*(villageOffset-len(commands)));commands.extend([21,0,0,0]+[0]*16+placement)
 before=[original[i]|original[i+1]<<16 for i in range(0,32768,2)];bo=buffer(0,before);mo=buffer(1,[0]*8192);to=buffer(2,tasks);co=buffer(3,[w&0xffffffff for w in commands]);ch=buffer(4,[0]*8192)
 for name,value in [('taskCount',n),('blockBase',0),('metaBase',0),('nativeVillageOffset',villageOffset)]:u1ui(loc(prog,name.encode()),value)
 u1i=gl('glUniform1i',None,[i,i]);u1i(loc(prog,b'nativeOriginY'),64);u1i(loc(prog,b'nativeOriginX'),-64);u1i(loc(prog,b'nativeOriginZ'),96)
 dispatch((n+63)//64,1,1);barrier(0x2000)
 expectedBlocks=[ids[i]|ids[i+1]<<16 for i in range(0,32768,2)];expectedMeta=[sum(metas[i+k]<<(8*k) for k in range(4)) for i in range(0,32768,4)]
 actual=(u*16384)();bind(0x90D2,bo);getsub(0x90D2,0,C.sizeof(actual),actual);assert list(actual)==expectedBlocks
 metadata=(u*8192)();bind(0x90D2,mo);getsub(0x90D2,0,C.sizeof(metadata),metadata);assert list(metadata)==expectedMeta
 print('Native villages: roads, all 5 templates x 4 rotations, exact ordered Air/ID/meta writes')
