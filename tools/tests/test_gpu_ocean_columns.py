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
#include <iostream>
int main(int argc,char** argv){
 uint32_t seed=std::stoul(argv[1]);int x0=std::stoi(argv[2]),z0=std::stoi(argv[3]);
 auto env=initOpenSimplex();std::array<const OpenSimplexGradients*,8> fields{};for(int f=0;f<8;++f)fields[f]=newOpenSimplexGradients(env,seed+f*314159);
 auto tables=std::make_unique<Gpu_Climate_Tables>();if(!Gpu_Climate_Tables::build(env,fields,*tables))return 1;
 auto climate=std::make_unique<Worldgen_FP32::Climate>(*tables);Worldgen_FP32::Layers layers(seed,false,0);
 auto raw=[&](int x,int z){Worldgen_FP32::Climate::Raw r{};for(int f=0;f<8;++f)r.value[f]=climate->sampleField(f,float(x),float(z));return r;};
 Worldgen_FP32::Flora flora([&](int x,int z){return layers.classify(climate->reconstruct(raw(x,z),raw(x+1,z),raw(x,z+1),-256,1024));});
 bool found=false;
 for(int z=-16000;z<16000&&!found;z+=128)for(int x=-16000;x<16000;x+=128){
  auto t=climate->reconstruct(raw(x,z),raw(x+1,z),raw(x,z+1),-256,1024);
  if(t.height<55){x0=x;z0=z;found=true;break;}
 }
 if(!found)return 2;
 std::cout<<x0<<" "<<z0<<"\n";
 std::ofstream out(argv[4],std::ios::binary);out.write(reinterpret_cast<char*>(tables.get()),sizeof(*tables));
 for(int i=0;i<1296;++i){int x=x0+i%36-2,z=z0+i/36-2;glm::uvec4 record{};
  auto a=flora.floraHash(flora.floraDiv(x,8),flora.floraDiv(z,8),seed,0x0cea);uint64_t h=uint64_t(a.y)<<32|a.x;
  if((h>>40)%100<70&&x==flora.floraDiv(x,8)*8+4+int((h>>8)%5)-2&&z==flora.floraDiv(z,8)*8+4+int((h>>24)%5)-2){
   auto t=climate->reconstruct(raw(x,z),raw(x+1,z),raw(x,z+1),-256,1024);int height=int(std::floor(t.height));
   if(height<61){auto hash=flora.floraHash(x,z,seed,0x0ceb);record={uint32_t(height),layers.classify(t)+1u,hash.x,hash.y};}
  }out.write(reinterpret_cast<char*>(&record),16);
 }
}
'''
p=gl.program('worldgen_ocean_columns.comp',b'uniform int origin_x,origin_z,min_y,max_y;uniform uint seed,single_biome,selected_biome;')
with tempfile.TemporaryDirectory() as d:
 d=Path(d);(d/'test.cpp').write_text(cpp)
 subprocess.run(['cc','-O2','-c',str(root/'external/opensimplex/OpenSimplex2S.c'),'-o',str(d/'noise.o')],check=True)
 subprocess.run(['c++','-std=c++20','-O3','-I'+str(root/'src'),'-I'+str(root/'external/opensimplex'),str(d/'test.cpp'),str(d/'noise.o'),'-o',str(d/'test')],check=True)
 wet=0
 for seed,x,z in [(1,0,0),(42,-1024,512),(4202026,16384,-16384),(777,-16000,-32000)]:
  x,z=map(int,subprocess.check_output([str(d/'test'),str(seed),str(x),str(z),str(d/'data')],text=True).split())
  data=(d/'data').read_bytes();off=0;bs=[]
  for slot,size in enumerate([8*2048*4,8*2048*16,32*32]):bs.append(gl.buffer(slot,data[off:off+size]));off+=size
  guard=b'\xa5'*32;out=gl.buffer(3,bytes(1296*16)+guard);gl.use(p)
  for name,value in [('origin_x',x),('origin_z',z),('min_y',-256),('max_y',1024)]:gl.set_int(p,name,value)
  gl.u1v(gl.loc(p,b'seed'),1,(gl.u*1)(seed));gl.dispatch(21,1,1);gl.barrier(0x2000)
  actual=C.create_string_buffer(1296*16+32);gl.bind(0x90D2,out);gl.getsub(0x90D2,0,len(actual),actual)
  assert actual.raw==data[off:]+guard,seed
  wet+=sum(bool(biome) for h,biome,lo,hi in struct.iter_unpack('<4I',data[off:]))
  print(f'Seed {seed}: 1296 exact ocean anchor records',flush=True)
 assert wet>0
 print(f'Active ocean anchors: {wet}')
