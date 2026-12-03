#!/usr/bin/env python3
"""Compare the production resident shader's core+halo result to a larger BFS.
The outer halo is intentionally truncated; only the core must be exact."""
from pathlib import Path
resident_helper=Path(__file__).with_name('test_vulkan_stage46_resident_light.py').read_text()
exec(resident_helper[resident_helper.index('helper='):resident_helper.index("\ncpp=r'''")],globals())
exec(resident_helper[resident_helper.index('dirs='):resident_helper.index('with tempfile.TemporaryDirectory() as td:')],globals())
coords=[(x,y,z) for x in range(5) for y in range(3) for z in range(3)]
core=[(2,1,1),(1,1,1)]
selected=core+[c for c in coords if c[0]<4 and c not in core]
assert len(selected)==36
links=lambda cs:[[cs.index(add(c,d)) if add(c,d) in cs else -1 for d in dirs] for c in cs]
fullLinks=links(coords); jobLinks=links(selected)
transparent=[True]*65536;transparent[1]=False;transparent[7]=False
bits=[sum(int(transparent[i+j])<<j for j in range(32)) for i in range(0,65536,32)]
emission=bytearray(65536);emission[7]=14
ids=[];sky=[]
for c in coords:
    a=[0]*N; s=[((c[0]+c[1]+c[2])%16)<<4]*N
    # Opaque emitters near both inside corner and outer truncated boundary.
    if c==(0,0,0):a[N-1]=7
    if c==(4,1,1):a[16*1024+16*32]=7
    if c==(3,2,2):a[0]=7
    # Some walls, but leave the corner routes open.
    if c==(1,1,1):
        for y in range(6,26):
            for z in range(6,26):a[y*1024+z*32+16]=1
    ids.append(a);sky.append(s)
for remove in (False,True):
    if remove:ids[coords.index((0,0,0))][-1]=0
    fresh=[[(s&240)|emission[id] for s,id in zip(ss,a)] for ss,a in zip(sky,ids)]
    reference=global_bfs(ids,fresh,fullLinks,transparent)
    if not remove:assert reference[coords.index((1,1,1))][0]&15>0
    else:assert reference[coords.index((1,1,1))][0]&15==0
    # The outermost halo DOES differ because of the emitter outside our batch.
    # This verifies that the comparison exercises an actual truncated region.
    closed=global_bfs([ids[coords.index(c)] for c in selected],[fresh[coords.index(c)] for c in selected],jobLinks,transparent)
    assert closed[selected.index((3,1,1))]!=reference[coords.index((3,1,1))]
    slots=[];blocks=[guard]*7;lights=[guard]*11;jobs=[]
    for j,c in enumerate(selected):
        a=ids[coords.index(c)];s=sky[coords.index(c)];uniform=all(v==a[0] for v in a)
        baddr=a[0]*65537 if uniform else len(blocks)
        if not uniform:blocks.extend(a[i]|a[i+1]<<16 for i in range(0,N,2));blocks.extend([guard]*3)
        # All stale block-light nibbles set to 15; sky preserved inline.
        flags=32|256|(64 if uniform else 0);nb=[n&0xffffffff for n in jobLinks[j]]
        slots.extend([baddr,0,0,1,*[(32*v-64)&0xffffffff for v in c],flags,*nb,0,(s[0]|15)*0x01010101])
        jobs.extend([j,*nb,0])
    table=bits+[sum(emission[i+k]<<(4*k) for k in range(8)) for i in range(0,65536,8)]
    n=len(selected);scratch=[guard]*(2*n*W+19)
    hs=[buffer(binding,a) for binding,a in [(0,blocks),(1,slots),(2,jobs),(3,table),(4,scratch),(9,lights)]]
    u1ui(loc(prog,b'jobCount'),n)
    u1ui(loc(prog,b'readBank'),3);u1ui(loc(prog,b'writeBank'),0);dispatch(129,n+1,1);barrier(0x2000)
    for step in range(13):
        u1ui(loc(prog,b'readBank'),step&1);u1ui(loc(prog,b'writeBank'),1^(step&1));dispatch(129,n+1,1);barrier(0x2000)
    barrier(0x2200);assert err()==0
    out=read(hs[4],len(scratch));bank=out[n*W:2*n*W]
    assert bank==[v for a in closed for v in a]
    assert bank[:len(core)*W]==[v for c in core for v in reference[coords.index(c)]]
    assert out[-19:]==[guard]*19 and read(hs[0],len(blocks))==blocks and read(hs[5],len(lights))==lights
    for h in hs:delete(1,C.byref(h))
    print('source removed:',remove,'core',len(core)*N,'bytes; closed batch',n*N,'bytes; truncated halo differs as expected')
print('Stage49: 131072 core bytes vs full 45-chunk BFS, 2359296 batch bytes vs closed BFS')
