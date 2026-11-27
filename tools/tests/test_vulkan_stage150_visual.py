#!/usr/bin/env python3
"""Actual adapted GLSL tests of cubic foliage and smooth light (Mesa/EGL, not Vulkan)."""
import ctypes as C
import runpy,struct,math
from pathlib import Path
ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage23_voxel_pages.py')))
# Production Count/Emit: a cube has 6 faces, crossed plants have 2, and same
# foliage IDs suppress their shared faces. Verify the actual packed face IDs.
raw=ns['fixture'](0)
raw[0][1]=[0]*16384;raw[0][2]=[0]*16384
raw[1]=[[0]*8192 for _ in range(3)]
def put(x,y,z,id):
    idx=(y*32+z)*32+x;raw[0][1][idx//2]|=id<<((idx%2)*16)
put(5,5,5,2);put(6,5,5,2);put(10,10,10,3);put(15,15,15,4)
quads=ns['run'](raw,True,0,True)
assert len(quads)==18,len(quads)
assert sorted(q[3]&15 for q in quads if q[1]==2)==[0,1,2,2,3,3,4,4,5,5]
assert sorted(q[3]&15 for q in quads if q[1]==3)==[6,7]
assert sorted(q[3]&15 for q in quads if q[1]==4)==list(range(6))
print('Stage150: actual mesh emits cubic leaves, crossed flora and liquid correctly')
# Exercise the exact smoothFaceLight body using a compute wrapper; compare
# nine samples across an intra-chunk boundary and two chunk edges to a
# separately computed corner average. No graphics rasterization is claimed.
root=ns['SHADERS'];gl=ns['gl'];u=ns['u'];i=ns['i'];buffer=ns['buffer'];read=ns['read']
sh=ns['shader'];newprog=ns['newprog'];attach=ns['attach'];link=ns['link'];getpr=ns['getpr'];use=ns['use']
for name in ('voxel_textured','voxel_misc'):
    prog=newprog();attach(prog,sh(root/(name+'.vert')));attach(prog,sh(root/(name+'.frag')));link(prog);ok=i();getpr(prog,0x8B82,C.byref(ok));assert ok.value,name
print('Stage150: both graphics shader pairs link')
src=(root/'voxel_textured.frag').read_text();addr=(root/'voxel_address.glsl').read_text()
# extract declarations and production functions; replace only the shader I/O.
body=src[src.index('struct ChunkSlot'):src.index('void lodSurface')]+src[src.index('uint sampleLight'):src.index('layout(push_constant)')]
body=ns['ns']['adapt'](body)
code='''#version 450
layout(local_size_x=1) in;
vec3 localPosition,vNormal;uint chunkSlot;
'''+addr+'\n'+body+'''
layout(std430,binding=11) readonly buffer Cases {vec4 cases[];};
layout(std430,binding=12) writeonly buffer Output {vec4 results[];};
void main(){uint k=gl_GlobalInvocationID.x;vec4 a=cases[k*2u],b=cases[k*2u+1u];localPosition=a.xyz;chunkSlot=uint(a.w);vNormal=b.xyz;vec2 light=vec2(0.2,0.4);float ao;smoothFaceLight(b.w,light,ao);results[k]=vec4(light,ao,0);}
'''
create=gl('glCreateShader',u,[u]);source=gl('glShaderSource',None,[u,i,C.POINTER(C.c_char_p),C.POINTER(i)]);compile_=gl('glCompileShader',None,[u]);getsh=gl('glGetShaderiv',None,[u,u,C.POINTER(i)]);getlog=gl('glGetShaderInfoLog',None,[u,i,C.POINTER(i),C.c_void_p]);shader=create(0x91B9);rawcode=C.c_char_p(code.encode());source(shader,1,C.byref(rawcode),None);compile_(shader);ok=i();getsh(shader,0x8B81,C.byref(ok));
if not ok.value:
    log=C.create_string_buffer(8192);getlog(shader,len(log),None,log);raise RuntimeError(log.value)
p=newprog();attach(p,shader);link(p);getpr(p,0x8B82,C.byref(ok));assert ok.value;use(p)
# Four slots covering x/z=0..63, y=0..31. Use real slot links.
slots=[];blocks=[];lights=[]
def value(x,y,z):
    return (1 if (x+3*z+5*y)%11==0 else 0, ((x+2*z+3*y)%16), ((2*x+z+y)%16))
for j in range(4):
    sx,sz=j%2,j//2
    links=[j-1 if sx else -1,j+1 if sx==0 else -1,-1,-1,j-2 if sz else -1,j+2 if sz==0 else -1]
    slots.append(struct.pack('4I12i',j*16384,0,0,0,sx*32,0,sz*32,32,*links,0,j*8192))
    for y in range(32):
        for z in range(32):
            for x in range(32):
                b,s,l=value(x+sx*32,y,z+sz*32);blocks.append(b);lights.append(s*16+l)
buffer(0,b''.join(slots));buffer(2,struct.pack('8I',0,0,0,0,0,0,0,33));buffer(6,struct.pack(f'{len(blocks)}H',*blocks));buffer(5,bytes(lights))
cases=[];expected=[]
def mix(a,b,t):return a+(b-a)*t
for x,z in [(5,5),(31,31),(32,32),(0,0),(63,63)]:
    slot=x//32+2*(z//32)
    for fx,fz in [(0.01,0.01),(.25,.75),(.5,.5),(.99,.99)]:
        # top-facing plane, at y=5, source cell y=4 and front y=5.
        for dist in [5.,26.,40.]:
            cases.extend([x%32+fx,5.,z%32+fz,float(slot),0.,1.,0.,dist]);corners=[]
            # Shader's u=Z and v=X for Y-axis face.
            for dx in [-1,1]:
                for dz in [-1,1]:
                    points=[(x,z),(x,z+dz),(x+dx,z),(x+dx,z+dz)]
                    samples=[value(a,5,b) if 0<=a<64 and 0<=b<64 else None for a,b in points];good=[v for v in samples if v is not None and v[0]==0];opaque=[v is not None and v[0]!=0 for v in samples]
                    sky=sum(v[1] for v in good)/15/len(good) if good else .2;block=sum(v[2] for v in good)/15/len(good) if good else .4
                    level=0 if opaque[1] and opaque[2] else 3-sum(opaque[1:]);corners.append((sky,block,.45+.55*level/3))
            fade=1. if dist<20 else 0. if dist>=32 else .5
            expected.append(tuple(mix(base,mix(mix(corners[0][k],corners[1][k],fz),mix(corners[2][k],corners[3][k],fz),fx),fade) for k,base in enumerate([.2,.4,1.])))
buffer(11,struct.pack(f'{len(cases)}f',*cases));out=buffer(12,bytes(len(expected)*16));ns['dispatch'](len(expected),1,1);ns['barrier'](0x2000|0x0200);assert ns['err']()==0
actual=struct.unpack(f'{len(expected)*4}f',struct.pack(f'{len(expected)*4}I',*read(out,len(expected)*4)))
for idx,e in enumerate(expected):
    assert all(abs(a-b)<2e-5 for a,b in zip(actual[idx*4:idx*4+3],e)),(idx,e,actual[idx*4:idx*4+3])
print(f'Stage150: {len(expected)} shader light/AO cases match independent reference, including chunk corners and distance fade')
