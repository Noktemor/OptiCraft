#!/usr/bin/env python3
"""Actual Count/Emit and cache copy in adapted Mesa EGL; not Vulkan validation.
Compare full face coverage and representative metadata addresses with a CPU
virtual-occupancy reference, including exact cross-LOD borders and cave paths.
"""
import ctypes as C
from pathlib import Path
import random
import runpy
import struct

ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage16_mesher.py')))
for k in ('program','buffer','use','bind','getsub','dispatch','barrier','err','u','V','FLAGS','exact','zero','light','missing','idx','pos','D'):
    globals()[k]=ns[k]
count,emit=ns['count'],ns['emit']
GUARD=0x5a5a5a5a
LOD2=512
material=[0]*65536
for k,v in FLAGS.items():material[k]=v

def pack(words):return struct.pack(f'{len(words)}I',*words)
def read(b,n):
    data=(u*n)();bind(0x90D2,b);getsub(0x90D2,0,4*n,data);return list(data)
def inside(p):return all(0<=x<32 for x in p)
def add(p,q):return tuple(a+b for a,b in zip(p,q))
def offset(j):return (j&1,(j>>1)&1,j>>2)
def virtual(blocks):
    result=blocks[:]; reps={}
    for y in range(2,30,2):
        for z in range(2,30,2):
            for x in range(2,30,2):
                base=(x,y,z);ps=[add(base,offset(j)) for j in range(8)]
                ids=[blocks[idx(p)] for p in ps]
                if any(v and FLAGS.get(v,0)!=3 for v in ids):continue
                solid=[j for j,v in enumerate(ids) if v]
                if len(solid)<=3:
                    for p in ps:result[idx(p)]=0
                elif len(solid)==7:
                    air=ps[ids.index(0)]
                    if all(FLAGS.get(blocks[idx(add(air,d))],0)&2 for d in D):
                        j=solid[0]
                        for p in ps:
                            result[idx(p)]=ids[j]
                            reps[p]=ps[j]
    return result,reps

def reference(blocks,neighbor,links,coarse):
    field,reps=virtual(blocks) if coarse else (blocks,{})
    ref=exact(field,zero,light,neighbor,light,links,True,False)
    result=[]
    for a,b in ref:
        p=(a&31,(a>>5)&31,(a>>10)&31)
        q=reps.get(p,p)
        r=(p[0]^q[0])|((p[1]^q[1])<<1)|((p[2]^q[2])<<2)
        result.append((a,b|(r<<29)))
    return sorted(result),field

def covered(rects):
    result=set()
    for a,b in rects:
        x,y,z=a&31,(a>>5)&31,(a>>10)&31;f=(a>>15)&7
        w=((b>>18)&31)+1;h=((b>>23)&31)+1
        s,row,col=(x,y,z) if f<2 else (y,z,x) if f<4 else (z,y,x)
        for yy in range(row,row+h):
            for xx in range(col,col+w):
                key=(f,pos(f,s,yy,xx));assert key not in result
                result.add(key)
    return result

def run(name,blocks,neighbor,links,flags,indirect=False):
    coarse=bool(flags&LOD2 and not flags&6)
    expected,field=reference(blocks,neighbor,links,coarse)
    # The CPU reference also proves that original non-isolated air is never
    # filled, and that all six external boundary planes are unchanged.
    for y in range(32):
        for z in range(32):
            for x in range(32):
                p=(x,y,z);j=idx(p)
                if min(p)<2 or max(p)>=30:assert field[j]==blocks[j]
                if blocks[j]==0 and field[j]!=0:
                    assert all(inside(add(p,d)) and FLAGS.get(blocks[idx(add(p,d))],0)&2 for d in D)
    legacy_links=[16384 if x>=0 else -1 for x in links]
    full,_=reference(blocks,neighbor,legacy_links,False)
    def boundary(faces):return {(f,p) for f,p in covered(faces) if p[f//2]==(31 if f&1 else 0)}
    assert boundary(full)==boundary(expected),name
    # Different physical page order in indirect mode, with both channels inline.
    base=16384 if indirect else 0;other=0 if indirect else 16384
    def table(n):
        return struct.pack('4I12i',base,1,n,1,0,0,0,flags|(32|128|256 if indirect else 0),
                           *(links if indirect else legacy_links),0,0xf0f0f0f0-2**32 if indirect else -1)+ \
               struct.pack('4I12i',other,0,0,1,32,0,0,32|128|256 if indirect else 0,*([-1]*6),0,0xf0f0f0f0-2**32 if indirect else -1)
    cap=8192;n=len(expected)
    buffer(0,struct.pack(f'{2*V}H',*(neighbor+blocks if indirect else blocks+neighbor)))
    buffer(4,pack(material));buffer(5,bytes(32));buffer(6,bytes(4));buffer(7,bytes(16))
    buffer(8,bytes(2*V));buffer(9,bytes(light)*2)
    def params(c):buffer(0,pack([0,1,c,0]),0x8A11)
    params(cap);buffer(1,table(0));counter=buffer(2,bytes(4));cache=buffer(10,pack([GUARD]*(1+cap*2+4)))
    geometry=buffer(3,pack([GUARD]*(2*n+4)))
    use(count);dispatch(192,1,1);barrier(0x2000|0x0200);assert err()==0
    assert read(counter,1)==[n],(name,n,read(counter,1))
    cached=read(cache,1+2*cap+4);assert cached[-4:]==[GUARD]*4
    if n<=cap:assert sorted(zip(cached[1:1+2*n:2],cached[2:1+2*n:2]))==expected,name
    # Exact fallback re-evaluates the same virtual field. Cache-copy uses the
    # very same packed representatives without consulting the voxel array.
    for use_cache in (False,True) if n<=cap else (False,):
        buffer(1,table(n));counter=buffer(2,bytes(4));geometry=buffer(3,pack([GUARD]*(2*n+4)))
        if use_cache:
            buffer(10,pack([n]+cached[1:]));params(cap)
        else:params(0)
        use(emit);dispatch(8 if use_cache else 192,1,1);barrier(0x2000|0x0200);assert err()==0
        assert read(counter,1)==[n]
        words=read(geometry,2*n+4);assert words[:2]==words[-2:]==[GUARD]*2
        actual=sorted(zip(words[2:-2:2],words[3:-2:2]));assert actual==expected,(name,use_cache)
        for a,b in actual:
            p=(a&31,(a>>5)&31,(a>>10)&31);rep=b>>29
            q=tuple(x^y for x,y in zip(p,offset(rep)))
            id=((a>>18)&16383)|((b&3)<<14)
            assert blocks[idx(q)]==id,(name,p,q,id)
    print(f'Stage27 EGL {name}: LOD1={len(full)}, selected={n}, exact borders/cache/representatives PASS')
    return len(full),n

# Isolated speckles in the interior, plus border detail that must survive.
speckles=[0]*V
for y in range(2,30,2):
    for z in range(2,30,2):
        for x in range(2,30,2):speckles[idx((x,y,z))]=40000
for f in range(6):speckles[idx(pos(f,31 if f&1 else 0,7,9))]=1
assert run('speckles',speckles,zero,missing,25|LOD2)[1]<run('speckles exact',speckles,zero,missing,25)[1]
# Solid terrain with isolated holes, a straight tunnel and a turn crossing
# macrocell boundaries. Original connected air remains in the virtual field.
cave=[1]*V
for x in range(32):cave[idx((x,13,13))]=0
for z in range(13,24):cave[idx((15,13,z))]=0
for y in range(4,28,4):
    for z in range(4,28,4):
        for x in range(4,28,4):cave[idx((x,y,z))]=0
assert run('cave and isolated voids',cave,zero,missing,25|LOD2)[1]<run('cave exact',cave,zero,missing,25)[1]
rng=random.Random(27)
random_cells=[rng.choice([0,0,0,1,40000]) for _ in range(V)]
neighbor=[rng.choice([0,1,40000]) for _ in range(V)]
run('random six exact neighbor boundaries',random_cells,neighbor,[1]*6,25|LOD2,True)
run('mixed fallback',random_cells,neighbor,[1]*6,27|LOD2,False)
# A diagnostic invalid flag must not approximate non-occluding materials.
special=[0]*V;special[idx((4,4,4))]=2
run('non-occluding material guard',special,zero,missing,25|LOD2)
print('Stage27 geometry LOD adapted EGL checks PASS (not Vulkan)')

# Exercise the actual vertex shader, with an old coarse record and a table
# that has already switched back to LOD0. Packed representative selection
# must depend on the record, not on the mutable chunk flags.
ns14=ns['ns'];gl=ns14['gl'];attach=ns14['attach'];link=ns14['link'];newprog=ns14['newprog'];getpr=ns14['getpr'];i=ns14['i']
feedback=gl('glTransformFeedbackVaryings',None,[u,i,C.POINTER(C.c_char_p),u])
vaoGen=gl('glGenVertexArrays',None,[i,C.POINTER(u)]);vaoBind=gl('glBindVertexArray',None,[u])
enable=gl('glEnable',None,[u]);disable=gl('glDisable',None,[u]);begin=gl('glBeginTransformFeedback',None,[u]);end=gl('glEndTransformFeedback',None,[])
draw=gl('glDrawArraysInstanced',None,[u,i,i,i]);vao=u();vaoGen(1,C.byref(vao));vaoBind(vao)
program_vertex=newprog();attach(program_vertex,ns14['shader'](ns14['SHADERS']/'voxel_textured.vert'))
varyings=(C.c_char_p*2)(b'worldPosition',b'vAtlasRect');feedback(program_vertex,2,varyings,0x8C8C)
link(program_vertex);ok=i();getpr(program_vertex,0x8B82,C.byref(ok));assert ok.value
anchor=(9,10,11);meta=bytearray(V);meta[idx(anchor)]=3
for rep in range(1,8):
    q=tuple(x^y for x,y in zip(anchor,offset(rep)));meta[idx(q)]=40+rep
records=[]
for face in range(6):
    for rep in range(8):
        records.extend([anchor[0]|anchor[1]<<5|anchor[2]<<10|face<<15|1<<18,(1<<28)|(rep<<29)])
buffer(0,struct.pack('4I12i',0,0,0,1,0,0,0,9,*([-1]*8))) # no active LOD flags
buffer(1,pack(records));buffer(2,pack([0,0,0,0,0,6,0,1]))
buffer(3,b''.join(struct.pack('4f4I',m/256,f/8,(m+1)/256,(f+1)/8,0,0,0,0) for m in range(256) for f in range(6)))
buffer(4,bytes(meta));buffer(5,bytes(light))
buffer(0,struct.pack('32f',1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1,*([0]*16)),0x8A11)
use(program_vertex);n=48*6;output=buffer(0,bytes(n*28),0x8C8E)
enable(0x8C89);begin(4);draw(4,0,6,48);end();disable(0x8C89)
barrier(0x0200|0x0800);assert err()==0
raw=read(output,n*7);values=struct.unpack(f'{n*7}f',pack(raw))
for face in range(6):
    for rep in range(8):
        m=3 if rep==0 else 40+rep;f=face^1;uv=(m/256,1-f/8,(m+1)/256,1-(f+1)/8)
        for vertex in range(6):
            p=values[(face*8+rep)*42+vertex*7:(face*8+rep)*42+vertex*7+7]
            assert p[3:]==uv,(face,rep,p[3:],uv)
            assert p[face//2]==anchor[face//2]+(face&1)
            assert all(anchor[j]<=p[j]<=anchor[j]+1 for j in range(3))
print('Stage27 vertex transform feedback: all 48 face/representative combinations preserve geometry and select correct metadata PASS')
