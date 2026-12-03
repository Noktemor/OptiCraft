#!/usr/bin/env python3
"""Production exact plane compaction and real GL indirect Count/Emit (Mesa EGL adapter, not Vulkan validation)."""
import ctypes as C
from pathlib import Path
import runpy
import struct
s=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage29_lod3.py')))
for k in ('buffer','use','dispatch','barrier','err','read','pack','V','idx','material','count','emit','zero','light','missing'):
    globals()[k]=s[k]
base=s['ns']['ns']['ns']; bind=base['bind']; gl=base['gl']
indirect=gl('glDispatchComputeIndirect',None,[C.c_ssize_t])
sub=gl('glBufferSubData',None,[C.c_uint,C.c_ssize_t,C.c_ssize_t,C.c_void_p])
G=0x5a5a5a5a; U=0xffffffff; COARSE=0x80000000; COMPACT=0x40000000
scenes=list(s['scenes']); refs=dict(s['refs'])
empty=[0]*V;single=empty[:];single[idx((0,0,0))]=1
two=single[:];two[idx((2,0,0))]=1
for blocks in (empty,single,two):
    slot=len(scenes);scenes.append((blocks,537))
    refs[slot]=sorted((a,b|(slot<<2)) for a,b in s['ns']['reference'](blocks,zero,missing,True)[0])
ordinary=len(scenes);scenes.append((single,25));refs[ordinary]=sorted((a,b|(ordinary<<2)) for a,b in s['ns']['reference'](single,zero,missing,False)[0])
jobs=[5,2,U,7,0,ordinary,4,1,6,3];J=len(jobs);N=len(scenes)
ranges=[];end=1
for slot in range(N):
    ranges.append((end,len(refs[slot])));end+=len(refs[slot])+1

def row_reference(rects):
    rows=[0]*(192*32)
    for a,b in rects:
        x,y,z=a&31,(a>>5)&31,(a>>10)&31;f=(a>>15)&7
        sl,r,c=(x,y,z) if f<2 else (y,z,x) if f<4 else (z,y,x)
        w=((b>>18)&31)+1;h=((b>>23)&31)+1
        for rr in range(r,r+h):rows[(f*32+sl)*32+rr]|=((1<<w)-1)<<c
    return rows
rowrefs={slot:row_reference(rects) for slot,rects in refs.items()}
active={slot:[t for t in range(192) if any(rows[32*t:32*(t+1)])] for slot,rows in rowrefs.items()}
assert [len(active[i]) for i in (5,6,7)]==[0,6,8]
def params(j,cap,mode=0,compact=True):
    buffer(0,pack([j,J|COARSE|(COMPACT if compact else 0),cap,mode]),0x8A11)
def flush():barrier(0x2000|0x0200|0x0040);assert err()==0

def write(buf,offset,words):
    raw=C.create_string_buffer(pack(words));bind(0x90D2,buf);sub(0x90D2,offset*4,len(words)*4,raw)

for cap in (0,6,8192):
    tail=J*(1+2*cap);args=tail+4096*J;lists=args+3*J;size=lists+6336*J+4
    buffer(0,struct.pack(f'{N*V}H',*(v for b,_ in reversed(scenes) for v in b)))
    table=b''.join(struct.pack('4I12i',(N-1-slot)*16384,off,n,1,slot*32,0,0,flags|32,*([-1]*8))
        for slot,((_,flags),(off,n)) in enumerate(zip(scenes,ranges)))
    buffer(1,table);counter=buffer(2,bytes(J*4));geometry=buffer(3,pack([G]*(end*2)))
    buffer(4,pack(material));buffer(5,bytes(16*N));jobbuf=buffer(6,pack(jobs));buffer(7,bytes(J*16))
    buffer(8,bytes(V*N));buffer(9,bytes(light)*N);cache=buffer(10,pack([G]*size))
    compact=[j for j,slot in enumerate(jobs) if slot not in (U,ordinary)]
    use(count);params(0,cap,1,False);dispatch(8,J,1);flush()
    for j in compact:write(cache,args+3*j,[0,1,1])
    for j in compact:params(j,cap,2);dispatch(48,1,1)
    flush();data=read(cache,size)
    assert data[:tail]==[G]*tail and data[-4:]==[G]*4
    assert read(counter,J)==[0]*J
    for j,slot in enumerate(jobs):
        start=lists+j*6336
        if j not in compact:
            assert data[args+3*j:args+3*j+3]==[G]*3 and data[start:start+6336]==[G]*6336;continue
        n=len(active[slot]);assert data[args+3*j:args+3*j+3]==[n,1,1],(j,n)
        assert sorted(data[start:start+n])==active[slot]
        assert data[start+n:start+192]==[G]*(192-n)
        for t in range(192):
            rows=data[start+192+t*32:start+192+(t+1)*32]
            assert rows==(rowrefs[slot][t*32:(t+1)*32] if t in active[slot] else [G]*32)
    for j in compact:
        params(j,cap);bind(0x90EE,cache);indirect(4*(args+3*j))
    j=jobs.index(ordinary);params(j,cap,0,False);dispatch(192,1,1);flush()
    counts=[0 if slot==U else len(refs[slot]) for slot in jobs];assert read(counter,J)==counts
    after=read(cache,size);assert after[tail:]==data[tail:]
    for j,slot in enumerate(jobs):
        if cap and slot!=U and counts[j]<=cap:
            words=after[J+2*j*cap:J+2*j*cap+2*counts[j]]
            assert sorted(zip(words[::2],words[1::2]))==refs[slot]
    stale=jobs.index(2);emjobs=jobs[:];emjobs[stale]=U
    write(jobbuf,0,emjobs);write(cache,0,counts);write(counter,0,[0]*J);flush();use(emit)
    for j,slot in enumerate(emjobs):
        if slot==U:continue
        if cap and counts[j]<=cap:params(j,cap,0,False);dispatch(8,1,1)
        elif slot==ordinary:params(j,cap,0,False);dispatch(192,1,1)
        else:params(j,cap);bind(0x90EE,cache);indirect(4*(args+3*j))
    flush();counts[stale]=0;assert read(counter,J)==counts
    out=read(geometry,end*2)
    for slot,(off,n) in enumerate(ranges):
        assert out[2*(off-1):2*off]==[G,G]
        words=out[2*off:2*(off+n)]
        assert (words==[G]*(2*n) if slot==2 else sorted(zip(words[::2],words[1::2]))==refs[slot])
    assert out[-2:]==[G,G] and read(cache,size)[tail:]==data[tail:]
    print(f'Stage31 EGL cap={cap}: compact plane lists, all masks, actual indirect dispatch, cache/fallback, stale job and guards PASS',flush=True)
print('Stage31 active planes by scene:',[len(active[slot]) for slot in range(N)],flush=True)
print('Stage31 EGL plane compaction PASS (not Vulkan)',flush=True)
