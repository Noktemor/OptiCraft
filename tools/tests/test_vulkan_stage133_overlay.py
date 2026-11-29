#!/usr/bin/env python3
"""Certified compact snapshots: production C++ packets + existing overlay GLSL."""
from pathlib import Path
import random, struct, subprocess, tempfile
helper=Path(__file__).with_name('test_vulkan_stage38_overlay_packet.py')
exec(helper.read_text().split('# Actual production C++ compiler')[0],globals())
cpp=r'''
#include "world/generation/Gpu_Overlay_Work.h"
#include <iostream>
#include <cassert>
int main(){
    uint32_t n;std::cin.read(reinterpret_cast<char*>(&n),4);
    std::vector<uint32_t> ops(n);std::cin.read(reinterpret_cast<char*>(ops.data()),n*4);
    Gpu_Overlay_Work work;assert(work.prepare_certified_snapshot(0,ops));
    assert(work.valid_certified_snapshot_input());
    uint32_t counts[2]{uint32_t(work.packet.tasks.size()),uint32_t(work.packet.commands.size())};
    std::cout.write(reinterpret_cast<const char*>(counts),8);
    std::cout.write(reinterpret_cast<const char*>(work.packet.tasks.data()),counts[0]*12);
    std::cout.write(reinterpret_cast<const char*>(work.packet.commands.data()),counts[1]*4);
}
'''
rng=random.Random(133); V=32768; guard=0xdeadbeef
with tempfile.TemporaryDirectory() as d:
    p=Path(d);(p/'test.cpp').write_text(cpp)
    subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(root/'src'),str(p/'test.cpp'),'-o',str(p/'test')],check=True)
    total=0; old=0; new=0
    for scene in range(10):
        ids=[rng.randrange(32) for _ in range(V)];meta=[0]*V
        def blocks():return [ids[j]|ids[j+1]<<16 for j in range(0,V,2)]
        def metas():return [sum(meta[j+k]<<(8*k) for k in range(4)) for j in range(0,V,4)]
        before=blocks();ops=[]
        if scene==1:ops=[0x80000000|(32767<<16)|7,32767<<16|ids[-1]]
        elif scene==2:ops=[0x80000000|(v<<16) for v in range(V)]
        elif scene>2:
            for j in range(60000):
                v=rng.randrange(V if scene%2 else 2048)
                ops.append((v<<16)|(rng.randrange(32) if j%3 else 0x80000000|rng.randrange(256)))
        for op in ops:
            v=(op>>16)&32767
            if op>>31:meta[v]=op&255
            elif ids[v]!=(op&65535):ids[v]=op&65535;meta[v]=0
        raw=subprocess.check_output([str(p/'test')],input=pack([len(ops)]+ops))
        vals=list(struct.unpack('<%dI'%(len(raw)//4),raw)); n,k=vals[:2];tasks=vals[2:2+3*n];cmds=vals[2+3*n:]
        assert len(cmds)==k<=len(ops)
        bo,mo=7,11
        bs=[buffer(0,[guard]*bo+before+[guard]*5),buffer(1,[guard]*mo+[0]*8192+[guard]*5),buffer(2,tasks or [guard]),buffer(3,cmds or [guard]),buffer(4,[guard]*(n+5))]
        for name,value in [('taskCount',n),('blockBase',bo),('metaBase',mo)]:u1ui(loc(prog,name.encode()),value)
        dispatch((n+63)//64+1,1,1);barrier(0x2000|0x0200);assert err()==0
        assert read(bs[0],bo+16384+5)==[guard]*bo+blocks()+[guard]*5
        assert read(bs[1],mo+8192+5)==[guard]*mo+metas()+[guard]*5
        assert read(bs[4],n+5)[n:]==[guard]*5
        for b in bs:delete(1,C.byref(b))
        total+=V;old+=len(ops);new+=k
    print(f'Stage133: {total} GPU final voxel comparisons, {old} -> {new} words, guards PASS')
