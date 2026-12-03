#!/usr/bin/env python3
"""Stage156: actual large-alpha GPU sort on Mesa/EGL (adapted compute GLSL)."""
import ctypes as C
import random
import runpy
import struct
from pathlib import Path
n = runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage14.py')))
U = n['u']; I=n['i']; rng=random.Random(156)
program=n['newprog']();n['attach'](program,n['shader'](n['SHADERS']/'voxel_alpha_sort.comp'));n['link'](program)
ok=I();n['getpr'](program,0x8B82,C.byref(ok));assert ok.value
n['use'](program)

def words(buf,num):
    out=(U*num)();n['bind'](0x90D2,buf);n['getsub'](0x90D2,0,C.sizeof(out),out);return list(out)
for size in (1025,1600,2048,3072,4096,5000):
    cells=[rng.randrange(32768) for _ in range(size)]
    kinds=[2 if rng.randrange(10)<9 else 1 for _ in range(size)]
    direction=(0.125,0.5,0.25)
    bs=[]
    n['buffer'](0,struct.pack('4f',*direction,1),0x8A11)
    bs.append(n['buffer'](0,struct.pack('4I',6,size,0,0)))
    bs.append(n['buffer'](1,b''.join(struct.pack('8I',0,k,c,6,0,0,0,0) for k,c in zip(kinds,cells))))
    bs.append(n['buffer'](2,struct.pack('12I',*([0]*11),128)))
    bs.append(n['buffer'](3,bytes(32)))
    bs.append(n['buffer'](4,bytes(size*4)))
    n['dispatch'](1,1,1);n['barrier'](0x2000|0x0200)
    assert n['err']()==0,size
    cmd=words(bs[3],8);a=cmd[1];assert a==kinds.count(2),(size,cmd)
    order=words(bs[4],size)
    expected=[i for i,k in enumerate(kinds) if k==2]
    assert sorted(order[:a])==expected,(size,'missing alpha')
    assert sorted(order[a:])==[i for i,k in enumerate(kinds) if k==1],(size,'missing cutout')
    def key(i):
        c=cells[i];x=c&31;y=c>>10;z=(c>>5)&31
        return direction[0]*(x+.5)+direction[1]*(y+.5)+direction[2]*(z+.5)
    if a<=4096:
        assert order[:a]==sorted(expected,key=lambda i:(-key(i),i)),(size,'not exact')
    else:
        def bin_(i):
            lo=0;hi=sum(direction)*34
            return min(31,int(max(0,min(1,key(i)/hi))*32))
        bins=[bin_(i) for i in order[:a]]
        assert bins==sorted(bins,reverse=True),(size,'wrong bin order')
    print('Stage156 large alpha',size,'alpha',a,'exact' if a<=4096 else 'binned','PASS')
print('Stage156 mixed cutout partition / large alpha sort PASS')
