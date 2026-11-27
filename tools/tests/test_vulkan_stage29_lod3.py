#!/usr/bin/env python3
"""LOD3 reference and real adapted EGL Count/prepass/Emit, not Vulkan validation."""
from pathlib import Path
import runpy
import struct

ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage27_geometry_lod.py')))
for k in ('buffer','use','dispatch','barrier','err','read','pack','V','FLAGS','zero','light','missing','idx','exact','count','emit','material','virtual','covered','D','add','inside'):
    globals()[k]=ns[k]
G=0x5a5a5a5a; U=0xffffffff; FLAG=0x80000000

def virtual3(blocks):
    field,reps=virtual(blocks)
    for z in range(4,28,4):
        for y in range(4,28,4):
            for x in range(4,28,4):
                ps=[(x+a,y+b,z+c) for c in range(4) for b in range(4) for a in range(4)]
                ids=[blocks[idx(p)] for p in ps]
                if sum(v!=0 for v in ids)<=16 and all(v==0 or FLAGS.get(v,0)==3 for v in ids):
                    for p in ps:field[idx(p)]=0;reps.pop(p,None)
    return field,reps

def reference3(blocks,neighbor,links,coarse):
    if not coarse:return ns['reference'](blocks,neighbor,links,False)
    field,reps=virtual3(blocks)
    rects=[]
    for a,b in exact(field,zero,light,neighbor,light,links,True,False):
        p=(a&31,(a>>5)&31,(a>>10)&31);q=reps.get(p,p)
        r=(p[0]^q[0])|((p[1]^q[1])<<1)|((p[2]^q[2])<<2)
        rects.append((a,b|(r<<29)))
    return sorted(rects),field

# Four groups of four blocks per 4^3 cell: LOD2 retains them, LOD3 removes.
sparse=[0]*V
for z in range(4,28,4):
    for y in range(4,28,4):
        for x in range(4,28,4):
            for dz in (0,2):
                for dy in (0,2):
                    for a in (0,1):
                        for b in (0,1):sparse[idx((x+a,y+dy+b,z+dz))]=40000
# Keep boundary blocks, and a >16-cell and special material guard.
for p in [(0,4,5),(31,4,5),(4,0,5),(4,31,5),(4,5,0),(4,5,31)]:sparse[idx(p)]=1
# A diagnostic special cell with valid opaque subcells: must not remove whole 4^3.
special=sparse[:];special[idx((5,5,5))]=2
# Above threshold in an otherwise sparse macrocell.
dense=sparse[:];dense[idx((7,7,7))]=1
scenes=[(sparse,1561),(ns['cave'],1561),(special,1561),(dense,1561),(ns['random_cells'],537)]
refs={}; fields={}
for s,(blocks,flags) in enumerate(scenes):
    ref,field=(reference3 if flags&1024 else ns['reference'])(blocks,zero,missing,True)
    refs[s]=sorted((a,b|(s<<2)) for a,b in ref);fields[s]=field
    old,oldfield=ns['reference'](blocks,zero,missing,True)
    for i,v in enumerate(field):
        assert v==0 or v==oldfield[i],(s,i)
    def boundary(rects):return {(f,p) for f,p in covered(rects) if p[f//2]==(31 if f&1 else 0)}
    assert boundary(old)==boundary(ref)
    print(f'Stage29 scene {s}: LOD2={len(old)} selected={len(ref)}',flush=True)
assert len(refs[0])<len(ns['reference'](sparse,zero,missing,True)[0])
# Test uncached shader path with actual stage27 harness, incl indirect addressing.
ns['run'].__globals__['reference']=reference3
ns['run']('LOD3 sparse indirect',sparse,zero,missing,1561,True)
ns['run'].__globals__['reference']=ns['reference']
# Cached path: mixed levels and inactive job, distinct job/slot ordering.
jobs=[3,U,0,4,1,2];J=len(jobs);ranges=[];end=1
for s in range(len(scenes)):
    ranges.append((end,len(refs[s])));end+=len(refs[s])+1

def params(first,cap,mode=0):buffer(0,pack([first,J|FLAG,cap,mode]),0x8A11)
def table():
    return b''.join(struct.pack('4I12i',s*16384,off,n,1,s*32,0,0,flags,*([-1]*8)) for s,((blocks,flags),(off,n)) in enumerate(zip(scenes,ranges)))
def flush():barrier(0x2000|0x0200);assert err()==0

def expected_codes(blocks,flags):
    field,reps=(virtual3 if flags&1024 else virtual)(blocks);codes=[]
    for z in range(0,32,2):
        for y in range(0,32,2):
            for x in range(0,32,2):
                p=(x,y,z);j=idx(p)
                if min(p)<2 or max(p)>=30:code=U
                elif p in reps:
                    q=reps[p];r=(q[0]^x)|((q[1]^y)<<1)|((q[2]^z)<<2);code=field[j]|(r<<16)
                elif all(field[idx((x+dx,y+dy,z+dz))]==0 for dx in (0,1) for dy in (0,1) for dz in (0,1)):
                    code=0
                else:code=U
                codes.append(code)
    return codes

for cap in (0,8192):
    tail=J*(1+2*cap);size=tail+4096*J+4
    buffer(0,struct.pack(f'{len(scenes)*V}H',*(v for b,_ in scenes for v in b)))
    buffer(1,table());counter=buffer(2,bytes(J*4));geometry=buffer(3,pack([G]*(end*2)))
    buffer(4,pack(material));buffer(5,bytes(16*len(scenes)));buffer(6,pack(jobs));buffer(7,bytes(J*16))
    buffer(8,bytes(V*len(scenes)));buffer(9,bytes(light)*len(scenes));cache=buffer(10,pack([G]*size))
    use(count);params(0,cap,1);dispatch(8,J,1);flush()
    data=read(cache,size);assert data[:tail]==[G]*tail and data[-4:]==[G]*4
    for j,s in enumerate(jobs):
        expected=expected_codes(*scenes[s]) if s!=U else [G]*4096
        assert data[tail+j*4096:tail+(j+1)*4096]==expected,(cap,j)
    assert read(counter,J)==[0]*J
    params(0,cap);dispatch(192,J,1);flush()
    counts=[0 if s==U else len(refs[s]) for s in jobs];assert read(counter,J)==counts
    after=read(cache,size);assert after[tail:]==data[tail:]
    if cap:
        for j,s in enumerate(jobs):
            if s!=U and counts[j]<=cap:
                words=after[J+2*j*cap:J+2*j*cap+2*counts[j]]
                assert sorted(zip(words[::2],words[1::2]))==refs[s]
    buffer(10,pack(counts+after[J:]));counter=buffer(2,bytes(J*4))
    use(emit)
    for j,s in enumerate(jobs):
        if s==U:continue
        params(j,cap);dispatch(8 if cap and counts[j]<=cap else 192,1,1)
    flush();assert read(counter,J)==counts
    out=read(geometry,end*2)
    for s,(off,n) in enumerate(ranges):
        assert out[2*(off-1):2*off]==[G,G]
        words=out[2*off:2*(off+n)];assert sorted(zip(words[::2],words[1::2]))==refs[s]
    assert out[-2:]==[G,G]
    print(f'Stage29 EGL cap={cap}: macro codes, packed geometry, guards PASS',flush=True)
