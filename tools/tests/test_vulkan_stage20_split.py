#!/usr/bin/env python3
"""Execute frame draw-list partition in Mesa EGL (adapted GLSL, not Vulkan)."""
import ctypes as C
from pathlib import Path
import random
import runpy
import struct
ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage14.py')))
sh=ns['shader'](ns['SHADERS']/'voxel_alpha_sort.comp')
prog=ns['newprog']();ns['attach'](prog,sh);ns['link'](prog)
ok=ns['i']();ns['getpr'](prog,0x8B82,C.byref(ok));assert ok.value
ns['use'](prog)
buffer=ns['buffer'];bind=ns['bind'];getsub=ns['getsub'];u=ns['u']
GUARD=0xdeadbeef
rng=random.Random(20)
def read_words(buf,n):
    out=(u*n)();bind(0x90D2,buf);getsub(0x90D2,0,C.sizeof(out),out);return list(out)
def packed(values):return struct.pack(f'{len(values)}I',*values)
# Vary resident capacity independently from dispatch count; use sparse, shuffled
# arena ranges, empty commands (including Hi-Z-style count=0), mixed/pure chunks,
# exact and binned sorting, nonzero firstInstance, and untouched guard intervals.
cases=0
for split in (0,1):
 for direction in (-1,0,1):
  for scenario in range(8):
    patterns=[(0,0),(1,0),(0,1),(1,1),(63,1),(1,63),(1024,17),(1025,31),(0,2048),(2048,0)]
    if scenario==1:patterns=[(0,0)]*3
    if scenario==2:patterns=[(1,0)]*5
    if scenario==3:patterns=[(0,1)]*5
    if scenario==4:patterns=[(1,1),(4,7),(0,0)]
    if scenario==5:patterns=[(1023,3),(1024,4),(1025,5)]
    if scenario==6:patterns=[(0,0),(700,700),(2048,2048)]
    if scenario==7:patterns=[(rng.randrange(0,70),rng.randrange(0,70)) for _ in range(30)]
    live=len(patterns);capacity=live+7
    commands=[(0,0,0,0)]*capacity
    geom=[(0,0,0,0,0,0,0,0)]*9;expected={};jobs=list(range(live));rng.shuffle(jobs)
    for j in jobs:
        cut,alpha=patterns[j];n=cut+alpha
        base=len(geom);ids=[1]*cut+[2]*alpha;rng.shuffle(ids)
        cells=[rng.randrange(32768) for _ in ids]
        geom.extend((0,mat,cell,6,0,0,0,0) for mat,cell in zip(ids,cells))
        geom.extend([(0,0,0,0,0,0,0,0)]*5)
        commands[j]=(6,n,0,base);expected[j]=(base,ids,cells)
    buffer(0,struct.pack('4f',direction,0,0,split),0x8A11)
    bs=[buffer(0,packed([v for c in commands for v in c])),buffer(1,packed([v for q in geom for v in q])),buffer(2,packed([0]*11+[128])),buffer(3,packed([GUARD]*(capacity*8+8))),buffer(4,packed([GUARD]*len(geom)))]
    ns['dispatch'](live,1,1);ns['barrier'](0x2000|0x0200);assert ns['err']()==0
    out=read_words(bs[3],capacity*8+8);order=read_words(bs[4],len(geom));written=set()
    for j,(base,ids,cells) in expected.items():
        alpha=[base+i for i,m in enumerate(ids) if m==2];cut=[base+i for i,m in enumerate(ids) if m==1]
        a=out[j*4:j*4+4];djob=capacity+(live-1-j if split else j);d=out[djob*4:djob*4+4]
        if not ids:
            assert a==d==[0]*4
            continue
        assert a==[6,len(alpha),0,base],(split,j,a)
        if not split or not alpha:assert d==list(commands[j]),(split,j,d)
        elif not cut:assert d==[0]*4
        else:
            assert d==[6,len(cut),6,base+len(alpha)],(split,j,d)
            assert sorted(order[d[3]:d[3]+d[1]])==cut
            written.update(range(d[3],d[3]+d[1]))
        actual=order[base:base+len(alpha)];assert sorted(actual)==alpha
        key=lambda idx:direction*((cells[idx-base]&31)+.5)
        if len(alpha)<=1024:assert actual==sorted(alpha,key=lambda idx:(-key(idx),idx))
        else:
            lo=min(direction,0)*34;hi=max(direction,0)*34
            bins=[min(31,int(max(0,min(1,(key(idx)-lo)/max(hi-lo,.0001)))*32)) for idx in actual]
            assert bins==sorted(bins,reverse=True)
        written.update(range(base,base+len(alpha)))
    assert all(v==GUARD for k,v in enumerate(order) if k not in written)
    assert all(v==GUARD for v in out[live*4:capacity*4]+out[(capacity+live)*4:])
    cases+=1
# Structural contracts: unchanged capacity of geometry index buffer, no new
# storage descriptor, and split is recorded after Hi-Z before both draw lists.
r=ns['ROOT'];cpp=(r/'src/rendering/vulkan/visibility/VulkanAlphaSort.cpp').read_text();frame=(r/'src/rendering/vulkan/rendering/VulkanLiveWorldRenderer.cpp').read_text();vert=(r/'assets/vulkan_shaders/voxel_misc.vert').read_text()
assert 'commandBytes*2' in cpp and 'quadBytes/8' in cpp and 'f.commands.size()' in cpp
assert 'VK_ACCESS_INDIRECT_COMMAND_READ_BIT' in cpp and 'VK_PIPELINE_STAGE_VERTEX_SHADER_BIT' in cpp
assert 'OPTICRAFT_VULKAN_SPLIT_MISC' in cpp and 'params[3]=splitCutout_?1.0f:0.0f' in cpp
assert frame.index('hiz_.record(runtime,frame,view,live);')<frame.index('sortAlpha();',frame.index('hiz_.record(runtime,frame,view,live);'))<frame.index('runtime.resumeColorPass(frame)')
assert 'alphaSort_.depthCommandOffset(frame.frameSlot),live,false' in frame
assert 'alphaSort_.commands(frame.frameSlot),0,live,true' in frame
assert 'CORNERS[indexedDepth?vertex-6u:vertex]' in vert
print(f'Stage20: {cases} multi-command EGL dispatches, both modes, exact/binned ordering, disjoint ranges and guards PASS')

# Execute the actual adapted vertex shader via transform feedback. OpenGL's
# gl_InstanceID excludes baseInstance, unlike Vulkan gl_InstanceIndex, so use
# ARB_shader_draw_parameters to reproduce Vulkan's vertex-pulling semantics.
gl=ns['gl'];i=ns['i'];G=ns['G'];ssize=ns['ssize']
feedbackVaryings=gl('glTransformFeedbackVaryings',None,[u,i,C.POINTER(C.c_char_p),u])
vaoGen=gl('glGenVertexArrays',None,[i,C.POINTER(u)]);vaoBind=gl('glBindVertexArray',None,[u])
enable=gl('glEnable',None,[u]);disable=gl('glDisable',None,[u])
begin=gl('glBeginTransformFeedback',None,[u]);end=gl('glEndTransformFeedback',None,[])
draw=gl('glDrawArraysInstancedBaseInstance',None,[u,i,i,i,u])
vao=u();vaoGen(1,C.byref(vao));vaoBind(vao)
# Three quads in one chunk: depth, blended, depth. Nonzero arena indices and
# a nonidentity permutation make a mistaken direct path visible in the output.
for slot,data in [(2,struct.pack('4I20i',0,0,0,0,100,200,300,0,*([0]*16))),
                  (3,packed([0,6,0,0,0,6,0,0,0,6,0,128])),
                  (7,packed([v for m,cell in [(1,2),(2,5),(1,9)] for v in (0,m,cell,6,0,0,0,0)])),
                  (9,struct.pack('4f4I',0,0,1,1,0,0,0,0)*6),
                  (10,bytes(8192*4)),(24,packed([1,2,0]))]:
    buffer(slot,data)
buffer(0,struct.pack('32f',1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1,*([0]*16)),0x8A11)
programs=[]
for alpha_pass in (0,1):
    src=ns['adapt'](ns['expand'](ns['SHADERS']/'voxel_misc.vert'))
    src=src.replace('#version 450','#version 450\n#extension GL_ARB_shader_draw_parameters : require')
    src=src.replace('gl_InstanceID','(gl_InstanceID+gl_BaseInstanceARB)').replace('const int ALPHA_PASS=0;',f'const int ALPHA_PASS={alpha_pass};')
    vs=ns['create'](0x8B31);raw=C.c_char_p(src.encode());ns['source'](vs,1,C.byref(raw),None);ns['compile_'](vs)
    ok=i();ns['getsh'](vs,0x8B81,C.byref(ok));assert ok.value
    p=ns['newprog']();ns['attach'](p,vs)
    varyings=(C.c_char_p*2)(b'worldPosition',b'texCoord');feedbackVaryings(p,2,varyings,0x8C8C)
    ns['link'](p);ns['getpr'](p,0x8B82,C.byref(ok));assert ok.value
    programs.append(p)
def capture(pass_id,first,instances,base):
    ns['use'](programs[pass_id]);n=instances*6*5
    b=buffer(0,bytes(n*4),0x8C8E)
    enable(0x8C89);begin(4);draw(4,first,6,instances,base);end();disable(0x8C89)
    ns['barrier'](0x0200|0x0800);assert ns['err']()==0
    out=(C.c_float*n)();bind(0x8C8E,b);getsub(0x8C8E,0,C.sizeof(out),out)
    return list(out)
a=capture(0,0,1,2);b=capture(0,0,1,0)
assert a[:3]==[109,200,300] and b[:3]==[102,200,300]
assert capture(0,6,2,1)==a+b # mixed depth: firstVertex=6, permutation base=1
assert capture(1,0,1,0)[:3]==[105,200,300] # alpha: permutation base=0
print('Stage20: actual adapted vertex transform feedback direct/indexed depth and alpha PASS')
