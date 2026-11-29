#!/usr/bin/env python3
"""Actual production anchor rules and Tree_Pack vs compute selection/compaction.
Mesa/EGL, not Vulkan runtime. Candidate gates are supplied by the caller."""
import ctypes as C
import struct, subprocess, tempfile
from pathlib import Path
import test_vulkan_stage90_93_climate as gl
ROOT=gl.ROOT
world=(ROOT/'src/world/generation/World_Generator.cpp').read_text()
header=(ROOT/'src/world/generation/World_Generator.h').read_text()
cpp=r'''
#include "world/generation/Gpu_Tree_Selection.h"
#include "world/generation/Gpu_Tree_Overlay_Data.h"
#include <cassert>
#include <cmath>
#include <fstream>
#include <iostream>
#include <random>
#include <set>
using namespace Gpu_Tree_Selection;
/*BIOMES*/
/*HASH*/
/*ANCHORS*/
uint32_t expected(Candidate c,uint32_t m_seed){
 if(!c.eligible)return no_tree;
 auto biome=Biome_Id(c.biome);int world_x=c.x,world_z=c.z;
 bool has_trees=false;Tree_Type tree_type=Tree_Type::Oak;int anchor_radius=1,tree_density=100;
 /*RULES*/
 if(!c.gentle)has_trees=false;
 if(has_trees&&(tree_type==Tree_Type::Slimewood?is_sparse_tree_anchor(world_x,world_z,m_seed):is_tree_anchor(world_x,world_z,m_seed,anchor_radius)&&passes_tree_density(world_x,world_z,m_seed,tree_density)))
  return uint32_t(tree_type)*36+Tree_Pack::variant_at(tree_type,world_x,world_z,m_seed);
 if(biome==Biome_Id::Desert&&c.palm_roll)return 36+Tree_Pack::variant_at(Tree_Type::Palm,world_x,world_z,m_seed);
 return no_tree;
}
int main(int argc,char**argv){
 Catalog cat;auto& trees=Tree_Pack::instance();auto& structures=Structure_Pack::instance();assert(cat.build(trees,structures)&&cat.ready());assert(cat.descriptors().size()==581);
 assert(trees.template_at(Tree_Type(-1),0).empty()&&trees.template_at(Tree_Type::Oak,36).empty());
 for(int s=0;s<16;++s)for(int v=0;v<36;++v){auto d=cat.descriptors()[s*36+v];auto tree=trees.template_at(Tree_Type(s),v);assert(d.end-d.begin==tree.size());std::vector<Record> ref;for(auto b:tree)ref.push_back({b.x,b.y,b.z,static_cast<Block_ID>(b.type)});std::stable_sort(ref.begin(),ref.end(),[](auto a,auto b){return key(a)<key(b);});for(size_t j=0;j<ref.size();++j){auto a=cat.records()[d.begin+j],b=ref[j];assert(key(a)==key(b)&&a.value==b.value);}}
 int scene=std::stoi(argv[1]);int cx=scene%2?-131:123,cz=scene%3?-17:201,cy=2;
 if(scene==18){cx=67108855;cz=-67108855;}
 uint32_t seed=0xface1234u+scene*7919u;
 if(scene==12){cx=-1;cz=-1; // deliberately exercise a real sparse anchor inside the target chunk
  bool found=false;
  for(int tries=0;!found&&tries<1000;++tries,++seed){for(int z=0;z<32&&!found;++z)for(int x=0;x<32;++x)if((x+z)%7!=0&&(x-z)%11!=0&&is_sparse_tree_anchor(cx*32+x,cz*32+z,seed)){found=true;break;}}
  assert(found);--seed;
 }
 std::vector<Candidate> candidates;std::vector<uint32_t> handles;std::vector<Instance> instances;Result res{};
 constexpr uint32_t biomes[]={4,5,28,27,26,23,6,33,7,24,25,8,17,9,3,0,8,9,4,9};
 for(int z=-16;z<48;++z)for(int x=-16;x<48;++x){
  if(scene==19&&x>=-5)continue;
  uint32_t eligible=(scene==17||scene==19)?1u:uint32_t((x+z)%7!=0),gentle=uint32_t((x-z)%11!=0),palm=uint32_t((x+z)%13==0);
  if(scene==17)palm=1; // force overflow
  if(scene==19)palm=0; // empty
  Candidate c{cx*32+x,64+(x+z)%8,cz*32+z,biomes[scene],eligible,gentle,palm,0};candidates.push_back(c);
  auto h=expected(c,seed);if(eligible&&gentle&&Gpu_Tree_Overlay::species_rule(c.biome).species!=Gpu_Tree_Overlay::no_tree){
   auto s=Gpu_Tree_Overlay::fallback_species(c.x,c.z,seed,c.biome);
   auto actual=s==Gpu_Tree_Overlay::no_tree?s:s*36+Gpu_Tree_Overlay::fallback_variant(c.x,c.z,s,seed);assert(actual==h);}
  handles.push_back(h);if(h==no_tree)continue;
  auto a=cat.descriptors()[h];a.x=x;a.y=c.y-cy*32;a.z=z;
  if(a.x+a.max_x<0||a.y+a.max_y<0||a.z+a.max_z<0||a.x+a.min_x>31||a.y+a.min_y>31||a.z+a.min_z>31)continue;
  if(instances.size()==128){res.overflow=1;continue;}instances.push_back(a);
 }
 res.count=res.overflow?0:uint32_t(instances.size());if(res.overflow)instances.clear();
 Gpu_Tree_Selection::SelectPush p{};CompactPush cp{};assert(prepare(candidates,seed,cx,cy,cz,p,cp));
 auto bad=candidates;bad[0].eligible=2;assert(!prepare(bad,seed,cx,cy,cz,p,cp));assert(!prepare(candidates,seed,INT32_MAX,cy,cz,p,cp));
 std::ofstream f(argv[2],std::ios::binary);auto wr=[&](auto s){f.write(reinterpret_cast<const char*>(s.data()),s.size()*sizeof(s[0]));};
 std::array<uint32_t,8> hdr{p.count,p.seed,uint32_t(cp.origin_x),uint32_t(cp.origin_y),uint32_t(cp.origin_z),res.count,res.overflow,uint32_t(cat.records().size())};wr(hdr);wr(candidates);wr(handles);wr(cat.descriptors());wr(instances);if(scene==0||scene==12||scene==13||scene==17)wr(cat.records());
}
'''
biome=header[header.index('enum class Biome_Id'):header.index('const char* biome_name')]
hashcode=world[world.index('    uint64_t hash_position('):world.index('    uint64_t hash_position3(')]
anchors=world[world.index('    constexpr int kTreeAnchorSalt'):world.index('    // Один воспроизводимый якорь')]
start=world.index('    switch (biome) {',world.index('int tree_density = 100;'))
end=world.index('    // Дерево не растёт',start)
cpp=cpp.replace('/*BIOMES*/',biome).replace('/*HASH*/',hashcode).replace('/*ANCHORS*/',anchors).replace('/*RULES*/',world[start:end])
select=gl.program('worldgen_tree_select.comp',b'uniform uint count,seed;')
overlay=gl.program('worldgen_template_overlay.comp',b'uniform uint instanceCount,firstY,lastY;')
compact=gl.program('worldgen_tree_compact.comp',b'uniform uint count; uniform int origin_x,origin_y,origin_z;')
# Compile the actual live shader, using its std430 push-constant spelling.
import re
code=(ROOT/'assets/vulkan_shaders/worldgen_overlay.comp').read_bytes()
code=re.sub(rb'layout\(push_constant,std430\) uniform Params \{.*?\};',b'uniform uint taskCount,blockBase,metaBase,nativeFloraOffset;uniform int nativeOriginY,nativeOriginX,nativeOriginZ;uniform uint nativeVillageOffset;',code,flags=re.S)
sh=gl.create(0x91B9);src=C.c_char_p(code);gl.source(sh,1,C.byref(src),None);gl.compile_(sh)
ok=gl.i();gl.getsh(sh,0x8B81,C.byref(ok))
if not ok.value:
 log=C.create_string_buffer(8192);gl.getlog(sh,len(log),None,log);raise RuntimeError(log.value.decode())
live=gl.newprog();gl.attach(live,sh);gl.link(live);gl.getpr(live,0x8B82,C.byref(ok));assert ok.value
# Keep the two production implementations in lockstep.
a=(ROOT/'assets/vulkan_shaders/worldgen_tree_select.comp').read_text();b=code.decode()
assert a[a.index('uvec2 mul64'):a.index('void main()')].strip() in b

u1ui=gl.gl('glUniform1ui',None,[gl.i,gl.u]);delete=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])
def read(b,n):
 a=C.create_string_buffer(n);gl.bind(0x90D2,b);gl.getsub(0x90D2,0,n,a);assert gl.err()==0;return a.raw
with tempfile.TemporaryDirectory() as td:
 d=Path(td);(d/'test.cpp').write_text(cpp);(d/'glm').mkdir();(d/'glm/glm.hpp').write_text('#pragma once\nnamespace glm {struct vec4 { float x,y,z,w; constexpr vec4(float v=0):x(v),y(v),z(v),w(v){} };}\n')
 subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I'+str(ROOT/'src'),'-I'+str(d),str(d/'test.cpp'),str(ROOT/'src/world/generation/Tree_Pack.cpp'),str(ROOT/'src/world/generation/Structure_Pack.cpp'),'-o',str(d/'test')],check=True)
 total=trees=instances=overflows=live_matches=live_fallbacks=native_accepted=native_rejected=0;guard=b'\x5a'*32
 for scene in range(20):
  subprocess.run([str(d/'test'),str(scene),str(d/'out')],cwd=ROOT,check=True)
  data=(d/'out').read_bytes();n,seed,x,y,z,ninst,overflow,nrecords=struct.unpack_from('<IIiiiIII',data);off=32
  candidates=data[off:off+n*32];off+=n*32;expected=data[off:off+n*4];off+=n*4;catalog=data[off:off+581*64];off+=581*64;expected_inst=data[off:off+ninst*64];records=data[off+ninst*64:];assert len(records)==(nrecords*16 if scene in (0,12,13,17) else 0)
  initial=[candidates,bytes(n*4),catalog,bytes(128*64),bytes(8)]
  bs=[gl.buffer(i,b+guard) for i,b in enumerate(initial)];gl.use(select)
  for name,v in [('count',n),('seed',seed)]:u1ui(gl.loc(select,name.encode()),v)
  gl.dispatch((n+63)//64+1,1,1);gl.barrier(0x2000|0x0200)
  actual=read(bs[1],n*4+32);assert actual==expected+guard,scene
  # Live input is only for candidates whose CPU eligibility/terrain gates passed.
  # Exercise all rule types, positive and negative decisions, and wrong CPU
  # handles. Selection writes no unrelated instance or guard word.
  pairs=[(c,h[0]) for c,h in zip(struct.iter_unpack('<iii5I',candidates),struct.iter_unpack('<I',expected)) if c[4]==1 and c[5]==1 and (c[3]!=9 or c[6]==1)]
  positives=[(c,h) for c,h in pairs if h!=0xffffffff][:64]
  negatives=[(c,h) for c,h in pairs if h==0xffffffff][:64]
  cases=positives+negatives
  if cases:
   offset=142337+1024*4;start=142337;words=[0xdeadbeef]*(offset+len(cases)*6)
   oracle=words.copy()
   for j,(c,h) in enumerate(cases):
    ref=h if h!=0xffffffff and j%2==0 else (h+1)%576
    words[start+j*4:start+j*4+4]=[0,0,0,ref]
    oracle[start+j*4:start+j*4+4]=[0,0,0,ref]
    row=[j,c[0]&0xffffffff,c[2]&0xffffffff,seed,c[3],0xffffffff]
    words[offset+j*6:offset+j*6+6]=row
    oracle[offset+j*6:offset+j*6+6]=row[:5]+[(h&65535)|(0x80000000 if ref==h else 0)]
    live_matches+=ref==h;live_fallbacks+=ref!=h
   p=lambda v:struct.pack('<%dI'%len(v),*v)
   livebuf=gl.buffer(3,p(words)+guard);gl.use(live)
   for name,val in [('taskCount',0x80000002),('blockBase',offset),('metaBase',len(cases))]:u1ui(gl.loc(live,name.encode()),val)
   gl.dispatch((len(cases)+63)//64+1,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
   assert read(livebuf,len(words)*4+32)==p(oracle)+guard,scene
   delete(1,C.byref(livebuf));gl.bbase(0x90D2,3,bs[3])
   # Independent candidates: rejected handles must become a no-op sentinel.
   rules={4:0,5:3,28:15,27:7,26:14,23:8,6:4,33:4,7:5,24:10,25:9,8:2,17:6}
   if cases[0][0][3] in rules:
    for j,(c,h) in enumerate(cases):
     words[start+j*4+3]=rules[c[3]]*36;oracle[start+j*4+3]=h
     words[offset+j*6+4]=oracle[offset+j*6+4]=0x80000100|c[3]
     oracle[offset+j*6+5]=0x40000000|(h&65535)
     native_accepted+=h!=0xffffffff;native_rejected+=h==0xffffffff
    livebuf=gl.buffer(3,p(words)+guard);gl.use(live)
    gl.dispatch((len(cases)+63)//64+1,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
    assert read(livebuf,len(words)*4+32)==p(oracle)+guard,scene
    delete(1,C.byref(livebuf));gl.bbase(0x90D2,3,bs[3])
  gl.use(compact);u1ui(gl.loc(compact,b'count'),n)
  for name,v in [('origin_x',x),('origin_y',y),('origin_z',z)]:gl.u1i(gl.loc(compact,name.encode()),v)
  gl.dispatch(2,1,1);gl.barrier(0x2000|0x0200)
  assert read(bs[4],40)==struct.pack('<II',ninst,overflow)+guard,scene
  out=read(bs[3],128*64+32);assert out[:ninst*64]==expected_inst and out[-32:]==guard,scene
  if ninst<128:assert out[ninst*64:(ninst+1)*64]==bytes(64),scene
  if records:
   # Bind GPU-produced instance list directly. CPU oracle replays all selected
   # templates in order over immutable base with preexisting metadata.
   ids=[5 if i%7==0 else 0 for i in range(32768)];orig=ids.copy();meta=[(i*17)%256 for i in range(32768)];oldmeta=meta.copy();changes=[0]*8192
   for inst in struct.iter_unpack('<iiiI4I4i4i',expected_inst):
    ix,iy,iz,rot,begin,end,pred=inst[:7];assert rot==0 and pred==1
    for rx,ry,rz,val in struct.iter_unpack('<iiiI',records[begin*16:end*16]):
     wx,wy,wz=rx+ix,ry+iy,rz+iz
     if not(0<=wx<32 and 0<=wy<32 and 0<=wz<32):continue
     v=wy*1024+wz*32+wx
     if orig[v]!=0:continue
     if ids[v]!=val:ids[v]=val;meta[v]=0;changes[v//4]+=1
   packids=lambda a:struct.pack('<32768H',*a)
   content=[packids(orig),packids(orig),bytes(oldmeta),records,bytes(128*64),bytes(32768)]
   obs={j:gl.buffer(j,b+guard) for j,b in enumerate(content) if j!=4}
   gl.bbase(0x90D2,4,bs[3]);gl.use(overlay)
   for name,v in [('instanceCount',128),('firstY',0),('lastY',32)]:u1ui(gl.loc(overlay,name.encode()),v)
   gl.dispatch(128,1,1);gl.barrier(0x2000|0x0200)
   for j,b in [(0,content[0]),(1,packids(ids)),(2,bytes(meta)),(3,records),(5,struct.pack('<8192I',*changes))]:assert read(obs[j],len(b)+32)==b+guard,(scene,j)
   for b in obs.values():delete(1,C.byref(b))
   gl.bbase(0x90D2,0,bs[0]);gl.bbase(0x90D2,2,bs[2])
  for i in [0,2]:assert read(bs[i],len(initial[i])+32)==initial[i]+guard
  for b in bs:delete(1,C.byref(b))
  total+=n;trees+=sum(h!=0xffffffff for h, in struct.iter_unpack('<I',expected));instances+=ninst;overflows+=overflow
  print(f'scene {scene}: {n} candidates, {ninst} instances, overflow {overflow}',flush=True)
 assert overflows and instances and trees and live_matches and live_fallbacks
 assert native_accepted and native_rejected
 print(f'Stage149 native selection: {native_accepted} accepted, {native_rejected} rejected; CPU fallback matches original rules')
 print(f'Stage136 live selection: {live_matches} matching handles, {live_fallbacks} deliberate mismatches retained; guard and unrelated instance words PASS')
 print(f'{total} decisions, {trees} selected trees, {instances} ordered instances, {overflows} overflow fallbacks; 581 catalog entries, {nrecords} records; guards/UBSan PASS')
