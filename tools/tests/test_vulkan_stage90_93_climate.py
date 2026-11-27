#!/usr/bin/env python3
"""Execute the actual compute shader bodies via EGL (push constants adapted).
Compare every sample with the C OpenSimplex library and CPU terrain formulas.
This is NOT native Vulkan validation. Requires libEGL/libGL and C/C++ compilers.
"""
import ctypes as C
import math
import os
import pathlib
import random
import re
import struct
import subprocess
import tempfile

ROOT=pathlib.Path(__file__).resolve().parents[2]
SRC=ROOT/'external/opensimplex/OpenSimplex2S.c'
# A true GPU context (Mesa surfaceless EGL also works; on a laptop uses installed GL driver).
E=C.CDLL('libEGL.so.1'); E.eglGetProcAddress.restype=C.c_void_p; E.eglGetProcAddress.argtypes=[C.c_char_p]
E.eglInitialize.restype=C.c_uint; E.eglInitialize.argtypes=[C.c_void_p,C.POINTER(C.c_int),C.POINTER(C.c_int)]
E.eglBindAPI.restype=C.c_uint; E.eglBindAPI.argtypes=[C.c_uint]
E.eglChooseConfig.restype=C.c_uint; E.eglChooseConfig.argtypes=[C.c_void_p,C.POINTER(C.c_int),C.POINTER(C.c_void_p),C.c_int,C.POINTER(C.c_int)]
E.eglCreatePbufferSurface.restype=C.c_void_p; E.eglCreatePbufferSurface.argtypes=[C.c_void_p,C.c_void_p,C.POINTER(C.c_int)]
E.eglCreateContext.restype=C.c_void_p; E.eglCreateContext.argtypes=[C.c_void_p,C.c_void_p,C.c_void_p,C.POINTER(C.c_int)]
E.eglMakeCurrent.restype=C.c_uint; E.eglMakeCurrent.argtypes=[C.c_void_p,C.c_void_p,C.c_void_p,C.c_void_p]
f=E.eglGetProcAddress(b'eglGetPlatformDisplayEXT')
display=C.CFUNCTYPE(C.c_void_p,C.c_uint,C.c_void_p,C.POINTER(C.c_int))(f)(0x31DD,None,None)
a=C.c_int();b=C.c_int();assert E.eglInitialize(display,C.byref(a),C.byref(b))
assert E.eglBindAPI(0x30A2)
attrs=(C.c_int*7)(0x3033,1,0x3040,8,0x3024,8,0x3038)
cfg=C.c_void_p(); num=C.c_int(); assert E.eglChooseConfig(display,attrs,C.byref(cfg),1,C.byref(num)) and num.value
surf=E.eglCreatePbufferSurface(display,cfg,(C.c_int*5)(0x3057,1,0x3056,1,0x3038))
ctx=E.eglCreateContext(display,cfg,None,(C.c_int*7)(0x3098,4,0x30FB,3,0x30FD,1,0x3038))
assert ctx and E.eglMakeCurrent(display,surf,surf,ctx)
G=C.CDLL('libGL.so.1'); i=C.c_int; u=C.c_uint; ssize=C.c_ssize_t

def gl(name,ret,args):
    fn=getattr(G,name); fn.restype=ret; fn.argtypes=args; return fn
create=gl('glCreateShader',u,[u]); source=gl('glShaderSource',None,[u,i,C.POINTER(C.c_char_p),C.POINTER(i)])
compile_=gl('glCompileShader',None,[u]); getsh=gl('glGetShaderiv',None,[u,u,C.POINTER(i)])
getlog=gl('glGetShaderInfoLog',None,[u,i,C.POINTER(i),C.c_void_p])
newprog=gl('glCreateProgram',u,[]);attach=gl('glAttachShader',None,[u,u]);link=gl('glLinkProgram',None,[u]);getpr=gl('glGetProgramiv',None,[u,u,C.POINTER(i)])
use=gl('glUseProgram',None,[u]); loc=gl('glGetUniformLocation',i,[u,C.c_char_p]);u1i=gl('glUniform1i',None,[i,i]);u1v=gl('glUniform1uiv',None,[i,i,C.POINTER(u)])
genbuf=gl('glGenBuffers',None,[i,C.POINTER(u)]); bind=gl('glBindBuffer',None,[u,u]);bdata=gl('glBufferData',None,[u,ssize,C.c_void_p,u]);bbase=gl('glBindBufferBase',None,[u,u,u]);dispatch=gl('glDispatchCompute',None,[u,u,u]);barrier=gl('glMemoryBarrier',None,[u]);getsub=gl('glGetBufferSubData',None,[u,ssize,ssize,C.c_void_p]); err=gl('glGetError',u,[])
def buffer(slot,content):
    raw=C.create_string_buffer(content)
    b=u();genbuf(1,C.byref(b));bind(0x90D2,b);bdata(0x90D2,len(content),raw,0x88E8);bbase(0x90D2,slot,b)
    return b


def program(name, uniforms):
    code=(ROOT/'assets/vulkan_shaders'/name).read_bytes()
    code=re.sub(rb'layout\(push_constant\) uniform Params \{.*?\};',uniforms,code,flags=re.S)
    shader=create(0x91B9); src=C.c_char_p(code);source(shader,1,C.byref(src),None);compile_(shader)
    ok=i();getsh(shader,0x8B81,C.byref(ok))
    if not ok.value:
        log=C.create_string_buffer(8192);getlog(shader,len(log),None,log);raise RuntimeError(log.value.decode())
    p=newprog();attach(p,shader);link(p);getpr(p,0x8B82,C.byref(ok));assert ok.value
    return p

def read(b,n):
    a=(C.c_double*n)();bind(0x90D2,b);getsub(0x90D2,0,C.sizeof(a),a);return list(a)

def set_int(p,name,value): u1i(loc(p,name.encode()),value)

# Use production C++ export, actual CPU noise fields and actual height/smooth
# routines (extracted below) rather than a separate Python formula for expected values.
wg=(ROOT/'src/world/generation/World_Generator.cpp').read_text()
maths=wg[wg.index('double World_Generator::clamp01'):wg.index('uint64_t World_Generator::splitmix64')]
seeds=wg[wg.index('uint64_t World_Generator::splitmix64'):wg.index('double World_Generator::fbm2')]
fbm=wg[wg.index('double World_Generator::fbm2'):wg.index('double World_Generator::fbm3')]
height=wg[wg.index('double World_Generator::continental_elevation'):wg.index('// ---------------------------------------------------------------------------\n//  Кэш рельефа')]
export=wg[wg.index('bool World_Generator::export_gpu_climate_tables'):wg.index('bool World_Generator::export_gpu_climate_reference')]
cpp=r'''
#include "world/generation/Gpu_Climate_Data.h"
#include <algorithm>
#include <cassert>
#include <fstream>
#include <iostream>
#include <vector>
namespace Config {constexpr int world_min_y=-256,world_max_y=1024;}
constexpr int kSeaLevel=63;
class World_Generator {
public:
    struct Noise_Field {OpenSimplexEnv* env;OpenSimplexGradients* gradients;
        double noise2(double x,double z)const{return ::noise2(env,gradients,x,z);}};
    OpenSimplexEnv* m_noise_environment=initOpenSimplex();
    Noise_Field m_temperature,m_humidity,m_continental,m_erosion,m_weirdness,m_terrain,m_detail,m_mountain;
    explicit World_Generator(uint32_t seed) {auto fields=std::array{&m_temperature,&m_humidity,&m_continental,&m_erosion,&m_weirdness,&m_terrain,&m_detail,&m_mountain};
        for(size_t j=0;j<fields.size();++j)*fields[j]={m_noise_environment,newOpenSimplexGradients(m_noise_environment,derive_seed(seed,j+1))};}
    static double clamp01(double);static double smoothstep(double,double,double);static double normalize_noise(double);static double split_signed_noise(double);static double spread_noise(double);
    static uint64_t splitmix64(uint64_t);static uint32_t derive_seed(uint32_t,uint64_t);
    double fbm2(const Noise_Field&,double,double,int,double,double,double)const;
    double continental_elevation(double)const;double raw_surface_height(int,int,double,double)const;double raw_surface_height(int,int,double,double,double)const;
    bool export_gpu_climate_tables(Gpu_Climate_Tables&)const;
    Gpu_Climate_Dispatch::Raw raw(int x,int z)const {
        return {{fbm2(m_temperature,x,z,4,.00055,2,.5),fbm2(m_humidity,x,z,4,.00075,2,.5),fbm2(m_continental,x,z,5,.00022,2,.5),fbm2(m_erosion,x,z,4,.0018,2,.5),fbm2(m_weirdness,x,z,3,.0009,2,.5),fbm2(m_terrain,x,z,5,.0022,2,.5),fbm2(m_detail,x,z,3,.012,2,.5),fbm2(m_mountain,x,z,4,.00125,2,.5)}};
    }
    double h(int x,int z)const{auto r=raw(x,z);return raw_surface_height(x,z,split_signed_noise(r.value[2]),normalize_noise(r.value[3]),normalize_noise(r.value[7]));}
};
'''+maths+seeds+fbm+height+export+r'''
int main(int argc,char**argv){
    using D=Gpu_Climate_Dispatch; assert(argc==5);
    World_Generator g(std::stoul(argv[1]));int cx=std::stoi(argv[2]),cz=std::stoi(argv[3]);
    D::RawPush push;assert(D::make(cx,cz,push));assert(!D::make(INT32_MAX,0,push));assert(D::make(cx,cz,push));
    Gpu_Climate_Tables tab;assert(g.export_gpu_climate_tables(tab));
    assert(!Gpu_Climate_Tables::build(nullptr,{},tab));
    std::ofstream out(argv[4],std::ios::binary);auto write=[&](const auto& a){out.write(reinterpret_cast<const char*>(&a),sizeof(a));};
    write(tab.permutation);write(tab.gradient);write(tab.lattice);
    for(int z=0;z<33;++z)for(int x=0;x<33;++x)write(g.raw(push.origin_x+x,push.origin_z+z));
    std::array<D::Terrain,D::columns> ref{};
    for(int z=0;z<32;++z)for(int x=0;x<32;++x){int wx=push.origin_x+x,wz=push.origin_z+z;auto r=g.raw(wx,wz);double h=g.h(wx,wz);
        ref[z*32+x]={h,std::max(std::abs(g.h(wx+1,wz)-h),std::abs(g.h(wx,wz+1)-h)),g.spread_noise(g.normalize_noise(r.value[0])),g.spread_noise(g.normalize_noise(r.value[1])),g.split_signed_noise(r.value[2]),g.normalize_noise(r.value[3]),g.normalize_noise(r.value[4]),g.normalize_noise(r.value[7])};}
    write(ref);auto wrong=ref;assert(D::matches(ref,wrong));wrong[0].height+=1;assert(!D::matches(ref,wrong));wrong=ref;wrong[0].humidity=std::numeric_limits<double>::quiet_NaN();assert(!D::matches(ref,wrong));wrong=ref;wrong[0].height=63;ref[0].height=63-1e-12;assert(!D::matches(ref,wrong));assert(!D::matches(ref,std::span<const D::Terrain>{}));assert(!D::matches(ref,ref,1));
}
'''
def run_climate_tests(on_terrain=None):
    rawprog=program('worldgen_climate.comp',b'uniform int origin_x,origin_z;')
    terrainprog=program('worldgen_terrain.comp',b'uniform int min_y,max_y;')
    with tempfile.TemporaryDirectory() as d:
        d=pathlib.Path(d);(d/'test.cpp').write_text(cpp)
        subprocess.run(['cc','-O2','-c',str(SRC),'-o',str(d/'noise.o')],check=True)
        subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=undefined','-I'+str(ROOT/'src'),'-I'+str(SRC.parent),str(d/'test.cpp'),str(d/'noise.o'),'-o',str(d/'test')],check=True)
        for seed,cx,cz in [(1,0,0),(1,-1,0),(14594,-123,456),(4294967295,100123,-100019),(4202026,-3124999,3124998)]:
            subprocess.run([str(d/'test'),str(seed),str(cx),str(cz),str(d/'data')],check=True)
            data=(d/'data').read_bytes();offset=0
            def take(n):
                nonlocal offset
                v=data[offset:offset+n];offset+=n;assert len(v)==n;return v
            buffers=[buffer(0,take(8*2048*4)),buffer(1,take(8*2048*16)),buffer(2,take(32*32))]
            rawref=struct.unpack('<8712d',take(1089*64));terrainref=struct.unpack('<8192d',take(1024*64))
            sentinel=123456.0;guard=struct.pack('<8d',*([sentinel]*8));rawout=buffer(3,bytes(1089*64)+guard)
            use(rawprog);set_int(rawprog,'origin_x',cx*32);set_int(rawprog,'origin_z',cz*32)
            dispatch(19,1,1);barrier(0x2000|0x0200);assert err()==0
            rv=read(rawout,1090*8);assert rv[-8:]==[sentinel]*8
            assert all(math.isfinite(v) for v in rv);rawerr=max(abs(a-b) for a,b in zip(rv,rawref));assert rawerr<1e-9,rawerr
            bbase(0x90D2,0,rawout);tout=buffer(1,bytes(1024*64)+guard)
            use(terrainprog);set_int(terrainprog,'min_y',-256);set_int(terrainprog,'max_y',1024)
            dispatch(17,1,1);barrier(0x2000|0x0200);assert err()==0
            tv=read(tout,1025*8);assert tv[-8:]==[sentinel]*8
            assert all(math.isfinite(v) for v in tv);terrerr=max(abs(a-b) for a,b in zip(tv,terrainref));assert terrerr<1e-9,terrerr
            assert all(math.floor(a)==math.floor(b) for a,b in zip(tv[:8192:8],terrainref[::8]))
            if on_terrain is not None:
                on_terrain(seed,cx,cz,terrainref,tout)
            print(f'seed={seed} chunk=({cx},{cz}): raw max={rawerr:.3g}; terrain max={terrerr:.3g}; heights, guards PASS')
    print('43560 raw + 40960 terrain components; CPU export/guard UBSan; EGL shader execution PASS')

if __name__ == '__main__':
    run_climate_tests()
