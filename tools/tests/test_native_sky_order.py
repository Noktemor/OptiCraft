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
 rng=random.Random(222);records=[v for _ in range(2304*4) for v in (1,0,0,0)]
 catalog=[0]*(597*2);templates={}
 for handle in range(396,432):
  entries=[]
  for _ in range(60):entries.append((rng.randrange(-2,3),rng.randrange(1,7),rng.randrange(-2,3),rng.randrange(1,32)))
  entries.sort(key=lambda b:(b[1],b[2],b[0]));templates[handle]=entries;catalog[handle*2]=len(catalog)
  for x,y,z,block in entries:catalog.extend([(x&65535)|((y&65535)<<16),(z&65535)|(block<<16)])
  catalog[handle*2+1]=len(catalog)
 original=[0 if i%11 else 5 for i in range(32768)];ids=original[:];metas=[0]*32768;ops=[]
 def put(x,y,z,block):
  if 0<=x<32 and 0<=z<32 and 200<=y<232:
   v=(y-200)*1024+z*32+x
   if original[v]==0 and ids[v]!=block:ids[v]=block;metas[v]=0
 for ax,az in [(rng.randrange(-2,34),rng.randrange(-2,34)) for _ in range(40)]:
  a=(az+8)*48+ax+8
  if records[a*16+1]==0:
   for seg in range(2):
    bottom=rng.randrange(201,208)+seg*12;top=bottom+2;handle=396+rng.randrange(36);flags=rng.randrange(2)|((3+rng.randrange(10))<<8)
    records[a*16+seg*4:a*16+seg*4+4]=[bottom,top,handle,flags]
  groups=set()
  for y in range(32):
   for z in range(max(0,az-2),min(31,az+2)+1):
    for x in range(max(0,ax-2),min(31,ax+2)+1):groups.add((y*1024+z*32+x)//4)
  for group in sorted(groups):ops.append((group<<18)|0x80003000|a)
  for seg in range(2):
   bottom,top,handle,flags=records[a*16+seg*4:a*16+seg*4+4]
   if 231>=top+1 and 200<=top+16:
    for x,y,z,block in templates[handle]:put(ax+x,top+y,az+z,block)
    if flags&1:put(ax,top+1,az,195)
   if 200<=bottom-1 and 231>=bottom-12:
    for j in range(1,(flags>>8)+1):put(ax,bottom-j,az,194)
  for _ in range(50):
   v=rng.randrange(32768);meta=rng.randrange(256);ops.append((v<<16)|0x80000000|meta);metas[v]=meta
 raw=subprocess.check_output([str(p/'test')],input=pack([len(ops)]+ops));vals=list(struct.unpack('<%dI'%(len(raw)//4),raw));n,k=vals[:2];tasks=vals[2:2+n*3];cmd=vals[2+n*3:]
 treeOffset=146433;villageOffset=300000;skyOffset=villageOffset+12836
 commands=cmd+[0]*(treeOffset-len(cmd))+catalog
 commands.extend([0]*(skyOffset-len(commands)));commands.extend(records)
 before=[original[i]|original[i+1]<<16 for i in range(0,32768,2)];bo=buffer(0,before);mo=buffer(1,[0]*8192);to=buffer(2,tasks);co=buffer(3,commands);ch=buffer(4,[0]*8192)
 for name,value in [('taskCount',n),('blockBase',0),('metaBase',0),('nativeVillageOffset',villageOffset)]:u1ui(loc(prog,name.encode()),value)
 u1i=gl('glUniform1i',None,[i,i]);u1i(loc(prog,b'nativeOriginY'),200);dispatch((n+63)//64,1,1);barrier(0x2000)
 expectedBlocks=[ids[i]|ids[i+1]<<16 for i in range(0,32768,2)];expectedMeta=[sum(metas[i+k]<<(8*k) for k in range(4)) for i in range(0,32768,4)]
 actual=(u*16384)();bind(0x90D2,bo);getsub(0x90D2,0,C.sizeof(actual),actual);assert list(actual)==expectedBlocks
 metadata=(u*8192)();bind(0x90D2,mo);getsub(0x90D2,0,C.sizeof(metadata),metadata);assert list(metadata)==expectedMeta
 print('Native sky: '+str(len(ops))+' ordered writes, exact trees/flowers/vines/meta, boundaries and immutable air')
