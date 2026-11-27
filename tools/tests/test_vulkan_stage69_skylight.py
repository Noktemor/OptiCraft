#!/usr/bin/env python3
"""Production resident skylight shader via Mesa EGL vs independent vertical scan + BFS.
Closed batch, authoritative top masks; not a live Vulkan test."""
from pathlib import Path
resident_helper=Path(__file__).with_name('test_vulkan_stage46_resident_light.py').read_text()
exec(resident_helper[resident_helper.index('helper='):resident_helper.index("\ncpp=r'''")],globals())
exec(resident_helper[resident_helper.index('dirs='):resident_helper.index('with tempfile.TemporaryDirectory() as td:')],globals())
transparent=[True]*65536
transparent[1]=transparent[65535]=False
bits=[sum(int(transparent[i+j])<<j for j in range(32)) for i in range(0,65536,32)]
coords=[(0,-1,0),(1,1,0),(0,1,0),(0,0,0),(1,0,0),(0,3,0),(0,0,1)]
links=[[coords.index(add(c,d)) if add(c,d) in coords else -1 for d in dirs] for c in coords]
n=len(coords);ids=[];old=[]
for j,c in enumerate(coords):
 a=[0]*N
 if c==(0,1,0):
  for z in range(32):
   for x in range(8,32):a[31*1024+z*32+x]=1
 if c==(1,0,0):
  for y in range(32):
   for z in range(32):a[y*1024+z*32+4]=65535
 if c==(0,3,0):a=[65535]*N
 if c==(0,0,1):a=[0,65535]*(N//2)
 ids.append(a)
 old.append([0x9b]*N if j in (0,5) else [rng.randrange(256) for _ in range(N)])
slots=[];blocks=[guard]*7;lights=[guard]*11;jobs=[]
for j,c in enumerate(coords):
 a=ids[j];s=old[j];bw=[a[i]|a[i+1]<<16 for i in range(0,N,2)];lw=packed(s)
 bu=all(w==bw[0] for w in bw);lu=all(w==lw[0] for w in lw)
 baddr=bw[0] if bu else len(blocks);laddr=lw[0] if lu else len(lights)
 if not bu:blocks.extend(bw);blocks.extend([guard]*3)
 if not lu:lights.extend(lw);lights.extend([guard]*3)
 flags=32|(64 if bu else 0)|(256 if lu else 0);nb=[k&0xffffffff for k in links[j]]
 slots.extend([baddr,0,0,1,*[(32*v)&0xffffffff for v in c],flags,*nb,0,laddr])
 jobs.extend([j,*nb,0])
for scenario in ('mixed sky','roof removed','no sky'):
 if scenario=='roof removed':
  j=coords.index((0,1,0));ids[j]=[0]*N
  blocks[slots[j*16]:slots[j*16]+B]=[0]*B
 masks=[[0]*32 for _ in coords]
 for j,c in enumerate(coords):
  if links[j][3]<0 and scenario!='no sky':
   masks[j]=[0xffffffff if c==(0,1,0) else (0 if z<8 else 0x5555aaaa) for z in range(32)]
 # Reference: independent world-Y sorted vertical scan, then global BFS.
 seeds=[[0]*N for _ in coords]
 for j in sorted(range(n),key=lambda j:coords[j][1],reverse=True):
  for z in range(32):
   for x in range(32):
    upper=links[j][3];op=bool(masks[j][z]&(1<<x)) if upper<0 else seeds[upper][z*32+x]==15
    for y in range(31,-1,-1):
     i=y*1024+z*32+x;op=op and transparent[ids[j][i]];seeds[j][i]=15 if op else 0
 bfs_words=global_bfs(ids,seeds,links,transparent)
 expected=[((w&0x0f0f0f0f)<<4)|(oldw&0x0f0f0f0f) for j,a in enumerate(bfs_words) for w,oldw in zip(a,packed(old[j]))]
 table=bits+[w for a in masks for w in a];scratch=[guard]*(2*n*W+19)
 hs=[buffer(binding,a) for binding,a in [(0,blocks),(1,slots),(2,jobs),(3,table),(4,scratch),(9,lights)]]
 u1ui(loc(prog,b'jobCount'),n);u1ui(loc(prog,b'readBank'),4);u1ui(loc(prog,b'writeBank'),1);dispatch(5,n+1,1);barrier(0x2200)
 direct=read(hs[4],len(scratch));want_direct=[w for j,a in enumerate(seeds) for w in packed([(s<<4)|(o&15) for s,o in zip(a,old[j])])]
 assert direct[n*W:2*n*W]==want_direct and direct[:n*W]==[guard]*(n*W)
 if scenario!='no sky':
  for step in range(14):
   bank=1^(step&1);u1ui(loc(prog,b'readBank'),5+bank);u1ui(loc(prog,b'writeBank'),bank^1);dispatch(129,n+1,1);barrier(0x2000)
 barrier(0x2200);assert err()==0
 out=read(hs[4],len(scratch));assert out[n*W:2*n*W]==expected
 assert out[-19:]==[guard]*19 and read(hs[0],len(blocks))==blocks and read(hs[5],len(lights))==lights
 if scenario=='mixed sky':
  j=coords.index((0,-1,0));assert seeds[j][0]==15 and seeds[j][31]==0
  assert any((w&0x0f0f0f0f)!=0 and (w&0x0f0f0f0f)!=0x0f0f0f0f for w in bfs_words[j])
 if scenario=='roof removed':assert seeds[0][31]==15
 for h in hs:delete(1,C.byref(h))
 print(scenario,':',n*N,'direct seed bytes and',n*N,'final bytes vs BFS')
print('Stage69 skylight:',3*n*N,'direct and final bytes each; low nibble preserved, disconnected chain, compact/dense, roof removal, no-sky')
