#!/usr/bin/env python3
"""Execute compact misc culler using the adapted EGL shader (not Vulkan)."""
import runpy
from pathlib import Path
import struct, random, ctypes as C
ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage14.py')))
gl=ns['gl']; shader=ns['shader']; buffer=ns['buffer']; use=ns['use']; attach=ns['attach']; link=ns['link']; newprog=ns['newprog']; getpr=ns['getpr']; bind=ns['bind']; getsub=ns['getsub']; dispatch=ns['dispatch']; barrier=ns['barrier']; err=ns['err']; u=ns['u']; i=ns['i']
sh=shader(ns['SHADERS']/'voxel_misc_cull.comp'); prog=newprog();attach(prog,sh);link(prog);ok=i();getpr(prog,0x8B82,C.byref(ok));assert ok.value
use(prog)
rng=random.Random(15)
for n in (1,63,64,65,511,1024,2048):
 for fraction in (0,0.1,0.5,1):
    # Clip by x >= 0; other planes always pass. Distinct draw bases identify slots.
    xs=[rng.randrange(-100,100) for _ in range(n)]
    counts=[rng.randrange(1,10) if rng.random()<fraction else 0 for _ in range(n)]
    ids=list(range(n));rng.shuffle(ids)
    planes=[1.,0.,0.,0.]+[0.,0.,0.,1.]*5
    params=struct.pack('24f4I4f',*planes,0,n,0,0,1.,0.,0.,0.)
    buffer(0,params,0x8A11)
    slots=b''.join(struct.pack('4I4i16i',0,0,0,0,x,0,0,0,*([0]*16)) for x in xs)
    draws=b''.join(struct.pack('4I',6,c,0,j) for j,c in enumerate(counts))
    bs=[buffer(0,slots),buffer(1,draws),buffer(2,struct.pack(f'{n}I',*ids)),buffer(3,bytes(n*16)),buffer(4,bytes(4))]
    dispatch(1,1,1);barrier(0x2000|0x0200);assert err()==0
    out=(u*(n*4))();bind(0x90D2,bs[3]);getsub(0x90D2,0,C.sizeof(out),out)
    expected=sorted((j for j in range(n) if counts[j] and xs[j]+34>=0),key=lambda j:(-xs[j],j))
    assert list(out)==[v for j in expected for v in (6,counts[j],0,j)]+[0]*(4*(n-len(expected))), (n,fraction)
print('Compact misc culling: 28 EGL execution cases PASS')
# Explicit conservative boundary: a shape can reach x=0 from a chunk
# whose original cube lies entirely left of the plane. x=-35 is still out.
xs=[-35,-34,-33,-32];n=len(xs)
params=struct.pack('24f4I4f',*([1.,0.,0.,0.]+[0.,0.,0.,1.]*5),0,n,0,0,1.,0.,0.,0.)
buffer(0,params,0x8A11)
bs=[buffer(0,b''.join(struct.pack('4I4i16i',0,0,0,0,x,0,0,0,*([0]*16)) for x in xs)),buffer(1,b''.join(struct.pack('4I',6,1,0,j) for j in range(n))),buffer(2,struct.pack('4I',0,1,2,3)),buffer(3,bytes(n*16)),buffer(4,bytes(4))]
dispatch(1,1,1);barrier(0x2000|0x0200);assert err()==0
out=(u*(n*4))();bind(0x90D2,bs[3]);getsub(0x90D2,0,C.sizeof(out),out)
assert list(out)==[6,1,0,3,6,1,0,2,6,1,0,1,0,0,0,0]
print('Expanded misc shape frustum boundary: PASS')
