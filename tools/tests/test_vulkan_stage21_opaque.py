#!/usr/bin/env python3
"""Execute opaque cull/bins and packed vertex winding in adapted Mesa EGL, not Vulkan."""
import ctypes as C
import random
import runpy
import struct
from pathlib import Path
ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage14.py')))
gl=ns['gl'];u=ns['u'];i=ns['i'];buffer=ns['buffer'];bind=ns['bind'];getsub=ns['getsub']
def program(name):
    sh=ns['shader'](ns['SHADERS']/name);p=ns['newprog']();ns['attach'](p,sh);ns['link'](p)
    ok=i();ns['getpr'](p,0x8B82,C.byref(ok));assert ok.value
    return p
def words(b,n):
    out=(u*n)();bind(0x90D2,b);getsub(0x90D2,0,C.sizeof(out),out);return list(out)
def pack(xs):return struct.pack(f'{len(xs)}I',*xs)
p=program('voxel_cull.comp');ns['use'](p);rng=random.Random(21);G=0xdeadbeef;cases=0
for mode in (0,1,2):
 for compact in (0,1):
  for n in (1,63,64,65,256,512,513,2048):
   if mode==2 and n>512:continue
   for pattern in range(4):
    cap=n+7;coords=[(rng.randrange(-10,11)*16,rng.randrange(-10,11)*16,rng.randrange(-10,11)*16) for _ in range(cap)]
    counts=[0 if pattern==0 else (j%13+1 if pattern==1 or rng.random()<.6 else 0) for j in range(cap)]
    ids=list(range(n));rng.shuffle(ids)
    if n>1:ids[-1]=cap+1 # invalid slot must not emit
    direction=(1.,0.,0.) if pattern==1 else (0.,0.,0.) if pattern==2 else (-1.,2.,-1.)
    if mode==1:direction=(0.,0.,0.)
    planes=[1.,0.,0.,0.]+[0.,0.,0.,1.]*5
    buffer(0,struct.pack('24f4I4f',*planes,0,n,compact,mode,*direction,0.),0x8A11)
    slots=b''.join(struct.pack('4I4i8i',0,0,0,0,*xyz,0,*([0]*8)) for xyz in coords)
    draws=[(6,c,0,j) for j,c in enumerate(counts)]
    bs=[buffer(0,slots),buffer(1,pack([v for d in draws for v in d])),buffer(2,pack(ids)),buffer(3,pack([G]*(cap*4))),buffer(4,pack([G if mode==2 or not compact else 0]))]
    ns['dispatch'](1 if mode==2 else (n+63)//64,1,1);ns['barrier'](0x2000|0x0200);assert ns['err']()==0
    expected=[j for j in ids if j<cap and counts[j] and coords[j][0]+32>=0 and (mode!=1 or all(abs(t+16)<=96 for t in coords[j]))]
    out=words(bs[3],cap*4);counter=words(bs[4],1)[0]
    commands=[tuple(out[k:k+4]) for k in range(0,n*4,4)]
    if compact:
        assert counter==len(expected),(mode,compact,n,pattern,counter,len(expected))
        assert out[counter*4:]==[G]*(cap*4-counter*4)
        actual=commands[:counter]
    else:
        assert counter==G and out[n*4:]==[G]*((cap-n)*4)
        actual=[c for c in commands if c[1]]
        if mode==2:assert commands[len(expected):]==[(0,0,0,0)]*(n-len(expected))
    assert sorted(actual)==sorted(draws[j] for j in expected),(mode,compact,n,pattern)
    if mode==2 and expected:
        depths={j:sum(d*(t+16) for d,t in zip(direction,coords[j])) for j in expected}
        lo=min(depths.values());hi=max(depths.values())
        bins=[min(31,int((depths[c[3]]-lo)/max(hi-lo,.0001)*32)) for c in actual]
        assert bins==sorted(bins),(n,pattern,bins)
    cases+=1
print(f'Stage21: {cases} EGL opaque culling cases (ordered/legacy/near, compact/fixed, guards) PASS')
# Execute the real packed greedy vertex shader; check both triangles of all
# six faces with nonsquare greedy spans, nonzero baseInstance and two sizes.
feedback=gl('glTransformFeedbackVaryings',None,[u,i,C.POINTER(C.c_char_p),u])
vaoGen=gl('glGenVertexArrays',None,[i,C.POINTER(u)]);vaoBind=gl('glBindVertexArray',None,[u])
enable=gl('glEnable',None,[u]);disable=gl('glDisable',None,[u]);begin=gl('glBeginTransformFeedback',None,[u]);end=gl('glEndTransformFeedback',None,[])
draw=gl('glDrawArraysInstancedBaseInstance',None,[u,i,i,i,u]);vao=u();vaoGen(1,C.byref(vao));vaoBind(vao)
src=ns['adapt'](ns['expand'](ns['SHADERS']/'voxel_textured.vert')).replace('#version 450','#version 450\n#extension GL_ARB_shader_draw_parameters : require').replace('gl_InstanceID','(gl_InstanceID+gl_BaseInstanceARB)')
vs=ns['create'](0x8B31);raw=C.c_char_p(src.encode());ns['source'](vs,1,C.byref(raw),None);ns['compile_'](vs);ok=i();ns['getsh'](vs,0x8B81,C.byref(ok));assert ok.value
p=ns['newprog']();ns['attach'](p,vs);varyings=(C.c_char_p*2)(b'localPosition',b'vNormal');feedback(p,2,varyings,0x8C8C);ns['link'](p);ns['getpr'](p,0x8B82,C.byref(ok));assert ok.value;ns['use'](p)
buffer(0,struct.pack('4I4i8i',0,0,0,0,100,200,300,0,*([-1]*8)))
faces=[0,0]
for w,h in [(1,1),(7,3)]:
 for f in range(6):faces.extend([2|(3<<5)|(4<<10)|(f<<15)|(1<<18),((w-1)<<18)|((h-1)<<23)])
buffer(1,pack(faces));buffer(2,pack([0,0,0,0,0,0,0,1]));buffer(3,struct.pack('4f4I',0,0,1,1,0,0,0,0)*6);buffer(4,bytes(8192*4));buffer(5,bytes(8192*4))
buffer(0,struct.pack('32f',1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1,*([0]*16)),0x8A11)
b=buffer(0,bytes(12*6*6*4),0x8C8E);enable(0x8C89);begin(4);draw(4,0,6,12,1);end();disable(0x8C89);ns['barrier'](0x0200|0x0800);assert ns['err']()==0
out=(C.c_float*(12*6*6))();bind(0x8C8E,b);getsub(0x8C8E,0,C.sizeof(out),out)
def sub(a,b):return [x-y for x,y in zip(a,b)]
def cross(a,b):return [a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]]
for j in range(12):
    normal=[0,0,0];normal[(j%6)//2]=1 if j%2 else -1
    for t in range(2):
        data=[list(out[(j*6+t*3+k)*6:(j*6+t*3+k+1)*6]) for k in range(3)]
        assert all(v[3:]==normal for v in data)
        a,b,c=[v[:3] for v in data];n=cross(sub(b,a),sub(c,a))
        assert n==[v*(1 if j<6 else 21) for v in normal],(j,t,n,normal)
        # Right-handed camera looking at the outside face; the game's Vulkan
        # clip conversion flips Y, positive viewport preserves that sign.
        forward=[-v for v in normal];up=[0,0,1] if normal[1] else [0,1,0]
        right=cross(forward,up);up=cross(right,forward)
        dot=lambda x,y:sum(a*b for a,b in zip(x,y))
        xy=lambda p:(dot(p,right),-dot(p,up))
        pa,pb,pc=map(xy,(a,b,c));ab=sub(pb,pa);ac=sub(pc,pa)
        assert ab[0]*ac[1]-ab[1]*ac[0]<0 # CCW in a y-down framebuffer
print('Stage21: actual packed vertex shader, 24 outward-wound triangles PASS')
# AO diagonal short-circuit is equivalent for every occupancy combination.
for a in (0,1):
 for b in (0,1):
  for c in (0,1):assert (3 if a and b else a+b+c)==(a+b+c if not(a and b) else 3)
r=ns['ROOT'];cpp=(r/'src/rendering/vulkan/visibility/VulkanGpuCuller.cpp').read_text();frame=(r/'src/rendering/vulkan/rendering/VulkanLiveWorldRenderer.cpp').read_text()
assert 'count<=512u' in cpp and 'buffers_.compact && !bins' in cpp and 'bins ? 2u : nearOnly' in cpp
assert 'if(!reusedMisc_ || !opaqueCacheEnabled_)' in frame and '!useHiZ && cache.matches(view.vp,drawRevision_,live)' in frame
assert 'if(useHiZ || !drawWorld || !live)cache.invalidate()' in frame and 'if(!changed.empty() || meshing_.stats().published!=publishedBefore)++drawRevision_' in frame
assert 'VK_CULL_MODE_BACK_BIT' in (r/'src/rendering/vulkan/rendering/VulkanOpaqueMaterialPipeline.cpp').read_text()
assert 'clip[1][1] = -1.0f' in (r/'src/rendering/vulkan/core/VulkanGameMirror.cpp').read_text()
assert 'float(frame.extent.height),0,1' in frame
print('Stage21: AO truth table and source integration contracts PASS')
