#!/usr/bin/env python3
"""Compact regional hydrology upload vs production River_Network, Mesa/EGL."""
import ctypes as C
import struct, subprocess, tempfile
from pathlib import Path
import test_vulkan_stage90_93_climate as gl
ROOT=gl.ROOT
cpp=r'''
#include "world/generation/River_Network.h"
#include "world/generation/Gpu_Worldgen_Data.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <algorithm>
#include <atomic>
#include <future>
int main(int argc,char**argv){
 using D=Gpu_River_Dispatch;
 int mode=std::stoi(argv[1]),rx=std::stoi(argv[2]),rz=std::stoi(argv[3]),sea=std::stoi(argv[4]);
 std::atomic<int> calls{0};
 River_Network n(42,[&](int x,int z){
   ++calls;x-=rx*256+128;z-=rz*256+128;
   if(mode==0)return 65+x/8+std::abs(z)/12+(x>0?20:0);
   if(mode==1)return 58+std::min(70,(x*x+z*z)/1400)+(x>230?45:0);
   if(mode==2)return -25+x/9+std::abs(z)/9+((x/24+z/20)%5)*3;
   return -120+std::min(70,(x*x+z*z)/1400)+(x>230?45:0);
 },sea);
 assert(!n.try_gpu_compact_region(rx,rz));assert(!n.gpu_compact_region(INT32_MAX,rz));
 if(mode==0)n.prewarm_region_at(rx*256,rz*256);
 auto f=std::async(std::launch::async,[&]{return n.gpu_compact_region(rx,rz);});
 auto p=n.gpu_compact_region(rx,rz);assert(p&&p->valid());assert(f.get()==p);
 assert(calls==D::coarse_cells);assert(n.try_gpu_compact_region(rx,rz)==p);
 assert(n.gpu_compact_region(rx,rz)==p);assert(calls==D::coarse_cells);
 assert(p->region_x==rx&&p->region_z==rz&&p->sea==sea);
 auto invalid=*p;invalid.graph[0]=3;assert(!invalid.valid());invalid=*p;invalid.coarse[0]=32768;assert(!invalid.valid());
 uint32_t w=99;assert(D::encode_cell(399,false,0,w)&&w==0);assert(D::encode_cell(400,false,0,w)&&w==1);assert(D::encode_cell(1599,false,0,w)&&w==1);assert(D::encode_cell(1600,false,0,w)&&w==2);
 assert(D::encode_cell(1,true,-32768,w)&&w==0x18000u);assert(D::encode_cell(1,true,32767,w)&&w==0x17fffu);assert(!D::encode_cell(1,true,32768,w));assert(!D::encode_cell(0,false,0,w));assert(!D::encode_cell(1,false,1,w));
 // Independent diagnostic capture verifies the cropped/coarsened source and CPU profiles.
 D::Packet ref;assert(n.export_gpu_river_packet(rx,rz,ref));assert(calls==2*D::coarse_cells);
 for(unsigned z=0;z<D::compact_width;++z)for(unsigned x=0;x<D::compact_width;++x){
   const auto c=ref.graph[(z+251)*768+x+251];assert(D::encode_cell(c.area,c.lake,c.lake_level,w));assert(p->graph[z*266+x]==w);
 }
 for(unsigned z=0;z<69;++z)for(unsigned x=0;x<69;++x)assert(p->coarse[z*69+x]==ref.coarse[(z+62)*193+x+62]);
 for(int z=0;z<256;++z)for(int x=0;x<256;++x){auto c=n.column_at(rx*256+x,rz*256+z);assert((D::Profile{c.river,c.top,c.water,c.bed,c.fall,c.lake}==ref.reference[z*256+x]));}
 assert(calls==2*D::coarse_cells);
 n.clear_cache();assert(!n.try_gpu_compact_region(rx,rz));assert(p->valid());
 auto fresh=n.gpu_compact_region(rx,rz);assert(fresh!=p&&fresh->coarse==p->coarse&&fresh->graph==p->graph);assert(calls==3*D::coarse_cells);
 std::ofstream o(argv[5],std::ios::binary);auto write=[&](const auto& v){o.write(reinterpret_cast<const char*>(v.data()),v.size()*sizeof(v[0]));};
 write(p->coarse);write(p->graph);write(ref.reference);
 for(int z=0;z<256;z+=32)for(int x=0;x<256;x+=32){
   Gpu_Base_Region r;r.reset(1,sea,4,5);
   for(size_t i=0;i<1024;++i){auto c=ref.reference[(z+i/32)*256+x+i%32];r.profile(i,c.river,c.bed,c.water,c.top,12,34);}write(r.data);
 }
 std::cout<<"region "<<rx<<","<<rz<<" shared cache/coarse/graph PASS, payload="<<D::compact_bytes<<" bytes\n";
}
'''
N=266*266; G=69*69; R=256*256; S=264*264
programs={n:gl.program('worldgen_river_'+n+'.comp',u) for n,u in [('compact_resolve',b'uniform int sea;'),('compact_profile',b''),('pack',b'uniform uint offset_x,offset_z;'),('column_resolve',b'uniform int sea; uniform uint offset_x,offset_z;'),('column_merge',b'uniform int sea;')]}
u1ui=gl.gl('glUniform1ui',None,[gl.i,gl.u]);delete=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])
guard=b'\xa5'*32

def read(b,n):
 a=C.create_string_buffer(n);gl.bind(0x90D2,b);gl.getsub(0x90D2,0,n,a);assert gl.err()==0;return a.raw

def run(name,groups,**kw):
 p=programs[name];gl.use(p)
 for k,v in kw.items():
  if k=='sea':gl.set_int(p,k,v)
  else:u1ui(gl.loc(p,k.encode()),v)
 gl.dispatch(groups,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0

with tempfile.TemporaryDirectory() as d:
 d=Path(d);(d/'test.cpp').write_text(cpp)
 subprocess.run(['gcc','-O2','-c',str(ROOT/'external/opensimplex/OpenSimplex2S.c'),'-o',str(d/'noise.o')],check=True)
 subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=undefined','-pthread','-I'+str(ROOT/'src'),'-I'+str(ROOT/'external/opensimplex'),str(d/'test.cpp'),str(ROOT/'src/world/generation/River_Network.cpp'),str(d/'noise.o'),'-o',str(d/'test')],check=True)
 counts=[0,0,0,0];packed=0;local_packed=0;fallbacks=0
 for mode,rx,rz,sea in [(0,-1,0,63),(1,1,-2,40),(2,-7,-9,-30),(3,-20,15,-150)]:
  subprocess.run([str(d/'test'),str(mode),str(rx),str(rz),str(sea),str(d/'out')],check=True)
  data=(d/'out').read_bytes();offset=0
  def take(n):
   global offset
   out=data[offset:offset+n];offset+=n;assert len(out)==n;return out
  coarse=take(G*4);graph=take(N*4);profile=take(R*24)
  buffers=[gl.buffer(0,coarse+guard),gl.buffer(4,graph+guard),gl.buffer(5,bytes(S*16)+guard),gl.buffer(6,bytes(R*24)+guard)]
  run('compact_resolve',(S+63)//64+1,sea=sea);assert read(buffers[2],S*16+32)[-32:]==guard
  run('compact_profile',R//64+1);result=read(buffers[3],R*24+32);assert result==profile+guard
  assert read(buffers[0],G*4+32)==coarse+guard;assert read(buffers[1],N*4+32)==graph+guard
  full_resolved=read(buffers[2],S*16+32)[:-32]
  for wet,top,water,bed,fall,lake in struct.iter_unpack('<6i',profile):
   counts[0]+=wet;counts[1]+=lake;counts[2]+=fall!=-2147483648;counts[3]+=bool(lake and water<0)
  for z in range(0,256,32):
   for x in range(0,256,32):
    expected=take((2+4096+2048)*4);before=bytearray(b'\x99'*36+expected)
    for k in range(1024):before[(11+4*k)*4:(14+4*k)*4]=b'\x77'*12
    b=gl.buffer(7,bytes(before)+guard);run('pack',17,offset_x=x,offset_z=z)
    assert read(b,len(before)+32)==b'\x99'*36+expected+guard
    delete(1,C.byref(b));packed+=1024
    # Stage131: local halo, same compact packet, direct guarded material merge.
    gl.bbase(0x90D2,0,buffers[0]);gl.bbase(0x90D2,1,buffers[1]);
    local=gl.buffer(2,bytes(1600*16)+guard)
    run('column_resolve',26,sea=sea,offset_x=x,offset_z=z)
    expected_halo=b''.join(full_resolved[((z+j)*264+x)*16:((z+j)*264+x+40)*16] for j in range(40))
    assert read(local,1600*16+32)==expected_halo+guard
    reference=bytearray(b'\x99'*36+expected)
    # Every column includes a deliberate mismatch, which must retain the CPU triplet.
    j=(11+4*((x+z)%1024))*4;reference[j]^=1
    destination=bytearray(reference)
    # Force different destinations for all valid profiles, leave mismatched triplet alone.
    for k in range(1024):
     if 11+4*k!=j//4:destination[(11+4*k)*4:(14+4*k)*4]=b'\x77'*12
    gl.bbase(0x90D2,0,local);ref=gl.buffer(1,bytes(reference)+guard);dst=gl.buffer(2,bytes(destination)+guard);stats=gl.buffer(3,bytes(4)+guard)
    run('column_merge',17,sea=sea)
    assert read(dst,len(reference)+32)==bytes(reference)+guard
    assert read(ref,len(reference)+32)==bytes(reference)+guard
    assert read(stats,36)==struct.pack('<I',1023)+guard
    if x==0 and z==0:
     # Different sea-level invalidates the whole regional source.
     rejected=gl.buffer(3,bytes(4)+guard)
     run('column_merge',17,sea=sea+1)
     assert read(rejected,36)==bytes(4)+guard
     assert read(dst,len(reference)+32)==bytes(reference)+guard
     delete(1,C.byref(rejected))
    for v in [local,ref,dst,stats]:delete(1,C.byref(v))
    local_packed+=1023;fallbacks+=1
    gl.bbase(0x90D2,6,buffers[3])
  assert offset==len(data)
  for b in buffers:delete(1,C.byref(b))
 assert all(counts),counts
 print(f'{4*R} exact final profiles; wet/lake/fall/negative-lake={counts}; {packed} exact material profiles; guards/UBSan PASS')
 print(f'Stage131: {local_packed} exact local profile merges; {fallbacks} deliberate mismatches retained CPU triplets; 256 local halos match full region PASS')
