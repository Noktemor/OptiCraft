#!/usr/bin/env python3
"""Execute the EXACT integer material GLSL on Mesa and compare with production C++.
No FP, no FMA, no GPU-generated oracle, no native Vulkan validation.
"""
import ctypes as C
from pathlib import Path
import subprocess, tempfile, struct
import test_vulkan_stage90_93_climate as gl
ROOT=Path(__file__).resolve().parents[2]
KERNEL=(ROOT/'assets/vulkan_shaders/fixed_worldgen_material.glsl').read_text()
for path in [ROOT/'assets/shaders/worldgen_material.comp',ROOT/'assets/vulkan_shaders/worldgen_material.comp']:
    assert KERNEL in path.read_text(),f'{path.name} diverged from canonical GLSL kernel'
CPP=r'''
#include "world/generation/Fixed_Worldgen_Material.h"
#include <array>
#include <fstream>
#include <cstdint>
#include <cassert>
#include <random>
#include <limits>
struct alignas(16) Input{int32_t x,y,z,depth;uint32_t biome,seed,pad0,pad1;};
static_assert(sizeof(Input)==32);
int main(int argc,char** argv){
    assert(argc==3);
    std::mt19937 rng(1234);
    const std::array<uint32_t,10> ids{5,11,21,22,23,24,25,26,27,28};
    std::ofstream inputs(argv[1],std::ios::binary),expected(argv[2],std::ios::binary);
    for(int i=0;i<8192;++i){
        int x=(i%9==0?-i*171:(i%9==1?i*291:int32_t(rng()%200000)-100000));
        int y=i%17==0?-256:(i%17==1?1023:int32_t(rng()%896)-255);
        int z=i%13==0?-x:(int32_t(rng()%200000)-100000);
        if(i==13){x=-2147483648;y=0;z=2147483647;}
        int depth=i%11==0?4:(i%11==1?90:(i%11==2?250:int32_t(rng()%400)));
        uint32_t biome=i%7==0?4u:uint32_t(i%39);
        uint32_t seed=i%6==0?0u:(i%6==1?0xffffffffu:rng());
        Input in{x,y,z,depth,biome,seed,0,0};
        inputs.write(reinterpret_cast<const char*>(&in),sizeof(in));
        uint32_t result=Fixed_Worldgen_Material::material(x,y,z,depth,biome,seed,ids);
        uint32_t n=Fixed_Worldgen_Material::noise3(x,y,z,seed,Fixed_Worldgen_Material::salt_ore);
        expected.write(reinterpret_cast<const char*>(&result),4);
        expected.write(reinterpret_cast<const char*>(&n),4);
    }
}
'''
GLSL='#version 430\nlayout(local_size_x=64) in;\n'+KERNEL+r'''
struct In {ivec4 coord;uvec4 extra;};
layout(std430,binding=0) readonly buffer Inputs{In inputs[];};
layout(std430,binding=1) writeonly buffer Outputs{uvec2 results[];};
void main(){uint i=gl_GlobalInvocationID.x;if(i>=8192u)return;
 In a=inputs[i];uint ids[10]=uint[10](5u,11u,21u,22u,23u,24u,25u,26u,27u,28u);
 results[i]=uvec2(fwMaterial(a.coord.x,a.coord.y,a.coord.z,a.coord.w,a.extra.x,a.extra.y,ids),
                  fwNoise3(a.coord.x,a.coord.y,a.coord.z,a.extra.y,FIXED_SALT_ORE));}
'''
with tempfile.TemporaryDirectory() as d:
 d=Path(d); src=d/'main.cpp';src.write_text(CPP)
 bin=d/'cpu'
 subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-Isrc',str(src),'-o',str(bin)],check=True,cwd=ROOT)
 inp=d/'in';ref=d/'ref';subprocess.run([str(bin),str(inp),str(ref)],check=True)
 shader=gl.create(0x91B9); b=GLSL.encode(); sb=C.c_char_p(b);gl.source(shader,1,C.byref(sb),None);gl.compile_(shader)
 ok=gl.i();gl.getsh(shader,0x8B81,C.byref(ok))
 if not ok.value:
  log=C.create_string_buffer(8192);gl.getlog(shader,len(log),None,log);raise RuntimeError(log.value.decode())
 prog=gl.newprog();gl.attach(prog,shader);gl.link(prog);gl.getpr(prog,0x8B82,C.byref(ok));assert ok.value
 gl.buffer(0,inp.read_bytes());out=gl.buffer(1,bytes(8192*8));gl.use(prog)
 gl.dispatch(128,1,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
 got=C.create_string_buffer(8192*8);gl.bind(0x90D2,out);gl.getsub(0x90D2,0,len(got),got)
 if got.raw!=ref.read_bytes():
  refraw=ref.read_bytes(); inpraw=inp.read_bytes()
  for j in range(8192):
   if got.raw[8*j:8*j+8]!=refraw[8*j:8*j+8]:
    print('first mismatch',j,'input',struct.unpack_from('<4i4I',inpraw,j*32),'gpu',struct.unpack_from('<II',got.raw,j*8),'cpu',struct.unpack_from('<II',refraw,j*8));break
  raise AssertionError('gpu and cpu diverged')
print('Fixed worldgen materials: 8192 CPU/GPU exact records, full 32-bit coordinate and seed cases, UBSan PASS')
