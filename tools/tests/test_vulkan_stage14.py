#!/usr/bin/env python3
"""Optional EGL syntax smoke test of Vulkan GLSL adapted to OpenGL, not SPIR-V validation."""
import ctypes as C
import pathlib
import re
import struct
ROOT=pathlib.Path(__file__).resolve().parents[2]
SHADERS=ROOT/'assets/vulkan_shaders'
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

def expand(path):
    src=path.read_text()
    return re.sub(r'^#include "([^"]+)"',lambda m:expand(path.parent/m[1]),src,flags=re.M)
def adapt(src):
    src=re.sub(r'^#extension GL_GOOGLE_include_directive.*$', '',src,flags=re.M)
    # Expand Vulkan descriptor-set aliases used by common GLSL includes.
    scene_set=re.search(r'^#define SCENE_LIGHT_SET\s+(\d+)',src,flags=re.M)
    if scene_set:src=src.replace('set=SCENE_LIGHT_SET','set='+scene_set[1])
    src=re.sub(r'set\s*=\s*(\d+)\s*,\s*binding\s*=\s*(\d+)',lambda m:'binding='+str(int(m[1])*12+int(m[2])),src)
    src=re.sub(r'layout\(push_constant\)', 'layout(std140,binding=0)',src)
    src=re.sub(r'layout\(constant_id\s*=\s*\d+\)\s*','',src)
    return src.replace('gl_VertexIndex','gl_VertexID').replace('gl_InstanceIndex','gl_InstanceID')
def shader(path):
    text=expand(path)
    if path.name=='worldgen_material.comp':
        text=re.sub(r'layout\(push_constant, std430\) uniform Params \{.*?\};', 'uniform int uChunkX,uChunkZ,uChunkCount,uWorldMinY,uWorldMaxY; uniform uint uBlocks[10]; uniform uint uCertify; uniform uint uWorldSeed; uniform uint uGenerationAlgorithm;',text,flags=re.S)
    else:text=adapt(text)
    sh=create({'.comp':0x91B9,'.vert':0x8B31,'.frag':0x8B30}[path.suffix]); raw=C.c_char_p(text.encode());source(sh,1,C.byref(raw),None);compile_(sh)
    ok=i();getsh(sh,0x8B81,C.byref(ok))
    if not ok.value:
        buf=C.create_string_buffer(16384);getlog(sh,len(buf),None,buf);raise RuntimeError(path.name+': '+buf.value.decode())
    print('Adapted GLSL compile PASS:',path.name)
    return sh
for name in ['voxel_alpha_sort.comp','voxel_hiz.comp','voxel_count.comp','voxel_emit.comp','voxel_textured.vert','voxel_textured.frag','voxel_misc.vert','voxel_misc.frag','entity.frag','item.frag','worldgen_material.comp']:
    shader(SHADERS/name)

# Execute adapted alpha compute on the EGL driver, including the >1024 bucket path.
import random
rng=random.Random(14)
sh=shader(SHADERS/'voxel_alpha_sort.comp'); prog=newprog();attach(prog,sh);link(prog);ok=i();getpr(prog,0x8B82,C.byref(ok));assert ok.value
use(prog)
def buffer(slot,content,target=0x90D2):
    b=u();genbuf(1,C.byref(b));bind(target,b);raw=C.create_string_buffer(content);bdata(target,len(content),raw,0x88E8);bbase(target,slot,b);return b
buffer(0,struct.pack('4f',1,0,0,1),0x8A11)
for n in [0,1,63,256,1024,2048]:
    cells=[rng.randrange(32768) for _ in range(n)]
    ids=[rng.randrange(1,3) for _ in range(n)] if n<2048 else [2]*n
    quads=b''.join(struct.pack('8I',0,mat,cell,6,0,0,0,0) for cell,mat in zip(cells,ids))
    bs=[buffer(0,struct.pack('4I',6,n,0,0)),buffer(1,quads or bytes(32)),buffer(2,struct.pack('12I',0,0,0,0,0,0,0,0,0,0,0,128)),buffer(3,bytes(32)),buffer(4,bytes(max(4,n*4)))]
    dispatch(1,1,1);barrier(0x2000|0x0200);assert err()==0
    cmd=(u*4)();bind(0x90D2,bs[3]);getsub(0x90D2,0,16,cmd)
    expected=[j for j in range(n) if ids[j]==2];assert cmd[1]==len(expected),(n,list(cmd))
    if expected:
        out=(u*len(expected))();bind(0x90D2,bs[4]);getsub(0x90D2,0,C.sizeof(out),out)
        assert sorted(out)==expected
        key=lambda j:(cells[j]&31)+.5
        if len(expected)<=1024:assert list(out)==sorted(expected,key=lambda j:(-key(j),j))
        else:
            bins=[min(31,int(key(j)/34*32)) for j in out];assert bins==sorted(bins,reverse=True)
    print('Adapted alpha compute PASS:',n,'quads')
