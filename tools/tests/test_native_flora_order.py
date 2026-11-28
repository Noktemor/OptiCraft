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
 rng=random.Random(220);flora=[]
 for col in range(1024):flora.extend([64+rng.randrange(32),10 if col%3==0 else 0,int(col%11==0),2 if col%17==0 else 0])
 original=[1 if i%19==0 else 0 for i in range(32768)];ids=original[:];metas=[0]*32768;ops=[]
 for _ in range(40000):
  v=rng.randrange(32768);kind=rng.randrange(4)
  op=(v<<16)|(0x80000800 if kind==0 else 0x80001000 if kind==1 else rng.randrange(32) if kind==2 else 0x80000000|rng.randrange(256));ops.append(op)
  native=(op&0x8000ffff) in (0x80000800,0x80001000)
  if native:
   h,plant,carrot,cactus=flora[(v%1024)*4:(v%1024)*4+4];y=64+v//1024;nextid=None
   if (op&65535)==0x1000:
    if h<y<=h+cactus:nextid=191
   elif carrot:
    if y==h:nextid=61
    elif y==h+1:nextid=69
   elif y==h+1 and plant:nextid=plant
   if nextid is None or ((op&65535)==0x1000 and original[v]!=0):continue
   if ids[v]!=nextid:ids[v]=nextid;metas[v]=0
  elif op&0x80000000:metas[v]=op&255
  elif ids[v]!=(op&65535):ids[v]=op&65535;metas[v]=0
 raw=subprocess.check_output([str(p/'test')],input=pack([len(ops)]+ops));vals=list(struct.unpack('<%dI'%(len(raw)//4),raw));n,k=vals[:2];tasks=vals[2:2+n*3];cmd=vals[2+n*3:]
 floraOffset=131072;commands=cmd+[0]*(floraOffset-len(cmd))+flora
 before=[original[i]|original[i+1]<<16 for i in range(0,32768,2)];bo=buffer(0,before);mo=buffer(1,[0]*8192);to=buffer(2,tasks);co=buffer(3,commands);ch=buffer(4,[0]*8192)
 for name,value in [('taskCount',n),('blockBase',0),('metaBase',0),('nativeFloraOffset',floraOffset)]:u1ui(loc(prog,name.encode()),value)
 u1i=gl('glUniform1i',None,[i,i]);u1i(loc(prog,b'nativeOriginY'),64);dispatch((n+63)//64,1,1);barrier(0x2000)
 expectedBlocks=[ids[i]|ids[i+1]<<16 for i in range(0,32768,2)];expectedMeta=[sum(metas[i+k]<<(8*k) for k in range(4)) for i in range(0,32768,4)]
 actual=(u*16384)();bind(0x90D2,bo);getsub(0x90D2,0,C.sizeof(actual),actual);assert list(actual)==expectedBlocks
 metadata=(u*8192)();bind(0x90D2,mo);getsub(0x90D2,0,C.sizeof(metadata),metadata);assert list(metadata)==expectedMeta
 print('Native flora: 40000 mixed ordered writes, exact blocks/meta, ground plant predicates and immutable cactus Air')
