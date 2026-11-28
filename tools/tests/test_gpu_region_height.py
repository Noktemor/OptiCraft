#!/usr/bin/env python3
"""CPU shared FP32 terrain vs GPU-generated regional height grids."""
import ctypes as C
from pathlib import Path
import struct,subprocess,tempfile
import test_vulkan_stage90_93_climate as gl
root=gl.ROOT
cpp=r'''
#include "world/generation/Climate_FP32.h"
#include <fstream>
#include <memory>
int main(int argc,char** argv){
 auto env=initOpenSimplex();std::array<const OpenSimplexGradients*,8> fields{};
 for(int i=0;i<8;++i)fields[i]=newOpenSimplexGradients(env,std::stol(argv[1])+i*314159);
 auto tables=std::make_unique<Gpu_Climate_Tables>();if(!Gpu_Climate_Tables::build(env,fields,*tables))return 1;
 auto kernel=std::make_unique<Worldgen_FP32::Climate>(*tables);
 std::ofstream out(argv[4],std::ios::binary);out.write(reinterpret_cast<char*>(tables.get()),sizeof(*tables));
 int x=std::stoi(argv[2]),z=std::stoi(argv[3]);
 for(int j=0;j<193;++j)for(int i=0;i<193;++i){int h=kernel->height(x+i*4,z+j*4,-256,1024);out.write(reinterpret_cast<char*>(&h),4);}
}
'''
p=gl.program('worldgen_region_height.comp',b'uniform int origin_x,origin_z,step,width,min_y,max_y;')
with tempfile.TemporaryDirectory() as d:
 d=Path(d);(d/'test.cpp').write_text(cpp)
 subprocess.run(['cc','-O2','-c',str(root/'external/opensimplex/OpenSimplex2S.c'),'-o',str(d/'noise.o')],check=True)
 subprocess.run(['c++','-std=c++20','-O3','-march=native','-ffp-contract=fast','-I'+str(root/'src'),'-I'+str(root/'external/opensimplex'),str(d/'test.cpp'),str(d/'noise.o'),'-o',str(d/'test')],check=True)
 for seed,x,z in [(1,0,0),(42,-512,256),(4202026,-32768,-32768),(777,100000,-100000)]:
  subprocess.run([str(d/'test'),str(seed),str(x),str(z),str(d/'data')],check=True)
  data=(d/'data').read_bytes();sizes=[8*2048*4,8*2048*16,32*32];off=0;buffers=[]
  for slot,size in enumerate(sizes):buffers.append(gl.buffer(slot,data[off:off+size]));off+=size
  n=193*193;guard=b'\xa5'*32;out=gl.buffer(3,bytes(n*4)+guard)
  gl.use(p)
  for name,value in [('origin_x',x),('origin_z',z),('step',4),('width',193),('min_y',-256),('max_y',1024)]:gl.set_int(p,name,value)
  gl.dispatch((n+63)//64,1,1);gl.barrier(0x2000)
  raw=C.create_string_buffer(n*4+32);gl.bind(0x90D2,out);gl.getsub(0x90D2,0,len(raw),raw)
  actual=struct.unpack('<%di'%n,raw.raw[:-32]);expected=struct.unpack('<%di'%n,data[off:])
  bad=[i for i in range(n) if actual[i]!=expected[i]];assert not bad,(seed,len(bad),[(i,actual[i],expected[i]) for i in bad[:8]])
  assert raw.raw[-32:]==guard
  print(f'Seed {seed}: {n} exact GPU-generated regional heights, origin {x},{z}',flush=True)
