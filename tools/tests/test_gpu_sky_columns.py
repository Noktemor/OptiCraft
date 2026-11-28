#!/usr/bin/env python3
"""Exact seeded sky intervals on CPU/compute, including solid islands."""
import ctypes as C
from pathlib import Path
import struct,subprocess,tempfile
import test_vulkan_stage90_93_climate as gl
root=gl.ROOT
cpp=r'''
#include "world/generation/Sky_FP32.h"
#include <fstream>
#include <memory>
int main(int argc,char** argv){
 auto env=initOpenSimplex();std::array<const OpenSimplexGradients*,8> fields{};
 unsigned seed=std::stoul(argv[1]);bool ground=std::stoi(argv[2]);
 for(int i=0;i<8;++i)fields[i]=newOpenSimplexGradients(env,seed+i*314159);
 auto tables=std::make_unique<Gpu_Climate_Tables>();if(!Gpu_Climate_Tables::build(env,fields,*tables))return 1;
 auto climate=std::make_unique<Worldgen_FP32::Climate>(*tables);Worldgen_FP32::Sky sky(*climate,-256,1024);
 int x0=0,z0=0;bool found=false;
 for(int z=-12000;z<=12000&&!found;z+=192)for(int x=-12000;x<=12000;x+=192){auto c=sky.skyColumn(x,z,seed,1024,ground);for(auto r:c.ranges)if(r.x<=r.y){x0=x/32*32;z0=z/32*32;found=true;break;}if(found)break;}
 if(!found)return 2;
 std::ofstream out(argv[3],std::ios::binary);out.write(reinterpret_cast<char*>(tables.get()),sizeof(*tables));out.write(reinterpret_cast<char*>(&x0),4);out.write(reinterpret_cast<char*>(&z0),4);
 for(int z=0;z<32;++z)for(int x=0;x<32;++x){auto c=sky.skyColumn(x0+x,z0+z,seed,1024,ground);out.write(reinterpret_cast<char*>(&c),sizeof(c));}
}
'''
p=gl.program('worldgen_sky_columns.comp',b'uniform int origin_x,origin_z,min_y,max_y;uniform uint seed,ground;')
with tempfile.TemporaryDirectory() as d:
 d=Path(d);(d/'test.cpp').write_text(cpp)
 subprocess.run(['cc','-O2','-c',str(root/'external/opensimplex/OpenSimplex2S.c'),'-o',str(d/'noise.o')],check=True)
 subprocess.run(['c++','-std=c++20','-O3','-march=native','-ffp-contract=fast','-I'+str(root/'src'),'-I'+str(root/'external/opensimplex'),str(d/'test.cpp'),str(d/'noise.o'),'-o',str(d/'test')],check=True)
 for seed,ground in [(1,0),(42,1),(4202026,1),(777,0)]:
  subprocess.run([str(d/'test'),str(seed),str(ground),str(d/'data')],check=True)
  data=(d/'data').read_bytes();off=0;buffers=[]
  for slot,size in enumerate([8*2048*4,8*2048*16,32*32]):buffers.append(gl.buffer(slot,data[off:off+size]));off+=size
  x,z=struct.unpack('<2i',data[off:off+8]);off+=8;expected=data[off:];guard=b'\xa5'*32;out=gl.buffer(3,bytes(len(expected))+guard)
  gl.use(p)
  for name,value in [('origin_x',x),('origin_z',z),('min_y',-256),('max_y',1024)]:gl.set_int(p,name,value)
  for name,value in [('seed',seed),('ground',ground)]:gl.u1v(gl.loc(p,name.encode()),1,(gl.u*1)(value))
  gl.dispatch(16,1,1);gl.barrier(0x2000);actual=C.create_string_buffer(len(expected)+32);gl.bind(0x90D2,out);gl.getsub(0x90D2,0,len(actual),actual)
  if actual.raw[:-32]!=expected:
   a=list(struct.iter_unpack('<2i',actual.raw[:-32]));b=list(struct.iter_unpack('<2i',expected));bad=[(i,x,y) for i,(x,y) in enumerate(zip(a,b)) if x!=y];raise AssertionError((seed,len(bad),bad[:8]))
  assert actual.raw[-32:]==guard
  solids=sum(max(0,hi-lo+1) for lo,hi in struct.iter_unpack('<2i',expected));assert solids>0
  print(f'Seed {seed}, ground={ground}, origin={x},{z}: 19456 exact intervals; {solids} solid sky voxels',flush=True)
