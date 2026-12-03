#!/usr/bin/env python3
"""Production River_Network vs actual compute shader bodies through Mesa/EGL."""
import ctypes as C
import struct, subprocess, tempfile, math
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
int main(int argc,char**argv){
 using D=Gpu_River_Dispatch;
 int mode=std::stoi(argv[1]),rx=std::stoi(argv[2]),rz=std::stoi(argv[3]),sea=std::stoi(argv[4]);
 River_Network n(42,[=](int x,int z){
   x-=rx*256+128;z-=rz*256+128;
   if(mode==0)return 65+x/8+std::abs(z)/12+(x>0?20:0);
   if(mode==1)return 58+std::min(70,(x*x+z*z)/1400)+(x>230?45:0);
   return -25+x/9+std::abs(z)/9+((x/24+z/20)%5)*3;
 },sea);
 D::Packet p;assert(n.export_gpu_river_packet(rx,rz,p));assert(p.valid());assert(!n.region_ready_at(rx*256,rz*256));
 assert(!n.export_gpu_river_packet(INT32_MAX,rz,p));assert(p.region_x==rx);assert(D::matches(p.reference,p.reference));
 D::BridgePush bridge{};assert(D::bridge(rx,rz,rx*8+7,rz*8,bridge));assert(bridge.offset_x==224&&bridge.offset_z==0);assert(!D::bridge(rx,rz,rx*8-1,rz*8,bridge));
 int rivers=0,lakes=0,falls=0;
 for(int z=0;z<256;++z)for(int x=0;x<256;++x){const auto c=n.column_at(rx*256+x,rz*256+z);const auto& q=p.reference[z*256+x];assert((D::Profile{c.river,c.top,c.water,c.bed,c.fall,c.lake}==q));rivers+=c.river;lakes+=c.lake;falls+=c.fall!=D::no_fall;}
 auto bad=p.reference;bad[0].bed^=1;assert(!D::matches(bad,p.reference));assert(!D::matches({},p.reference));
 std::cout<<"CPU region "<<rx<<","<<rz<<" wet="<<rivers<<" lake="<<lakes<<" falls="<<falls<<"\n";
 std::ofstream o(argv[5],std::ios::binary);auto write=[&](const auto& v){o.write(reinterpret_cast<const char*>(v.data()),v.size()*sizeof(v[0]));};
 write(p.coarse);write(p.height);write(p.smooth);write(p.graph);write(p.reference);
 for(auto [x,z]:{std::pair{0,0},std::pair{224,224},std::pair{96,160}}){
   Gpu_Base_Region r;r.reset(1,sea,4,5);
   for(size_t i=0;i<1024;++i){auto c=p.reference[(z+i/32)*256+x+i%32];r.profile(i,c.river,c.bed,c.water,c.top,12,34);}
   write(r.data);
 }
}
'''
N=768*768; R=256*256; G=193*193
programs={n:gl.program('worldgen_river_'+n+'.comp',u) for n,u in [('height',b''),('smooth',b'uniform uint axis;'),('resolve',b'uniform int sea;'),('profile',b''),('pack',b'uniform uint offset_x,offset_z;')]}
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
 max_error=0.; exact=0; counts=[0,0,0]; packed=0
 for mode,rx,rz,sea in [(0,-1,0,63),(1,1,-2,40),(2,-7,-9,-30)]:
  subprocess.run([str(d/'test'),str(mode),str(rx),str(rz),str(sea),str(d/'out')],check=True)
  data=(d/'out').read_bytes();offset=0
  def take(n):
   global offset
   out=data[offset:offset+n];offset+=n;assert len(out)==n;return out
  coarse=take(G*4);height=take(N*4);smooth=take(N*8);graph=take(N*12);profile=take(R*24)
  buffers=[gl.buffer(0,coarse),gl.buffer(1,bytes(N*4)+guard),gl.buffer(2,bytes(N*8)+guard),gl.buffer(3,bytes(N*8)+guard),gl.buffer(4,graph),gl.buffer(5,bytes(N*8)+guard),gl.buffer(6,bytes(R*24)+guard)]
  run('height',N//64+1);assert read(buffers[1],N*4+32)==height+guard
  run('smooth',N//64+1,axis=0);run('smooth',N//64+1,axis=1)
  actual=read(buffers[3],N*8+32);assert actual[-32:]==guard;assert read(buffers[2],N*8+32)[-32:]==guard
  for (a,),(b,) in zip(struct.iter_unpack('<d',actual[:-32]),struct.iter_unpack('<d',smooth)):
   assert math.isfinite(a) and abs(a-b)<=1e-10,(a,b)
   exact+=a==b;max_error=max(max_error,abs(a-b))
  run('resolve',N//64+1,sea=sea);assert read(buffers[5],N*8+32)[-32:]==guard
  run('profile',R//64+1);result=read(buffers[6],R*24+32);assert result==profile+guard
  for wet,top,water,bed,fall,lake in struct.iter_unpack('<6i',profile):
   counts[0]+=wet;counts[1]+=lake;counts[2]+=fall!=-2147483648
  for x,z in [(0,0),(224,224),(96,160)]:
   expected=take((2+4096+2048)*4);before=bytearray(b'\x99'*36+expected)
   for k in range(1024):before[(11+4*k)*4:(14+4*k)*4]=b'\x77'*12
   b=gl.buffer(7,bytes(before)+guard);run('pack',17,offset_x=x,offset_z=z)
   assert read(b,len(before)+32)==b'\x99'*36+expected+guard
   run('pack',17,offset_x=225,offset_z=z);assert read(b,len(before)+32)==b'\x99'*36+expected+guard
   delete(1,C.byref(b));packed+=1024
  assert offset==len(data)
  for b in buffers:delete(1,C.byref(b))
 assert all(counts),counts
 print(f'{3*N} exact interpolated heights; {exact}/{3*N} exact smooth values, max error {max_error:.3g}; {3*R} exact profiles; wet/lake/fall={counts}; {packed} exact material profiles; guards/UBSan PASS')
