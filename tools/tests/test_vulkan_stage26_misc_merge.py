#!/usr/bin/env python3
"""Run actual adapted GLSL block sorting and exact merge; not Vulkan validation."""
import ctypes as C
import random
import runpy
import struct
from pathlib import Path
ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage14.py')))
shader=ns['shader'](ns['SHADERS']/'voxel_misc_cull.comp')
p=ns['newprog']();ns['attach'](p,shader);ns['link'](p);ok=ns['i']();ns['getpr'](p,0x8B82,C.byref(ok));assert ok.value;ns['use'](p)
pack=lambda xs:struct.pack(f'{len(xs)}I',*xs)
G=0xdeadbeef;INVALID=0xffffffff; rng=random.Random(26);cases=0

def read(b,n):
    out=(ns['u']*n)();ns['bind'](0x90D2,b);ns['getsub'](0x90D2,0,C.sizeof(out),out);return list(out)

for n in (1,1024,2047,2048,2049,2111,3072,4095,4096):
 for pattern in range(6):
    cap=min(4096,n+13);slotcap=n+7
    coords=[tuple(rng.randrange(-20,21)*16 for _ in range(3)) for _ in range(slotcap)]
    if pattern==4:coords=[(0,0,0)]*slotcap # all keys tie, slot IDs must determine order
    counts=[0 if pattern==0 else (j%13+1 if pattern in (1,4) or rng.random()<.6 else 0) for j in range(slotcap)]
    ids=list(range(n));rng.shuffle(ids)
    if n>1 and pattern in (2,3):ids[0]=slotcap+10
    if n>2048 and pattern==5: # entire first run empty
        for j in ids[:2048]:counts[j]=0
    dir=(1.,0.,0.) if pattern in (1,4) else (-1.,2.,-1.)
    if pattern==3:dir=(0.,0.,0.)
    planes=[1.,0.,0.,0.]+[0.,0.,0.,1.]*5
    draws=[(6,c,0,j+19) for j,c in enumerate(counts)]
    buffer=ns['buffer'];outsize=2*cap+7
    slots=b''.join(struct.pack('4I4i16i',0,0,0,0,*xyz,0,*([0]*16)) for xyz in coords)
    bs=[buffer(0,slots),buffer(1,pack([v for d in draws for v in d])),buffer(2,pack(ids)),buffer(3,pack([G]*(outsize*4))),buffer(4,pack([G]))]
    def dispatch(mode,groups):
        buffer(0,struct.pack('24f4I4f',*planes,cap if mode else 0,n,0,mode,*dir,0.),0x8A11)
        ns['dispatch'](groups,1,1);ns['barrier'](0x2000|0x0200);assert ns['err']()==0
    expected=sorted((j for j in ids if j<slotcap and counts[j] and coords[j][0]+34>=0),key=lambda j:(-sum(d*(t+16) for d,t in zip(dir,coords[j])),j))
    if n>2048:
        dispatch(1,(n+2047)//2048)
        scratch=read(bs[3],outsize*4)
        assert scratch[:cap*4]==[G]*(cap*4)
        assert scratch[(cap+n)*4:]==[G]*(outsize-cap-n)*4
        expected_set=set(expected)
        for start in range(0,n,2048):
            end=min(start+2048,n)
            run=sorted((j for j in ids[start:end] if j in expected_set),key=lambda j:(-sum(d*(t+16) for d,t in zip(dir,coords[j])),j))
            assert [scratch[(cap+k)*4+1] for k in range(start,end)]==run+[INVALID]*(end-start-len(run))
        dispatch(2,(n+63)//64)
        out=read(bs[3],outsize*4)
        assert out[cap*4:]==scratch[cap*4:]
    else:
        dispatch(0,1);out=read(bs[3],outsize*4)
        assert out[cap*4:]==[G]*(outsize-cap)*4
    wanted=[v for j in expected for v in draws[j]]+[0]*((n-len(expected))*4)
    assert out[:n*4]==wanted,(n,pattern)
    assert out[n*4:cap*4]==[G]*((cap-n)*4)
    assert read(bs[4],1)==[G]
    cases+=1
print(f'Stage26: {cases} EGL exact misc-sort cases, one/two runs, ties, empty runs, invalid slots, scratch and guards PASS')
