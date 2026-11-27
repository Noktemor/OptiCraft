#!/usr/bin/env python3
"""Regression for actual Vulkan misc Count/Emit and geometry UV contracts.

Uses Mesa/EGL adapted GLSL and shader-source geometry invariants, not native
Vulkan execution. The river test exercises the production compute shaders.
"""
import runpy
from pathlib import Path
import struct

root=Path(__file__).resolve().parents[2]
ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage23_voxel_pages.py')))
N=32768

def idx(x,y,z):return (y*32+z)*32+x

def place(raw,x,y,z,block,meta=0,slot=1):
    i=idx(x,y,z)
    words=raw[0][slot]
    shift=(i&1)*16
    words[i//2]=(words[i//2]&~(65535<<shift))|(block<<shift)
    m=raw[1][slot]
    shift=(i&3)*8
    m[i//4]=(m[i//4]&~(255<<shift))|(meta<<shift)

def quads(raw):
    out=ns['run'](raw,True,0,True)
    ans={}
    for a in out:
        slot,block,index,desc,blo,bhi,packed0,packed1=a
        if block!=4:continue
        face=desc&15
        h=(packed0&65535,packed0>>16,packed1&65535,packed1>>16)
        ans[(index,face)]=h
    return ans

raw=ns['fixture'](2)
raw[0]=[[0]*16384 for _ in range(3)]
raw[1]=[[0]*8192 for _ in range(3)]
# Two water ribbons across a one-block river drop. All generated river water
# has metadata 0, so the old max-height rule made this a sharp vertical step.
for z in range(9,13):
    for x in range(6,11):place(raw,x,10,z,4)
    for x in range(11,17):place(raw,x,9,z,4)
# Same-Y liquid states: corner averages must exactly match across the edge.
for z in range(18,22):
    place(raw,6,5,z,4,0)
    place(raw,7,5,z,4,3)
    place(raw,8,5,z,4,6)
q=quads(raw)
river=q[(idx(10,10,10),2)]
assert 50000<river[0]<65535 and river[0]==river[2],river
assert 12000<river[1]<river[0] and river[1]==river[3],river
assert q[(idx(9,10,10),2)][1]==river[0], 'Upper river cells share physical corners'
assert q[(idx(8,10,10),2)][1]==65535, 'Approach starts two cells before the drop'
for z in range(19,21):
    a=q[(idx(6,5,z),2)]
    b=q[(idx(7,5,z),2)]
    c=q[(idx(8,5,z),2)]
    assert (a[1],a[3])==(b[0],b[2]),(a,b)
    assert (b[1],b[3])==(c[0],c[2]),(b,c)
    assert 65535>a[1]>b[1]>c[1]>0,(a,b,c)
    # Faces between two same-ID water voxels are absent, because the
    # shared top vertices are identical (no overlapping vertical walls).
    assert (idx(6,5,z),0) not in q
    assert (idx(7,5,z),1) not in q
print(f'Stage153 fluid: {len(q)} production quads, river slope {river}, '
      'flowing-level continuity and no internal walls PASS')

# Independently mesh the two sides of an X chunk boundary (31 -> 0), while
# retaining the other chunk as a read-only neighbour. Both GPUs must produce
# exactly the same shared upper-edge vertex heights.
edge=ns['fixture'](2)
edge[0]=[[0]*16384 for _ in range(3)]
edge[1]=[[0]*8192 for _ in range(3)]
for z in range(8,14):
    for x in (29,30,31):place(edge,x,6,z,4,0,slot=1)
    for x in (0,1,2):place(edge,x,6,z,4,4,slot=2)
first=quads(edge)
left=first[(idx(31,6,10),2)]
edge[0][1],edge[0][2]=edge[0][2],edge[0][1]
edge[1][1],edge[1][2]=edge[1][2],edge[1][1]
second=quads(edge)
right=second[(idx(0,6,10),2)]
assert (left[1],left[3])==(right[0],right[2]),(left,right)
print(f'Stage153 boundary: identical liquid edge heights across independent '
      f'X chunk meshes: {left} vs {right} PASS')

shore=ns['fixture'](2)
shore[0]=[[0]*16384 for _ in range(3)]
shore[1]=[[0]*8192 for _ in range(3)]
for z in range(9,13):
    for x in range(6,11):place(shore,x,10,z,4)
    place(shore,11,10,z,1)  # solid grass/dirt bank
    place(shore,12,9,z,4)   # disconnected lower water beyond the bank
shore_mesh=quads(shore)
assert shore_mesh[(idx(10,10,10),2)]==(65535,65535,65535,65535)
print('Stage153 shore: solid bank blocks disconnected two-cell water influence PASS')

# Geometry orientation: +X and -Z were reading U from vertical Y; correct
# faces must map atlas U to horizontal width and atlas V to world Y.
opaque=(root/'assets/vulkan_shaders/voxel_textured.vert').read_text()
misc=(root/'assets/vulkan_shaders/voxel_misc.vert').read_text()
for s in ('offset=vec3(1,uv.y,runLength-uv.x)',
          'offset=vec3(runLength-uv.x,uv.y,0)',
          'if(face==3u)uv*=vec2(runHeight,runLength);'):
    assert s in opaque,s
for s in ('face==0u)      p=vec3(high.x,mix(low.y,high.y,uv.y)',
          'face==1u) p=vec3(low.x,mix(low.y,high.y,uv.y)',
          'face==4u) p=vec3(mix(low.x,high.x,uv.x),mix(low.y,high.y,uv.y)',
          'uint c=uint(p.x>=0.5)+2u*uint(p.z>=0.5);'):
    assert s in misc,s
print('Stage153 UV/height basis: all cardinal faces horizontal U / vertical V, '
      'four liquid heights read in world X/Z order PASS')

# An actual Mesa GPU vertex test: output positions and UVs from the production
# vertex shaders, not a Python recreation of the vertex geometry formula.
import ctypes as C
import math
G=ns['gl'];U=ns['u'];I=ns['i']
transform=G('glTransformFeedbackVaryings',None,[U,I,C.POINTER(C.c_char_p),U])
begin=G('glBeginTransformFeedback',None,[U]);end=G('glEndTransformFeedback',None,[])
draw=G('glDrawArraysInstanced',None,[U,I,I,I]);enable=G('glEnable',None,[U]);disable=G('glDisable',None,[U])
getpr=ns['getpr'];newprog=ns['newprog'];attach=ns['attach'];link=ns['link'];use=ns['use']
def vertex_program(filename,uv_name):
    p=newprog();attach(p,ns['shader'](ns['SHADERS']/filename))
    varyings=(C.c_char_p*2)(b'worldPosition',uv_name)
    transform(p,2,varyings,0x8C8C)
    link(p);ok=I();getpr(p,0x8B82,C.byref(ok));assert ok.value,filename
    return p

def view():
    return struct.pack('16f',1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1)+bytes(64)

def read_verts(program,instances):
    use(program)
    b=ns['buffer'](0,bytes(instances*6*20),0x8C8E)
    enable(0x8C89);begin(4);draw(4,0,6,instances);end();disable(0x8C89)
    ns['barrier'](0x2000|0x0800)
    assert ns['err']()==0
    out=(C.c_float*(instances*6*5))()
    ns['bind'](0x90D2,b);ns['getsub'](0x90D2,0,C.sizeof(out),out)
    return [[tuple(out[(f*6+j)*5:(f*6+j+1)*5]) for j in range(6)] for f in range(instances)]

ns['buffer'](0,view(),0x8A11)
# Six visible opaque planes, with a 3-wide by 2-high greedy run. This case
# catches accidentally turning face +X/-Z into 2-wide by 3-high geometry.
faces=[]
for f in range(6):
    packed=(7|(3<<5)|(8<<10)|(f<<15)|(1<<18))
    faces.extend([packed,((3-1)<<18)|((2-1)<<23)])
ns['buffer'](0,struct.pack('4I12i',*([0]*8),*([-1]*8)))
ns['buffer'](1,struct.pack('12I',*faces))
ns['buffer'](2,struct.pack('8I',*([0]*4),0,0,0,1))
ns['buffer'](3,struct.pack('4f4I',0,0,1,1,0,0,0,0)*6)
ns['buffer'](4,bytes(32768))
ns['buffer'](5,bytes(32768))
ns['buffer'](6,bytes(65536))
ov=vertex_program('voxel_textured.vert',b'vTileUv')
positions=read_verts(ov,6)
checks=0
for face,verts in enumerate(positions):
    for x,y,z,uu,vv in verts:
        if face in (0,1,4,5):
            assert abs((y-3)-vv)<1e-5,(face,x,y,z,uu,vv)
            if face==0:assert abs(z-8-uu)<1e-5
            if face==1:assert abs(z-8-(3-uu))<1e-5
            if face==4:assert abs(x-7-(3-uu))<1e-5
            if face==5:assert abs(x-7-uu)<1e-5
        checks+=1
    xs=[t[0] for t in verts];ys=[t[1] for t in verts];zs=[t[2] for t in verts]
    if face<2:
        assert max(zs)-min(zs)==3 and max(ys)-min(ys)==2
    elif face<4:
        assert max(xs)-min(xs)==3 and max(zs)-min(zs)==2
    else:
        assert max(xs)-min(xs)==3 and max(ys)-min(ys)==2
print(f'Stage153 opaque vertex GPU: {checks} vertex positions + UV, six faces and 3x2 greedy spans PASS')

# Misc GPU geometry: emit different heights in every corner, verify that top
# and side vertices use the *physical* X/Z corner even when U is reversed.
rec=[]
H=(40000,55000,30000,46000)
full=64|(64<<7)|(64<<14)
for f in range(6):
    rec.extend((0,4,idx(7,3,8),f|(8<<16),0,full,H[0]|(H[1]<<16),H[2]|(H[3]<<16)))
ns['buffer'](0,struct.pack('4I20i',*([0]*8),*([-1]*16)))
mat=[0]*20
mat[4*4:4*4+4]=[0,0,0,8|256]
ns['buffer'](3,struct.pack('20I',*mat))
ns['buffer'](7,struct.pack(f'{len(rec)}I',*rec))
ns['buffer'](9,struct.pack('4f4I',0,0,1,1,0,0,0,0)*6)
ns['buffer'](10,bytes(32768))
ns['buffer'](24,bytes(24))
mv=vertex_program('voxel_misc.vert',b'texCoord')
verts=read_verts(mv,6)
checked=0
for f,faceverts in enumerate(verts):
    for x,y,z,uu,vv in faceverts:
        # On the top and side-top corners the selected height depends only
        # on x/z. Neither the visible direction nor the atlas can rotate it.
        if f==2 or (f in (0,1,4,5) and y>3.01):
            c=int(x-7>.5)+2*int(z-8>.5)
            expected_y=3+H[c]/65535
            assert abs(y-expected_y)<2e-5,(f,x,y,z,expected_y)
        if f in (0,1,4,5):
            assert abs(vv-(1.0-(y-3)))<2e-5,(f,uu,vv,y)
            if f==0:assert abs(z-8-(1-uu))<2e-5
            if f==1:assert abs(z-8-uu)<2e-5
            if f==4:assert abs(x-7-uu)<2e-5
            if f==5:assert abs(x-7-(1-uu))<2e-5
        checked+=1
print(f'Stage153 misc liquid vertex GPU: {checked} vertices, independent corner '
      'heights and correct texture V on sloping side faces PASS')
