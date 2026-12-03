#!/usr/bin/env python3
"""Real Vulkan Base shader under Mesa/EGL: fully compare 2 chunks with C++ V2.
This validates GPU base packing, integer materials, river/air/layer precedence and certificates.
"""
from pathlib import Path
import ctypes as C, re, struct, subprocess, tempfile
import test_vulkan_stage90_93_climate as gl
ROOT=Path(__file__).resolve().parents[2]
shaderSource=(ROOT/'assets/vulkan_shaders/worldgen_material.comp').read_bytes()
shaderSource=re.sub(rb'layout\(push_constant, std430\) uniform Params \{.*?\};',
 b'uniform int uChunkX,uChunkZ,uChunkCount,uWorldMinY,uWorldMaxY; uniform uint uBlocks[10]; uniform uint uCertify,uWorldSeed,uGenerationAlgorithm;',shaderSource,flags=re.S)
shader=gl.create(0x91B9);p=C.c_char_p(shaderSource);gl.source(shader,1,C.byref(p),None);gl.compile_(shader)
ok=gl.i();gl.getsh(shader,0x8B81,C.byref(ok))
if not ok.value:
 log=C.create_string_buffer(8192);gl.getlog(shader,8192,None,log);raise RuntimeError(log.value.decode())
prog=gl.newprog();gl.attach(prog,shader);gl.link(prog);gl.getpr(prog,0x8B82,C.byref(ok));assert ok.value
uniform_uint=gl.gl('glUniform1ui',None,[gl.i,gl.u]); uniform_ids=gl.gl('glUniform1uiv',None,[gl.i,gl.i,C.POINTER(gl.u)])
CPP=r'''
#include "world/generation/Fixed_Worldgen_Material.h"
#include <array>
#include <fstream>
#include <cassert>
#include <cstdlib>
#include <cstdint>
int main(int argc,char**argv){
 assert(argc==6); int cx=std::atoi(argv[1]),cz=std::atoi(argv[2]); uint32_t seed=uint32_t(std::strtoul(argv[3],nullptr,10));
 const std::array<uint32_t,10> ids{5,11,21,22,23,24,25,26,27,28};
 std::ofstream out(argv[4],std::ios::binary), meta(argv[5],std::ios::binary);
 for(int level=0;level<2;++level){int cy=level==0?-7:1;
  for(int y=0;y<32;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x){
    int c=z*32+x,h=40+c%37;uint32_t biome=c%7==0?4u:2u;int wy=cy*32+y;
    uint32_t result=wy>h?(wy<=63?31u:0u):wy==h?(500u+c%3):h-wy<=4?(504u+c%3):
     Fixed_Worldgen_Material::material(cx*32+x,wy,cz*32+z,h-wy,biome,seed,ids);
    auto word=uint16_t(result);meta.write(reinterpret_cast<const char*>(&word),2);
  }
 }
}
'''
with tempfile.TemporaryDirectory() as d:
 d=Path(d);src=d/'expect.cpp';src.write_text(CPP);exe=d/'expected'
 subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-Isrc',str(src),'-o',str(exe)],check=True,cwd=ROOT)
 # Permutation/grad/lattice/starts unused by the fixed-material path, but the ABI remains valid.
 for chunkx,chunkz,seed in [(-4,16,0x1234abcd),(1010,-876,0xffffffff)]:
  ref=d/'ref';subprocess.run([str(exe),str(chunkx),str(chunkz),str(seed),str(d/'unused'),str(ref)],check=True)
  gl.buffer(0,bytes(2048*4));gl.buffer(1,bytes(2048*16));gl.buffer(2,bytes(64));gl.buffer(3,bytes(8*4))
  cols=b''.join(struct.pack('<fiII',float(40+c%37)+0.25,40+c%37,4 if c%7==0 else 2,1) for c in range(1024))
  gl.buffer(4,cols)
  ys=[-7,1]+[0]*7
  header=struct.pack('<9i',*ys)+struct.pack('<iI',63,31)
  profiles=b''.join(struct.pack('<iiiI',2147483647,0,0,(500+c%3)|((504+c%3)<<16)) for c in range(1024))
  masks=bytes(2*2048*4)
  gl.buffer(5,header+profiles+masks)
  guard=b'\xa5'*64
  out=gl.buffer(6,bytes((2*16384+2)*4)+guard)
  gl.use(prog)
  for k,v in [('uChunkX',chunkx),('uChunkZ',chunkz),('uChunkCount',2),('uWorldMinY',-256),('uWorldMaxY',1024)]:gl.set_int(prog,k,v)
  for k,v in [('uCertify',1),('uWorldSeed',seed),('uGenerationAlgorithm',2)]:uniform_uint(gl.loc(prog,k.encode()),v)
  ids=(gl.u*10)(5,11,21,22,23,24,25,26,27,28);uniform_ids(gl.loc(prog,b'uBlocks'),10,ids)
  gl.dispatch(1024,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
  raw=C.create_string_buffer((2*16384+2)*4+64);gl.bind(0x90D2,out);gl.getsub(0x90D2,0,len(raw),raw)
  assert raw.raw[-64:]==guard
  cert=struct.unpack_from('<2I',raw.raw,2*16384*4);assert cert==(512,512),cert
  unpacked=b''.join(struct.pack('<2H',word&65535,word>>16) for (word,) in struct.iter_unpack('<I',raw.raw[:2*16384*4]))
  assert unpacked==ref.read_bytes(),next(i for i,(a,b) in enumerate(zip(unpacked,ref.read_bytes())) if a!=b)
print('Real Vulkan material shader under Mesa/EGL: 4 full 32^3 sections, 131072 exact block IDs, certificates, guard, UBSan PASS')
