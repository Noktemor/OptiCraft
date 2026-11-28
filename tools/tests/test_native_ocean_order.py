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
 rng=random.Random(221);records=[0]*(1296*4);original=[7 if i%11 else 5 for i in range(32768)];ids=original[:];metas=[0]*32768;ops=[]
 def write(v,block):
  if ids[v]!=block:ids[v]=block;metas[v]=0
 for ax,az in [(rng.randrange(-2,34),rng.randrange(-2,34)) for _ in range(200)]:
  a=(az+2)*36+ax+2;h=rng.randrange(16,30);biome=rng.choice([0,36,37]);hash=rng.getrandbits(64)
  # Fixed record per anchor, including repeated visits.
  if records[a*4+1]:h,biome,lo,hi=records[a*4:a*4+4];biome-=1;hash=lo|(hi<<32)
  records[a*4:a*4+4]=[h,biome+1,hash&0xffffffff,hash>>32]
  groups=set()
  for y in range(32):
   for z in range(max(0,az-1),min(31,az+1)+1):
    for x in range(max(0,ax-1),min(31,ax+2)+1):groups.add((y*1024+z*32+x)//4)
  for group in sorted(groups):ops.append((group<<18)|0x80002000|a)
  def put(x,y,z,block):
   if 0<=x<32 and 0<=z<32 and 16<=y<48 and h+1<=y<63 and original[(y-16)*1024+z*32+x]==7:write((y-16)*1024+z*32+x,block)
  shallow=h>=49
  if biome==37 and h>=29:
   put(ax,h+1,az,184)
   for j,(dx,dz) in enumerate([(1,0),(-1,0),(0,1),(0,-1),(1,1),(-1,-1)]):
    put(ax+dx,h+1,az+dz,[186,185,187][j%3])
    if j%2==0:put(ax+dx,h+2,az+dz,187)
   if (hash>>8)%3==0:put(ax,h+2,az,188)
   if shallow and (hash>>16)%3==0:put(ax+2,h+1,az,183)
  elif biome==36 or shallow:
   for j in range(1,5+(hash>>20)%12):put(ax,h+j,az,182)
   if (hash>>8)%4==0:put(ax+1,h+1,az,183)
  else:
   for j in range(1,6+(hash>>20)%10):put(ax,h+j,az,182)
  for _ in range(30):
   v=rng.randrange(32768)
   if rng.randrange(2):
    meta=rng.randrange(256);ops.append((v<<16)|0x80000000|meta);metas[v]=meta
   else:
    block=rng.randrange(32);ops.append((v<<16)|block);write(v,block)
 raw=subprocess.check_output([str(p/'test')],input=pack([len(ops)]+ops));vals=list(struct.unpack('<%dI'%(len(raw)//4),raw));n,k=vals[:2];tasks=vals[2:2+n*3];cmd=vals[2+n*3:]
 villageOffset=131072;offset=villageOffset+7652;commands=cmd+[0]*(offset-len(cmd))+records
 before=[original[i]|original[i+1]<<16 for i in range(0,32768,2)];bo=buffer(0,before);mo=buffer(1,[0]*8192);to=buffer(2,tasks);co=buffer(3,commands);ch=buffer(4,[0]*8192)
 for name,value in [('taskCount',n),('blockBase',0),('metaBase',0),('nativeVillageOffset',villageOffset)]:u1ui(loc(prog,name.encode()),value)
 u1i=gl('glUniform1i',None,[i,i]);u1i(loc(prog,b'nativeOriginY'),16);dispatch((n+63)//64,1,1);barrier(0x2000)
 expectedBlocks=[ids[i]|ids[i+1]<<16 for i in range(0,32768,2)];expectedMeta=[sum(metas[i+k]<<(8*k) for k in range(4)) for i in range(0,32768,4)]
 actual=(u*16384)();bind(0x90D2,bo);getsub(0x90D2,0,C.sizeof(actual),actual);assert list(actual)==expectedBlocks
 metadata=(u*8192)();bind(0x90D2,mo);getsub(0x90D2,0,C.sizeof(metadata),metadata);assert list(metadata)==expectedMeta
 print('Native ocean: '+str(len(ops))+' ordered writes, exact blocks/meta, boundary anchors and immutable water')
