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
 rng=random.Random(223);mask=(1<<64)-1
 def next_rng(state):
  state=(state+0x9e3779b97f4a7c15)&mask;v=state;v=((v^(v>>30))*0xbf58476d1ce4e5b9)&mask;v=((v^(v>>27))*0x94d049bb133111eb)&mask;return state,(v^(v>>31))>>32
 villageOffset=300000;glowOffset=villageOffset+58916;sceneOffset=villageOffset+353828
 for originY in [-160,-128,-64,0,64,128]:
  original=[0 if i%7 else 5 for i in range(32768)];ids=original[:];metas=[0]*32768;ops=[];records=[v for _ in range(2304*32) for v in (1,0,0,0)];anchors=[]
  def put(x,y,z,block):
   if 0<=x<32 and 0<=z<32 and originY<=y<originY+32:
    v=(y-originY)*1024+z*32+x
    if original[v]==0 and ids[v]!=block:ids[v]=block;metas[v]=0
  for _ in range(500):
   v=rng.randrange(32768);meta=rng.randrange(256);ops.append((v<<16)|0x80000000|meta);metas[v]=meta
  for ax,az in [(-2,2),(2,2),(6,8),(8,6),(16,16),(33,30)]:
   a=(az+8)*48+ax+8;anchors.extend([a,2]);floor,ceiling=-151,131;state=rng.getrandbits(64);records[a*128:a*128+4]=[floor,ceiling,state&0xffffffff,state>>32]
   bottom=floor+1;top=ceiling-1;h=top-bottom+1
   for y in range(bottom,top+1):put(ax,y,az,176)
   stride=max(3,h//5)
   for tier,level in enumerate(range(bottom+2,top-1,stride)):
    reach=3 if tier%2==0 else 2
    for direction in range(4):
     dx=int(direction==0)-int(direction==1);dz=int(direction==2)-int(direction==3);bx,bz=ax,az
     for j in range(1,reach+1):
      bx,bz=ax+dx*j,az+dz*j;put(bx,level+int(j>2),bz,176)
     for ox in range(-1,2):
      for oz in range(-1,2):put(bx+ox,level+1,bz+oz,177)
     state,value=next_rng(state);hang=1+value%4
     for j in range(1,hang+1):put(bx,level-j,bz,35 if j==hang else 177)
    if tier%2==0:
     for dx in range(-1,2):
      for dz in range(-1,2):put(ax+dx,level+2,az+dz,177)
     put(ax,level+2,az,193)
   for dx in range(-2,3):
    for dz in range(-2,3):
     if dx*dx+dz*dz<=5:put(ax+dx,top-1,az+dz,177)
   put(ax,top,az,193)
  for group in range(8192):ops.append((group<<18)|0x80003fff)
  for _ in range(500):
   v=rng.randrange(32768);block=rng.randrange(32);ops.append((v<<16)|block)
   if ids[v]!=block:ids[v]=block;metas[v]=0
  raw=subprocess.check_output([str(p/'test')],input=pack([len(ops)]+ops));vals=list(struct.unpack('<%dI'%(len(raw)//4),raw));n,k=vals[:2];tasks=vals[2:2+n*3];cmd=vals[2+n*3:]
  commands=cmd+[0]*(glowOffset-len(cmd))+records;commands.extend([0]*(sceneOffset-len(commands)));commands.extend([len(anchors)//2,0,0,0]+anchors)
  bo=buffer(0,[original[i]|original[i+1]<<16 for i in range(0,32768,2)]);mo=buffer(1,[0]*8192);to=buffer(2,tasks);co=buffer(3,[w&0xffffffff for w in commands]);ch=buffer(4,[0]*8192)
  for name,value in [('taskCount',n),('blockBase',0),('metaBase',0),('nativeVillageOffset',villageOffset)]:u1ui(loc(prog,name.encode()),value)
  u1i=gl('glUniform1i',None,[i,i]);u1i(loc(prog,b'nativeOriginY'),originY);dispatch((n+63)//64,1,1);barrier(0x2000)
  actual=(u*16384)();bind(0x90D2,bo);getsub(0x90D2,0,C.sizeof(actual),actual);assert list(actual)==[ids[i]|ids[i+1]<<16 for i in range(0,32768,2)],originY
  metadata=(u*8192)();bind(0x90D2,mo);getsub(0x90D2,0,C.sizeof(metadata),metadata);assert list(metadata)==[sum(metas[i+j]<<(8*j) for j in range(4)) for i in range(0,32768,4)],originY
  print(f'Native Glowwood scene: Y={originY}, exact trunk/branches/leaves/berries/blooms and metadata',flush=True)
