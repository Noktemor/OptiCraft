#!/usr/bin/env python3
import ctypes as C
import struct,subprocess,tempfile
from pathlib import Path
import test_vulkan_stage90_93_climate as gl
root=gl.ROOT
cpp=r'''
#include "world/generation/Flora_FP32.h"
#include "world/generation/Layers_FP32.h"
#include <fstream>
#include <memory>
int main(int argc,char** argv){
 uint32_t seed=std::stoul(argv[1]);int x0=std::stoi(argv[2]),z0=std::stoi(argv[3]);
 auto env=initOpenSimplex();std::array<const OpenSimplexGradients*,8> fields{};for(int f=0;f<8;++f)fields[f]=newOpenSimplexGradients(env,seed+f*314159);
 auto tables=std::make_unique<Gpu_Climate_Tables>();if(!Gpu_Climate_Tables::build(env,fields,*tables))return 1;
 auto climate=std::make_unique<Worldgen_FP32::Climate>(*tables);Worldgen_FP32::Layers layers(seed,false,0);
 auto raw=[&](int x,int z){Worldgen_FP32::Climate::Raw r{};for(int f=0;f<8;++f)r.value[f]=climate->sampleField(f,float(x),float(z));return r;};
 Worldgen_FP32::Flora flora([&](int x,int z){return layers.classify(climate->reconstruct(raw(x,z),raw(x+1,z),raw(x,z+1),-256,1024));});
 std::ofstream out(argv[4],std::ios::binary);out.write(reinterpret_cast<char*>(tables.get()),sizeof(*tables));
 for(int i=0;i<1024;++i){auto r=flora.floraRecord(x0+i%32,z0+i/32,seed,90,uint32_t(i%39),i%3==0?4u:1u,1024);out.write(reinterpret_cast<char*>(&r),16);}
}
'''
p=gl.program('worldgen_flora_columns.comp',b'uniform int origin_x,origin_z,offset_x,offset_z,min_y,max_y;uniform uint seed;')
with tempfile.TemporaryDirectory() as d:
 d=Path(d);(d/'test.cpp').write_text(cpp)
 subprocess.run(['cc','-O2','-c',str(root/'external/opensimplex/OpenSimplex2S.c'),'-o',str(d/'noise.o')],check=True)
 subprocess.run(['c++','-std=c++20','-O3','-I'+str(root/'src'),'-I'+str(root/'external/opensimplex'),str(d/'test.cpp'),str(d/'noise.o'),'-o',str(d/'test')],check=True)
 wet=0
 for seed,x,z in [(1,0,0),(42,-1024,512),(4202026,16384,-16384),(777,-16000,-32000)]:
  subprocess.run([str(d/'test'),str(seed),str(x),str(z),str(d/'data')],check=True)
  data=(d/'data').read_bytes();off=0;bs=[]
  for slot,size in enumerate([8*2048*4,8*2048*16,32*32]):bs.append(gl.buffer(slot,data[off:off+size]));off+=size
  bs.extend([gl.buffer(3,b''.join(struct.pack('<fIII',90.,i%39,(4 if i%3==0 else 1)|(2<<16),0) for i in range(1024))),gl.buffer(4,bytes(256*256*24)),gl.buffer(5,bytes(35968*4))])
  guard=b'\xa5'*32;out=gl.buffer(6,bytes(1024*16)+guard);gl.use(p)
  for name,value in [('origin_x',x),('origin_z',z),('offset_x',0),('offset_z',0),('min_y',-256),('max_y',1024)]:gl.set_int(p,name,value)
  gl.u1v(gl.loc(p,b'seed'),1,(gl.u*1)(seed));gl.dispatch(16,1,1);gl.barrier(0x2000)
  actual=C.create_string_buffer(1024*16+32);gl.bind(0x90D2,out);gl.getsub(0x90D2,0,len(actual),actual)
  assert actual.raw==data[off:]+guard,seed
  wet+=sum(bool(plant or carrot or cactus) for h,plant,carrot,cactus in struct.iter_unpack('<4I',data[off:]))
  print(f'Seed {seed}: 1024 exact native flora decisions',flush=True)
 assert wet>0
 print(f'Active plant/carrot/cactus records: {wet}')
