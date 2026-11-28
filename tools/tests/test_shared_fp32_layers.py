#!/usr/bin/env python3
import ctypes as C
import random,struct,subprocess,tempfile
from pathlib import Path
import test_vulkan_stage90_93_climate as gl
root=gl.ROOT
cpp='''#include "world/generation/Layers_FP32.h"
extern "C" void evaluate(const Gpu_Climate_Dispatch::Terrain* in,Gpu_Layer_Dispatch::Layer* out,unsigned seed,unsigned single,unsigned biome){Worldgen_FP32::Layers kernel(seed,single,biome);for(int i=0;i<1024;++i)out[i]=kernel.evaluate(in[i],-1024+i%32,768+i/32);}
'''
p=gl.program('worldgen_layers.comp',b'uniform int origin_x,origin_z;uniform uint seed,single_biome,selected_biome;')
with tempfile.TemporaryDirectory() as d:
 d=Path(d);(d/'test.cpp').write_text(cpp)
 subprocess.run(['c++','-std=c++20','-O3','-march=native','-ffp-contract=fast','-shared','-fPIC','-I'+str(root/'src'),'-I'+str(root/'external/opensimplex'),str(d/'test.cpp'),'-o',str(d/'test.so')],check=True)
 lib=C.CDLL(str(d/'test.so'));lib.evaluate.argtypes=[C.c_void_p,C.c_void_p,C.c_uint,C.c_uint,C.c_uint]
 rng=random.Random(219);rows=[]
 for i in range(1024):rows.append((rng.choice([47.,62.,63.,66.,78.,92.,103.,118.,150.,175.])+rng.choice([0.,-.0001,.0001]),rng.uniform(0,8),rng.random(),rng.random(),rng.uniform(-1,1),rng.random(),rng.random(),rng.random()))
 data=b''.join(struct.pack('<8f',*r) for r in rows);a=gl.buffer(0,data);b=gl.buffer(1,bytes(1024*16));src=C.create_string_buffer(data);cpu=C.create_string_buffer(1024*16);gpu=C.create_string_buffer(1024*16)
 for mode in range(40):
  single=int(mode>0);biome=max(0,mode-1);seed=(0x87654321+mode)&0xffffffff
  lib.evaluate(src,cpu,seed,single,biome)
  gl.use(p);gl.set_int(p,'origin_x',-1024);gl.set_int(p,'origin_z',768)
  for name,value in [('seed',seed),('single_biome',single),('selected_biome',biome)]:gl.u1v(gl.loc(p,name.encode()),1,(gl.u*1)(value))
  gl.dispatch(16,1,1);gl.barrier(0x2000);gl.bind(0x90D2,b);gl.getsub(0x90D2,0,len(gpu),gpu)
  assert cpu.raw==gpu.raw,mode
 print('Shared FP32 layers: 40960 exact biome/surface/mantle records, all 39 selected biomes')
