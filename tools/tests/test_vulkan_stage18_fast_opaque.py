#!/usr/bin/env python3
"""Execute bounded GPU slab allocation/copy in adapted Mesa EGL GLSL, not Vulkan."""
import runpy
import struct
from pathlib import Path
ns=runpy.run_path(str(Path(__file__).with_name('test_vulkan_stage17_cache.py')))
for key in ('buffer','use','bind','getsub','dispatch','barrier','err','u','V','count','emit','publish','scenes','expected','material','light','read','words','slot_table','guard'):
    globals()[key]=ns[key]
slots=[3,0,2,1,5,4]
J=len(slots)
counts=[len(expected[s]) for s in slots]
for cap in (8192,6,5):
    stride=(cap+1)&~1
    first=26
    end=first+stride*J
    faceWords=[guard]*(2*(end+3))
    bs=[buffer(0,struct.pack(f'{len(scenes)*V}H',*(v for b,_ in scenes for v in b))),
        buffer(1,slot_table([(0,0)]*len(scenes))),buffer(2,bytes(J*4)),
        buffer(3,words(faceWords)),buffer(4,words(material)),
        buffer(5,words([guard]*(4*len(scenes)))),buffer(6,words(slots)),
        buffer(7,words([guard]*(4*J))),buffer(8,bytes(V*len(scenes))),
        buffer(9,bytes(light)*len(scenes)),buffer(10,words([guard]*(J+2*J*cap+4)))]
    def params(start,fast=0):buffer(0,struct.pack('4I',start,J,cap,fast),0x8A11)
    use(count);params(0);dispatch(6,1,1);params(1);dispatch(192,J-1,1)
    barrier(0x2000|0x0200)
    # No intermediate readback or slot-range update; split Y dispatch.
    use(emit);params(0,first+1);dispatch(8,2,1)
    params(2,first+1);dispatch(8,J-2,1)
    barrier(0x2000|0x0200);assert err()==0
    assert read(bs[2],J)==counts
    commands=read(bs[7],J*4);actual=read(bs[3],len(faceWords))
    assert read(bs[5],4*len(scenes))==[guard]*(4*len(scenes))
    cursor=first
    for j,s in enumerate(slots):
        n=counts[j];cmd=commands[j*4:j*4+4]
        if n>cap:
            assert cmd==[0,0,0,0];continue
        assert cmd==[6,n,0,cursor]
        assert sorted(zip(actual[2*cursor:2*(cursor+n):2],actual[2*cursor+1:2*(cursor+n):2]))==expected[s]
        faceWords[2*cursor:2*(cursor+n)]=actual[2*cursor:2*(cursor+n)]
        cursor+=(n+1)&~1
    assert cursor<=end and actual==faceWords
    assert read(bs[10],J+2*J*cap+4)[-4:]==[guard]*4
    publishIds=[s if counts[j]<=cap and j!=0 else 0xffffffff for j,s in enumerate(slots)]
    buffer(6,words(publishIds));use(publish);params(0);dispatch(1,1,1)
    barrier(0x2000|0x0200);assert err()==0
    draws=read(bs[5],4*len(scenes))
    for j,s in enumerate(slots):
        assert draws[4*s:4*s+4]==(commands[4*j:4*j+4] if publishIds[j]!=0xffffffff else [guard]*4)
    print(f'Stage 18 GPU slab PASS: capacity={cap}, counts={counts}, used={cursor-first}/{end-first} rectangles, exact copy/guards/selective publish')
print('Stage 18 adapted GLSL fast opaque path: 3 multi-job scenarios PASS (not Vulkan)')
