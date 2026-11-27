#!/usr/bin/env python3
"""Run the real cached/overflow GLSL logic adapted to Mesa EGL (not Vulkan).
Exercise batch-index vs stable-slot addressing, exact capacity, skipped jobs,
independent per-batch scratch, range guards and candidate publication.
"""
import ctypes as C
from pathlib import Path
import runpy
import struct

ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage16_mesher.py')))
for key in ('program','buffer','use','bind','getsub','dispatch','barrier','err','u','V','FLAGS','exact','zero','light','missing','checker','idx'):
    globals()[key]=ns[key]
count,emit=ns['count'],ns['emit']
finalize=program('voxel_finalize.comp');publish=program('voxel_publish.comp')
# EGL functions used to simulate the actual GPU-to-GPU counter copy and reset.
gl=ns['ns']['gl'];ssize=ns['ns']['ssize']
copy=gl('glCopyBufferSubData',None,[u,u,ssize,ssize,ssize])
base=ns['ns']['bbase']
S=0x90D2;READ=0x8F36;WRITE=0x8F37
U=0xffffffff;guard=0x5a5a5a5a
one=zero[:];one[idx((15,16,17))]=40000
solid=[1]*V
scenes=[(checker,9),(zero,9),(one,9),(solid,13),(ns["stripes"],9),(ns["stripes"],25)]
jobslots=[3,U,0,2,1,4,5]
J=len(jobslots)
material=[0]*65536
for k,v in FLAGS.items():material[k]=v
expected={s:exact(b,zero,light,zero,light,missing,bool(flags&16),bool(flags&4)) for s,(b,flags) in enumerate(scenes)}
# Reference words do not include slot bits: insert the real stable slot here.
expected={s:sorted((a,b|(s<<2)) for a,b in rects) for s,rects in expected.items()}

def read(b,n):
    data=(u*n)();bind(S,b);getsub(S,0,n*4,data);return list(data)
def params(first,cap):buffer(0,struct.pack('4I',first,J,cap,0),0x8A11)
def slot_table(ranges):
    return b''.join(struct.pack('4I12i',s*16384,offset,n,1,s*32,0,0,flags,*([-1]*8))
                    for s,((_,flags),(offset,n)) in enumerate(zip(scenes,ranges)))
def words(values):return struct.pack(f'{len(values)}I',*values)

for cap in (8192,6,5):
    # Distinct ranges with guard records between them. Cache has its own guard.
    ranges=[];offset=1
    for s in range(len(scenes)):
        n=len(expected[s]);ranges.append((offset,n));offset+=n+1
    bs=[buffer(0,struct.pack(f'{len(scenes)*V}H',*(v for b,_ in scenes for v in b))),
        buffer(1,slot_table([(0,0)]*len(scenes))),buffer(2,bytes(J*4)),
        buffer(3,words([guard]*(offset*2))),buffer(4,words(material)),buffer(5,bytes(16*len(scenes))),
        buffer(6,words(jobslots)),buffer(7,bytes(16*J)),buffer(8,bytes(V*len(scenes))),
        buffer(9,bytes(light)*len(scenes)),buffer(10,words([guard]*(J+2*J*cap+4)))]
    use(count)
    # Solid fast path, inactive hole, then all general jobs in one dispatch.
    params(0,cap);dispatch(6,1,1);params(2,cap);dispatch(192,J-2,1)
    barrier(0x2000|0x0200);assert err()==0
    counts=[0 if s==U else len(expected[s]) for s in jobslots]
    assert read(bs[2],J)==counts
    cached=read(bs[10],J+2*J*cap+4)
    assert cached[-4:]==[guard]*4 and cached[:J]==[guard]*J
    for j,s in enumerate(jobslots):
        section=cached[J+2*j*cap:J+2*(j+1)*cap];n=counts[j]
        if n<=cap and s!=U:assert sorted(zip(section[:2*n:2],section[1:2*n:2]))==expected[s]
        if n<cap:assert section[2*n:]==[guard]*(2*(cap-n))
    # Another batch's scratch can exist independently; rebinding it cannot
    # overwrite the first cache. Restore the original descriptor binding.
    other=buffer(10,words([0x11223344]*(J+2*J*cap+4)))
    base(S,10,bs[10]);assert read(other,1)==[0x11223344]
    bind(READ,bs[2]);bind(WRITE,bs[10]);copy(READ,WRITE,0,0,4*J)
    barrier(0x2000|0x0200);assert read(bs[10],J)==counts
    bs[1]=buffer(1,slot_table(ranges));bs[2]=buffer(2,bytes(J*4))
    # Poison only cache-hit source voxels; the copy path must not recompute.
    # Production must reject such source changes via revision checks; this is
    # intentionally a shader-path probe, not a valid world transaction.
    poisoned=[(zero if len(expected[s])<=cap else b) for s,(b,_) in enumerate(scenes)]
    bs[0]=buffer(0,struct.pack(f'{len(scenes)*V}H',*(v for b in poisoned for v in b)))
    use(emit)
    for j,s in enumerate(jobslots):
        if s==U:continue
        params(j,cap);dispatch(8 if counts[j]<=cap else 6 if scenes[s][1]&4 else 192,1,1)
    barrier(0x2000|0x0200);assert err()==0
    assert read(bs[2],J)==counts
    faces=read(bs[3],offset*2)
    for s,(off,n) in enumerate(ranges):
        assert faces[2*(off-1):2*off]==[guard,guard]
        assert sorted(zip(faces[2*off:2*(off+n):2],faces[2*off+1:2*(off+n):2]))==expected[s]
    assert faces[-2:]==[guard,guard]
    # Candidate generation and actual publish preserve per-slot offsets.
    params(0,cap);use(finalize);dispatch(1,1,1);barrier(0x2000|0x0200)
    use(publish);dispatch(1,1,1);barrier(0x2000|0x0200);assert err()==0
    draws=read(bs[5],4*len(scenes))
    for s,(off,n) in enumerate(ranges):assert draws[s*4:s*4+4]==[6,n,0,off]
    # Mismatched capacity must fail closed, with no out-of-range writes.
    bad=ranges[:];bad[3]=(ranges[3][0],ranges[3][1]+1)
    bs[1]=buffer(1,slot_table(bad));bs[2]=buffer(2,bytes(J*4));before=read(bs[3],offset*2)
    use(emit);params(0,cap);dispatch(8,1,1);barrier(0x2000|0x0200);assert err()==0
    assert read(bs[2],J)[0]==U and read(bs[3],offset*2)==before
    print(f'Stage 17 cache PASS: cap={cap}, counts={counts}, guards, fallback, candidate/publish, mismatch')
print('Stage 17 adapted GLSL cache execution: 3 multi-job scenarios PASS (not Vulkan)')
