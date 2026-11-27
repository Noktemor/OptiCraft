#!/usr/bin/env python3
"""Execute Stage28 classification prepass, Count and both Emit paths in Mesa EGL.
Stage27 reference + vertex checks are run first; this is not Vulkan validation.
"""
from pathlib import Path
import runpy
import struct

ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage27_geometry_lod.py')))
for k in ('buffer','use','dispatch','barrier','err','read','pack','V','FLAGS','zero','light','missing','idx','reference','count','emit','material','virtual'):
    globals()[k]=ns[k]
G=0x5a5a5a5a; U=0xffffffff; FLAG=0x80000000
scenes=[(ns['random_cells'],537),(ns['cave'],25),(ns['speckles'],537)]
# Job ordering intentionally differs from stable slot IDs, with an inactive hole.
jobs=[2,U,0,1]; J=len(jobs)
refs={s:sorted((a,b|(s<<2)) for a,b in reference(blocks,zero,missing,bool(flags&512))[0])
      for s,(blocks,flags) in enumerate(scenes)}
ranges=[];end=1
for s in range(len(scenes)):
    ranges.append((end,len(refs[s])));end+=len(refs[s])+1

def params(first,cap,mode=0,coarse=True):
    buffer(0,pack([first,J|(FLAG if coarse else 0),cap,mode]),0x8A11)
def table():
    return b''.join(struct.pack('4I12i',s*16384,off,n,1,s*32,0,0,flags,*([-1]*8))
                   for s,((blocks,flags),(off,n)) in enumerate(zip(scenes,ranges)))
def flush():
    barrier(0x2000|0x0200);assert err()==0

def expected_codes(blocks):
    field,reps=virtual(blocks)
    codes=[]
    for z in range(0,32,2):
        for y in range(0,32,2):
            for x in range(0,32,2):
                p=(x,y,z);j=idx(p)
                if min(p)<2 or max(p)>=30:code=U
                elif p in reps:
                    q=reps[p];r=(q[0]^x)|((q[1]^y)<<1)|((q[2]^z)<<2)
                    code=field[j]|(r<<16)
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
    use(count);params(0,cap,1);dispatch(8,3,1);flush()
    data=read(cache,size);assert data[:tail]==[G]*tail and data[-4:]==[G]*4
    for j,s in enumerate(jobs):
        expected=expected_codes(scenes[s][0]) if s!=U and scenes[s][1]&512 else [G]*4096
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
    # The production copy updates only the count headers, not the coarse tail.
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
    print(f'Stage28 EGL coarse cache cap={cap}: per-job macro codes, counts, packed geometry and guards PASS',flush=True)
print('Stage28 EGL coarse cache checks PASS (not Vulkan)')
