#!/usr/bin/env python3
"""Production tree/structure packs and ordered overlay oracle vs template GLSL.
Mesa/EGL adaptation only; no native Vulkan submission or performance claim."""
import ctypes as C
import struct, subprocess, tempfile
from pathlib import Path
import test_vulkan_stage90_93_climate as gl
ROOT=gl.ROOT
cpp=r'''
#include "world/generation/Gpu_Village_Overlay.h"
#include "world/generation/Structure_Placement.h"
#include "world/generation/Generation_Overlay.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <random>
#include <set>
using namespace Gpu_Template_Overlay;
enum class Terrain_Mode { Noise, Flat };
struct Dimension {bool villages=true,ground=true;Terrain_Mode terrain=Terrain_Mode::Noise;};
struct Plans {
 std::shared_ptr<const Village_Plan> a,b;
 std::shared_ptr<const Village_Plan> village_plan_in_cell(int x,int z) const {
  if(z!=0)return {};return x==-2?a:(x==-1?b:nullptr);
 }
};
constexpr int kSeaLevel=63;
int floordiv_int(int a,int b){return a/b-(a%b<0);}
struct World_Generator {
 Dimension dimension;const Dimension* m_dimension=&dimension;const Plans* m_structures=nullptr;
 void place_villages_in_chunk(Generation_Overlay&)const;
 bool export_gpu_village_overlay(int,int,int,Packet&)const;
};
/*PRODUCTION_EXPORT*/
int main(int argc,char**argv){
 const auto& trees=Tree_Pack::instance();const auto& structures=Structure_Pack::instance();
 assert(trees.valid()&&trees.template_count()==576&&structures.ready());
 for(int species=0;species<16;++species){
  std::set<int> variants;
  for(int z=-6;z<0;++z)for(int x=-6;x<0;++x){
   auto t=Tree_Type(species);int v=Tree_Pack::variant_at(t,x*16,z*16,123);variants.insert(v);
   auto view=trees.selected_template(t,x*16,z*16,123);assert(!view.empty());size_t i=0;
   assert(trees.place(t,x*16,15,z*16,[&](int wx,int wy,int wz,Block_Types b){auto r=view[i++];assert(wx==x*16+r.x&&wy==15+r.y&&wz==z*16+r.z&&b==r.type);},123));assert(i==view.size());
  }assert(variants.size()==36);
 }
 assert(trees.selected_template(Tree_Type(99),0,0,0).empty());
 int scene=std::stoi(argv[1]);int cx=-7,cz=5,cy=scene==3?Config::world_max_chunk_y:2;
 int x0=cx*32,y0=cy*32,z0=cz*32;
 Packet p;Push push{};std::mt19937 rng(913+scene);
 std::vector<uint32_t> base(block_words),blocks(block_words),meta(meta_words),ops;
 for(auto& w:base){auto pick=[&](){return rng()%4==0?5u:(rng()%3==0?7u:0u);};w=pick()|(pick()<<16);}
 assert(valid_base(base));auto invalid=base;invalid[0]=65535;assert(!valid_base(invalid));
 blocks=base;for(auto& w:meta)w=rng();
 // Earlier ordinary decorations may differ from the immutable base.
 for(size_t i=0;i<blocks.size();i+=11)blocks[i]=0x00050005u;
 auto original=blocks,original_meta=meta;
 auto emit=[&](int wx,int wy,int wz,Block_Types id,uint8_t m,bool rotate,unsigned rot,Predicate pred){
  int x=wx-x0,y=wy-y0,z=wz-z0;
  if(x<0||x>=32||y<0||y>=32||z<0||z>=32||wy<Config::world_min_y||wy>Config::world_max_y)return;
  uint32_t v=y*1024+z*32+x,b=(base[v/2]>>((v&1)*16))&65535;
  if((pred==Predicate::Air&&b!=0)||(pred==Predicate::Water&&b!=7))return;
  ops.push_back((v<<16)|static_cast<Block_ID>(id));
  if(id!=Block_Types::Air&&(m||rotate)){if(rotate)m=(m&~3u)|((m+rot)&3u);ops.push_back(0x80000000u|(v<<16)|m);}
 };
 // Multiple real trees, including an overlapping instance using the same range.
 if(scene<4)for(int i=0;i<4;++i){
  auto t=Tree_Type((scene*4+i)%16);int wx=x0+3+i*8,wz=z0+7+i*4,wy=y0+scene;
  auto selected=trees.selected_template(t,wx,wz,123);uint32_t h;assert(p.add_tree(selected,h));
  for(int j=0;j<2;++j){auto pred=j?Predicate::Water:Predicate::Air;int off=j*2;
   assert(p.add_world_instance(h,wx+off,wy,wz,cx,cy,cz,0,pred));
   // Same template is deliberately reused at a different origin; do not
   // reselect a variant here (the plan has already selected its template).
   for(auto b:selected)emit(wx+off+b.x,wy+b.y,wz+b.z,b.type,0,false,0,pred);
  }
 }
 if(scene<4)for(int k=0;k<5;++k){
  const auto* t=structures.get(Structure_Template_Id(k));assert(t);uint32_t h;assert(p.add_structure(*t,h));
  for(unsigned rot=0;rot<4;++rot){
   Structure_Instance in;in.entrance_world_x=x0+8+int(rot)*5;in.entrance_world_z=z0+12-int(rot)*4;in.base_world_y=y0+2;in.rotation=rot;
   assert(p.add_world_instance(h,in.entrance_world_x,in.base_world_y,in.entrance_world_z,cx,cy,cz,rot,Predicate::Always));
   for(auto b:t->voxels){int x,y,z;Structure_Pack::world_position(*t,in,b,x,y,z);emit(x,y,z,b.type,b.meta,b.flags&1,rot,Predicate::Always);}
  }
 }
 if(scene<4){
  // Duplicate writes, explicit zero rotated meta, unchanged ID preserving
  // metadata, Air clearing and negative/off-chunk positions.
  Structure_Template t;t.entrance_x=1;t.entrance_z=1;
  t.voxels={{1,0,1,Block_Types::Stone,9,0},{1,0,1,Block_Types::Stone,0,1},
   {1,0,1,Block_Types::Stone,0,0},{1,0,1,Block_Types::Air,4,1},
   {1,0,1,Block_Types::Stone,4,1},{2,0,1,Block_Types::Stone,0,1},
   {0,0,1,Block_Types::Stone,0,0}};
  uint32_t h;assert(p.add_structure(t,h));
  for(unsigned rot=0;rot<4;++rot){Structure_Instance in;in.entrance_world_x=x0+int(rot);in.entrance_world_z=z0;in.base_world_y=y0;in.rotation=rot;
   assert(p.add_world_instance(h,in.entrance_world_x,in.base_world_y,in.entrance_world_z,cx,cy,cz,rot,Predicate::Always));
   for(auto b:t.voxels){int x,y,z;Structure_Pack::world_position(t,in,b,x,y,z);emit(x,y,z,b.type,b.meta,b.flags&1,rot,Predicate::Always);}}
  auto n=p.records().size();auto m=p.instances().size();Record bad{0,0,0,65535};uint32_t badh=999;
  assert(!p.add_template(std::span(&bad,1),badh)&&badh==999&&p.records().size()==n);
  assert(!p.add_instance(h,INT64_MAX,0,0,0,Predicate::Always));assert(!p.add_instance(h,0,0,0,4,Predicate::Always));
  assert(!p.add_instance(h,0,0,0,0,Predicate(3)));assert(!p.add_instance(99999,0,0,0,0,Predicate::Always));assert(p.instances().size()==m);
 }
 if(scene==5){
  auto a=make_village_plan(123,Village_Site{x0+15,z0+15,80},[](int x,int z){return 70+((x+z)&1);});
  auto b=make_village_plan(71,Village_Site{x0+25,z0+8,65},[](int,int){return 72;});
  auto custom=std::make_shared<Structure_Template>();custom->width=2;custom->height=2;custom->depth=2;custom->voxels={{0,0,0,Block_Types::Stone,0,1},{0,0,0,Block_Types::Air,0,0},{0,0,0,Block_Types::Stone,7,1}};
  b.buildings.push_back({Structure_Template_Id::Well,x0+8,70,z0+8,3,custom});
  Plans plans{std::make_shared<Village_Plan>(a),std::make_shared<Village_Plan>(b)};
  World_Generator gen;gen.m_structures=&plans;assert(gen.export_gpu_village_overlay(cx,cy,cz,p));
  Generation_Overlay original_overlay(cx,cy,cz,ops);gen.place_villages_in_chunk(original_overlay);assert(!ops.empty());
  auto before=p.instances().size();assert(!gen.export_gpu_village_overlay(cx,INT32_MAX,cz,p)&&p.instances().size()==before);
  assert(!gen.export_gpu_village_overlay(INT32_MAX,cy,cz,p)&&p.instances().size()==before);
  gen.m_structures=nullptr;assert(!gen.export_gpu_village_overlay(cx,cy,cz,p)&&p.instances().size()==before);
  Packet empty;gen.dimension.villages=false;assert(gen.export_gpu_village_overlay(cx,cy,cz,empty)&&empty.instances().empty());
 }
 assert(prepare_dispatch(p,cy,push));if(scene==3)assert(push.lastY==1);
 Push badpush{999,999,999};assert(!prepare_dispatch(p,INT32_MAX,badpush)&&badpush.instanceCount==999);
 Generation_Overlay_Packet ordered;assert(ordered.compile(ops));std::vector<uint32_t> changes(meta_words);
 for(auto t:ordered.tasks)changes[t.group]=ordered.apply(std::span<const uint32_t>(ordered.commands).subspan(t.begin,t.end-t.begin),blocks[t.group*2],blocks[t.group*2+1],meta[t.group]);
 std::ofstream o(argv[2],std::ios::binary);auto write=[&](const auto& v){o.write(reinterpret_cast<const char*>(v.data()),v.size()*sizeof(v[0]));};
 std::array<uint32_t,5> header{uint32_t(p.records().size()),push.instanceCount,push.firstY,push.lastY,uint32_t(ops.size())};write(header);write(p.records());write(p.instances());write(base);write(original);write(original_meta);write(blocks);write(meta);write(changes);
}
'''
world=(ROOT/'src/world/generation/World_Generator.cpp').read_text()
start=world.index('void World_Generator::place_villages_in_chunk(')
end=world.index('// ---------------------------------------------------------------------------',start)
cpp=cpp.replace('/*PRODUCTION_EXPORT*/',world[start:end])
program=gl.program('worldgen_template_overlay.comp',b'uniform uint instanceCount,firstY,lastY;')
u1ui=gl.gl('glUniform1ui',None,[gl.i,gl.u]);delete=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])
def read(b,n):
 a=C.create_string_buffer(n);gl.bind(0x90D2,b);gl.getsub(0x90D2,0,n,a);assert gl.err()==0;return a.raw
with tempfile.TemporaryDirectory() as td:
 d=Path(td);(d/'test.cpp').write_text(cpp);(d/'glm').mkdir();(d/'glm/glm.hpp').write_text('#pragma once\nnamespace glm {struct vec4 { float x,y,z,w; constexpr vec4(float v=0):x(v),y(v),z(v),w(v){} };}\n')
 subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I'+str(ROOT/'src'),'-I'+str(d),str(d/'test.cpp'),str(ROOT/'src/world/generation/Tree_Pack.cpp'),str(ROOT/'src/world/generation/Structure_Pack.cpp'),str(ROOT/'src/world/generation/Village_Layout.cpp'),'-o',str(d/'test')],check=True)
 total=0;guard=b'\x5a'*32
 for scene in range(6):
  subprocess.run([str(d/'test'),str(scene),str(d/'out')],cwd=ROOT,check=True)
  data=(d/'out').read_bytes();nr,ni,lo,hi,ops=struct.unpack_from('<5I',data);off=20
  def take(n):
   global off
   a=data[off:off+n];off+=n;assert len(a)==n;return a
  records=take(nr*16);instances=take(ni*64);base=take(65536);original=take(65536);meta=take(32768);expected=take(65536);expected_meta=take(32768);changes=take(32768);assert off==len(data)
  content=[base,original,meta,records or bytes(16),instances or bytes(64),bytes(32768)]
  bs=[gl.buffer(i,b+guard) for i,b in enumerate(content)];gl.use(program)
  for name,v in [('instanceCount',ni),('firstY',lo),('lastY',hi)]:u1ui(gl.loc(program,name.encode()),v)
  gl.dispatch(129,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
  for i,b in enumerate([base,expected,expected_meta,content[3],content[4],changes]):assert read(bs[i],len(b)+32)==b+guard,(scene,i)
  for b in bs:delete(1,C.byref(b))
  total+=ops;print(f'scene {scene}: {nr} records, {ni} instances, {ops} ordered operations',flush=True)
 print(f'{6*32768} voxel IDs/meta and {6*8192} change counters exact; {total} ordered operations; 576 tree variants; guards/UBSan PASS')
