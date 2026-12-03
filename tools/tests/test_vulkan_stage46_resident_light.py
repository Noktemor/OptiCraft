#!/usr/bin/env python3
"""Resident slot ABI, cross-chunk GPU propagation vs independent global BFS.
EGL adapted GLSL and UBSan host packet; no live Vulkan dispatch or timing."""
from pathlib import Path
helper=Path(__file__).with_name('test_vulkan_stage42_light_propagation.py').read_text()
exec(helper[:helper.index("cpp=r'''")],globals())
text=(root/'assets/vulkan_shaders/worldgen_light_resident.comp').read_text()
text=text.replace('#extension GL_GOOGLE_include_directive : require','').replace('#include "voxel_address.glsl"',(root/'assets/vulkan_shaders/voxel_address.glsl').read_text())
text=re.sub(r'layout\(push_constant,std430\) uniform Params \{.*?\};','uniform uint jobCount, readBank, writeBank;',text,flags=re.S)
sh=create(0x91B9);raw=C.c_char_p(text.encode());source(sh,1,C.byref(raw),None);compile_(sh)
ok=i();getsh(sh,0x8B81,C.byref(ok))
if not ok.value:
 log=C.create_string_buffer(8192);getlog(sh,len(log),None,log);raise RuntimeError(log.value.decode())
prog=newprog();attach(prog,sh);link(prog);getpr(prog,0x8B82,C.byref(ok));assert ok.value;use(prog)
cpp=r'''
#include "rendering/vulkan/lighting/ResidentLightBatch.h"
#include "rendering/vulkan/meshing/VulkanGpuMesher.h"
#include <cassert>
#include <iostream>
using namespace OptiCraft::Vulkan;
int main(){
 uint32_t n,k,bc,lc;auto rd=[](auto& v){std::cin.read(reinterpret_cast<char*>(&v),sizeof(v));};rd(n);rd(k);rd(bc);rd(lc);
 std::vector<GpuChunkSlot> slots(n);std::vector<uint32_t> selected(k);
 for(auto& s:slots)rd(s);for(auto& s:selected)rd(s);assert(std::cin);
 auto compile=[&](ResidentLightBatch& b){return b.compile<GpuChunkSlot>(slots,selected,bc,lc,uint64_t(k)*16384);};
 ResidentLightBatch b;assert(compile(b));auto good=b.jobs;
 assert(!b.compile<GpuChunkSlot>(slots,selected,bc,lc,uint64_t(k)*16384-1)&&b.jobs.empty());
 auto bad=selected;bad.push_back(selected[0]);assert(!b.compile<GpuChunkSlot>(slots,bad,bc,lc,uint64_t(k+1)*16384)&&b.jobs.empty());
 auto old=slots[selected[0]];slots[selected[0]].origin[3]=0;assert(!compile(b));slots[selected[0]]=old;
 slots[selected[0]].source[3]=0;assert(!compile(b));slots[selected[0]]=old;
 slots[selected[0]].origin[3]&=~64;slots[selected[0]].source[0]=bc;assert(!compile(b));slots[selected[0]]=old;
 slots[selected[0]].origin[3]&=~256;slots[selected[0]].neighborB[3]=lc;assert(!compile(b));slots[selected[0]]=old;
 for(unsigned f=0;f<6;++f)if(good[0].neighbor[f]!=b.missing){
  auto& s=slots[selected[0]];auto& link=f<4?s.neighborA[f]:s.neighborB[f-4];link=-1;assert(!compile(b));s=old;break;
 }
 for(unsigned p=0;p<14;++p){auto a=b.iteration(k,p);assert(a.jobCount==k&&a.writeBank==(p&1)&&a.readBank==(p==0?2:((p-1)&1)));}
 assert(compile(b));std::cout.write(reinterpret_cast<char*>(b.jobs.data()),k*sizeof(b.jobs[0]));
 if(std::cin.peek()!=EOF){
  std::vector<uint32_t> blocks(bc),seeds(lc),result(k*8192),bits(2048);
  for(auto* v:{&blocks,&seeds,&result,&bits})for(auto& w:*v)rd(w);assert(std::cin);
  std::vector<uint8_t> emission;
  if(std::cin.peek()!=EOF){emission.resize(65536);for(auto& e:emission)rd(e);assert(std::cin);}
  auto check=[&]{return b.matches<GpuChunkSlot>(slots,blocks,seeds,result,bits,emission);};assert(check());
  for(unsigned i=0;i<16;++i){auto at=(uint64_t(i)*7919)%result.size();result[at]^=1u<<(i%32);assert(!check());result[at]^=1u<<(i%32);}
  assert(!b.matches<GpuChunkSlot>(slots,blocks,seeds,std::span(result).first(result.size()-1),bits));
 }
}
'''
# Coordinates are (x,y,z); local storage is y,z,x.
dirs=[(-1,0,0),(1,0,0),(0,-1,0),(0,1,0),(0,0,-1),(0,0,1)]
def add(a,b):return tuple(x+y for x,y in zip(a,b))
def global_bfs(ids,seeds,links,transparent):
 n=len(ids);v=[[x&15 for x in s] for s in seeds];q=deque((j,i) for j in range(n) for i in range(N) if v[j][i]>1)
 while q:
  j,i=q.popleft();lv=v[j][i]-1
  if lv<=0:continue
  for f,(d,bound,wrap) in enumerate(((-1,i&31==0,31),(1,i&31==31,-31),(-1024,i>>10==0,31744),(1024,i>>10==31,-31744),(-32,(i>>5)&31==0,992),(32,(i>>5)&31==31,-992))):
   k=links[j][f] if bound else j
   if k<0:continue
   p=i+(wrap if bound else d)
   if transparent[ids[k][p]] and v[k][p]<lv:
    v[k][p]=lv
    if lv>1:q.append((k,p))
 return [packed([(s&240)|b for s,b in zip(seeds[j],v[j])]) for j in range(n)]
with tempfile.TemporaryDirectory() as td:
 p=Path(td);(p/'batch.cpp').write_text(cpp)
 # Actual production slot struct, fake Vulkan types for header-only ABI test.
 subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(root/'tools/tests/fake_vulkan'),'-I',str(root/'src'),str(p/'batch.cpp'),'-o',str(p/'batch')],check=True)
 transparent=[True]*65536;transparent[1]=False;transparent[65535]=False
 bits=[sum(int(transparent[i+j])<<j for j in range(32)) for i in range(0,65536,32)]
 cases=[(f'face {f}',[(0,0,0),d],False) for f,d in enumerate(dirs)]+[('corner 8',[(x,y,z) for x in (0,1) for y in (0,1) for z in (0,1)],False),('uniform and disconnected',[(0,0,0),(1,0,0),(3,0,0)],True),('one closed slot',[(0,0,0)],False),('full ID domain',[(0,0,0),(1,0,0)],False)]
 total=0; generated_total=0
 for name,coords,uniform in cases:
  n=len(coords);selected=[2+3*j for j in range(n)];rng.shuffle(selected)
  slots=[[0]*16 for _ in range(max(selected)+3)];ids=[];seeds=[];blocks=[guard]*13;lights=[guard]*17;links=[]
  for j,c in enumerate(coords):
   link=[coords.index(add(c,d)) if add(c,d) in coords else -1 for d in dirs];links.append(link)
   iv=[0 if rng.random()>.15 else 1 for _ in range(N)];sv=[rng.randrange(16)<<4 for _ in range(N)]
   for f,k in enumerate(link):
    if k<0:continue
    x,y,z=15,15,15
    if f//2==0:x=31 if f&1 else 0
    if f//2==1:y=31 if f&1 else 0
    if f//2==2:z=31 if f&1 else 0
    v=y*1024+z*32+x;iv[v]=0
    if j==0 or (uniform and j==1):iv[v]=65535;sv[v]|=14
   # Force an edge/corner light path and an opaque source for diagonal crossing.
   if name=='corner 8':
    for x in (range(27,32) if c[0]==0 else range(5)):
     for y in (range(27,32) if c[1]==0 else range(5)):
      for z in (range(27,32) if c[2]==0 else range(5)):iv[y*1024+z*32+x]=0
   if name=='corner 8' and j==0:
    v=sum((31 if a==0 else 0)*stride for a,stride in zip(c,(1,1024,32)));iv[v]=65535;sv[v]|=15
   if name=='full ID domain':iv=list(range(j*N,(j+1)*N));sv=[rng.randrange(16)<<4 for _ in range(N)]
   if uniform and j==0:iv=[0]*N;sv=[0xa0]*N
   if uniform and j==2:iv=[65535]*N;sv=[0x37]*N
   ids.append(iv);seeds.append(sv)
   bu=uniform and j in (0,2);lu=bu
   baddr=iv[0]*65537 if bu else len(blocks)
   laddr=sv[0]*0x01010101 if lu else len(lights)
   if not bu:blocks.extend(iv[i]|iv[i+1]<<16 for i in range(0,N,2));blocks.extend([guard]*5)
   if not lu:lights.extend(packed(sv));lights.extend([guard]*7)
   nb=[selected[k] if k>=0 else 0xffffffff for k in link]
   slots[selected[j]]=[baddr,0,0,1,*[(v*32-64)&0xffffffff for v in c],32|(64 if bu else 0)|(256 if lu else 0),*nb,0,laddr]
  # Add unselected neighbour link to a real slot outside closed set.
  if n==1:slots[selected[0]][8]=0
  raw=pack([len(slots),n,len(blocks),len(lights)]+[v for s in slots for v in s]+selected)
  jobraw=subprocess.check_output([str(p/'batch')],input=raw);jobs=list(__import__('struct').unpack('<%dI'%(n*8),jobraw))
  for j in range(n):assert jobs[j*8:j*8+7]==[selected[j],*[k if k>=0 else 0xffffffff for k in links[j]]]
  expected=global_bfs(ids,seeds,links,transparent)
  if name.startswith('face'):
   assert any(w&0x0f0f0f0f for w in expected[1]), 'must actually cross the seam'
  if name=='corner 8':
   assert any(w&0x0f0f0f0f for w in expected[-1]), 'must reach diagonally adjacent chunk'
  if uniform:assert any(w&0x0f0f0f0f for w in expected[0]), 'must reach uniform air page'
  scratch=[guard]*(2*n*W+19)
  hs=[buffer(binding,a) for binding,a in [(0,blocks),(1,[v for s in slots for v in s]),(2,jobs),(3,bits),(4,scratch),(9,lights)]]
  u1ui(loc(prog,b'jobCount'),n)
  for step in range(14):
   u1ui(loc(prog,b'readBank'),2 if step==0 else (step-1)&1);u1ui(loc(prog,b'writeBank'),step&1)
   dispatch(129,n+1,1);barrier(0x2000)
  barrier(0x2000|0x0200);assert err()==0
  out=read(hs[4],len(scratch));assert out[n*W:2*n*W]==[v for a in expected for v in a],name
  assert subprocess.check_output([str(p/'batch')],input=raw+pack(blocks+lights+out[n*W:2*n*W]+bits))==jobraw
  assert out[-19:]==[guard]*19 and read(hs[0],len(blocks))==blocks and read(hs[5],len(lights))==lights
  for h in hs:delete(1,C.byref(h))
  # Rebuild from actual block IDs, NOT stale light. Use varying table maxima,
  # including no emitters (deleted source), odd/even passes, and 8-bit clamp.
  for level in (0,1,2,7,14,255,-1):
   emission=bytearray(65536);emission[65535]=14 if level==-1 else level
   if name=='full ID domain' and level==255:emission=bytearray((id*19+id//256)%256 for id in range(65536))
   generatedIds=ids if level!=-1 else [[0 if id==65535 else id for id in a] for a in ids]
   generatedBlocks=blocks.copy()
   # Fill stale low nibbles including uniform light words; preserve sky.
   stale=[[((s&240)|15) for s in a] for a in seeds]
   staleWords=lights.copy();staleSlots=[a.copy() for a in slots]
   for j in range(n):
    slot=staleSlots[selected[j]]
    if level==-1:
     if slot[7]&64:slot[0]=generatedIds[j][0]*65537
     else:generatedBlocks[slot[0]:slot[0]+N//2]=[generatedIds[j][i]|generatedIds[j][i+1]<<16 for i in range(0,N,2)]
    if slot[7]&256:slot[15]=(slot[15]&0xf0f0f0f0)|0x0f0f0f0f
    else:staleWords[slot[15]:slot[15]+W]=packed(stale[j])
   fresh=[[(s&240)|min(emission[id],14) for s,id in zip(stale[j],generatedIds[j])] for j in range(n)]
   expectedFresh=global_bfs(generatedIds,fresh,links,transparent)
   table=bits+[sum(min(emission[i+k],14)<<(4*k) for k in range(8)) for i in range(0,65536,8)]
   hs=[buffer(binding,a) for binding,a in [(0,generatedBlocks),(1,[v for s in staleSlots for v in s]),(2,jobs),(3,table),(4,scratch),(9,staleWords)]]
   passes=max(0,min(max(emission),14)-1);bank=1^(passes&1)
   u1ui(loc(prog,b'readBank'),3);u1ui(loc(prog,b'writeBank'),bank);dispatch(129,n+1,1);barrier(0x2000)
   for step in range(passes):
    u1ui(loc(prog,b'readBank'),bank);u1ui(loc(prog,b'writeBank'),bank^1);dispatch(129,n+1,1);barrier(0x2000);bank^=1
   assert bank==1
   barrier(0x2000|0x0200);assert err()==0
   out=read(hs[4],len(scratch));assert out[n*W:2*n*W]==[v for a in expectedFresh for v in a],(name,level)
   rawStale=pack([len(slots),n,len(blocks),len(staleWords)]+[v for s in staleSlots for v in s]+selected)
   assert subprocess.check_output([str(p/'batch')],input=rawStale+pack(generatedBlocks+staleWords+out[n*W:2*n*W]+bits)+emission)==jobraw
   assert out[-19:]==[guard]*19 and read(hs[0],len(generatedBlocks))==generatedBlocks and read(hs[5],len(staleWords))==staleWords
   if level in (0,-1):assert not any(w&0x0f0f0f0f for w in out[n*W:2*n*W])
   for h in hs:delete(1,C.byref(h))
   generated_total+=n*N
  total+=n*N;print(name,n*N,'bytes PASS',flush=True)
 print('Stage46:',total,'byte comparisons PASS')
 print('Stage48:',generated_total,'regenerated light byte comparisons PASS')
