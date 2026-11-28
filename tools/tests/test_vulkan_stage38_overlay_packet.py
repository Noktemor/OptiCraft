#!/usr/bin/env python3
"""Production packet compiler/reducer under UBSan + actual adapted overlay GLSL in EGL.
No Vulkan submission or hardware benchmark is implied by this test."""
import ctypes as C
from pathlib import Path
import random
import re
import struct
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
# Reuse existing headless EGL initialization only (no other shader tests).
helper = (Path(__file__).with_name('test_vulkan_stage14.py')).read_text()
exec(helper[:helper.index('def ',helper.index('err=gl('))], globals())
text = (root/'assets/vulkan_shaders/worldgen_overlay.comp').read_text()
text = re.sub(r'layout\(push_constant,std430\) uniform Params \{.*?\};',
              'uniform uint taskCount, blockBase, metaBase, nativeFloraOffset; uniform int nativeOriginY,nativeOriginX,nativeOriginZ;uniform uint nativeVillageOffset;', text, flags=re.S)
sh=create(0x91B9); raw=C.c_char_p(text.encode()); source(sh,1,C.byref(raw),None);compile_(sh)
ok=i();getsh(sh,0x8B81,C.byref(ok))
if not ok.value:
    log=C.create_string_buffer(8192);getlog(sh,len(log),None,log);raise RuntimeError(log.value.decode())
prog=newprog();attach(prog,sh);link(prog);getpr(prog,0x8B82,C.byref(ok))
if not ok.value:
    getProgramLog=gl('glGetProgramInfoLog',None,[u,i,C.POINTER(i),C.c_void_p]);log=C.create_string_buffer(16384);getProgramLog(prog,len(log),None,log);raise RuntimeError(log.value.decode())
use(prog)
u1ui=gl('glUniform1ui',None,[i,u]); delete=gl('glDeleteBuffers',None,[i,C.POINTER(u)])
def pack(a): return struct.pack('<%dI'%len(a),*a)
def buffer(slot,a):
    raw=C.create_string_buffer(pack(a));b=u();genbuf(1,C.byref(b));bind(0x90D2,b)
    bdata(0x90D2,len(raw)-1,raw,0x88E8);bbase(0x90D2,slot,b);return b

def read(b,n):
    raw=(u*n)();bind(0x90D2,b);getsub(0x90D2,0,n*4,raw);return list(raw)

# Actual production C++ compiler and reducer, not a duplicate Python packet builder.
cpp=r'''
#include "world/generation/Generation_Overlay_Packet.h"
#include <iostream>
#include <cassert>
int main(){
    uint32_t n; std::cin.read(reinterpret_cast<char*>(&n),4);
    std::vector<uint32_t> ops(n), blocks(16384), meta(8192);
    auto read=[](auto& a){std::cin.read(reinterpret_cast<char*>(a.data()),a.size()*4);};
    read(ops); read(blocks); read(meta); assert(std::cin);
    Generation_Overlay_Packet p; assert(p.compile(ops));
    uint32_t count=p.tasks.size();
    std::vector<uint32_t> changes;
    for(auto t:p.tasks) changes.push_back(p.apply(std::span<const uint32_t>(p.commands).subspan(t.begin,t.end-t.begin),blocks[t.group*2],blocks[t.group*2+1],meta[t.group]));
    std::cout.write(reinterpret_cast<char*>(&count),4);
    auto write=[](const auto& a){std::cout.write(reinterpret_cast<const char*>(a.data()),a.size()*sizeof(a[0]));};
    write(p.tasks);write(p.commands);write(blocks);write(meta);write(changes);
}
'''
rng=random.Random(38); V=32768; guard=0xdeadbeef

def op(v,b,meta=False):return (v<<16)|b|(0x80000000 if meta else 0)
def pairs(a):return [a[j]|a[j+1]<<16 for j in range(0,V,2)]
def metas(a):return [sum(a[j+k]<<(8*k) for k in range(4)) for j in range(0,V,4)]
with tempfile.TemporaryDirectory() as td:
    path=Path(td);(path/'test.cpp').write_text(cpp)
    subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(root/'src'),str(path/'test.cpp'),'-o',str(path/'test')],check=True)
    total=0
    for scene in range(8):
        ids=[rng.randrange(65536) if scene%2 else 7 for _ in range(V)]
        meta=[rng.randrange(256) if scene%3 else 0 for _ in range(V)]
        ops=[]
        if scene==1: ops=[op(32767,65535),op(32767,255,True),op(32767,65535),op(32767,0,True)]
        elif scene==2: ops=[op(0,8),op(1,255,True),op(2,9),op(3,44,True),op(0,7)]*1000
        elif scene==3: ops=[op(v,0) for v in range(V)]
        elif scene==4: ops=[op(v,255,True) for v in reversed(range(V))]
        elif scene>=5: ops=[op(rng.randrange(V),rng.randrange(256 if k%3==0 else 65536),k%3==0) for k in range(20000)]
        before_b=pairs(ids);before_m=metas(meta)
        # Independent sequential oracle, including changed-ID metadata reset.
        changes=[0]*8192
        for w in ops:
            v=(w>>16)&32767;val=w&65535
            if w>>31:
                changes[v//4]+=meta[v]!=(val&255);meta[v]=val&255
            elif ids[v]!=val:
                changes[v//4]+=1;ids[v]=val;meta[v]=0
        expected_b=pairs(ids);expected_m=metas(meta)
        raw=subprocess.check_output([str(path/'test')],input=pack([len(ops)]+ops+before_b+before_m))
        vals=list(struct.unpack('<%dI'%(len(raw)//4),raw));n=vals[0];tasks=vals[1:1+n*3];start=1+n*3;cmds=vals[start:start+len(ops)];start+=len(ops)
        groups=tasks[::3]; assert groups==sorted(set(groups))
        expected_groups={}
        for w in ops:expected_groups.setdefault((w>>18)&8191,[]).append(w)
        assert groups==sorted(expected_groups)
        last=0
        for g,b,e in zip(groups,tasks[1::3],tasks[2::3]):
            assert b==last and cmds[b:e]==expected_groups[g];last=e
        assert last==len(ops)
        expected_changes=[changes[g] for g in groups]
        assert vals[start:]==expected_b+expected_m+expected_changes
        # Nonzero offsets and sentinels detect accidental writes outside a chunk.
        bo,mo=7,11
        bs=[buffer(0,[guard]*bo+before_b+[guard]*5),buffer(1,[guard]*mo+before_m+[guard]*5),buffer(2,tasks or [guard]),buffer(3,cmds or [guard]),buffer(4,[guard]*(n+5))]
        for name,value in [('taskCount',n),('blockBase',bo),('metaBase',mo)]:u1ui(loc(prog,name.encode()),value)
        # Deliberately dispatch an extra workgroup to verify taskCount bounds.
        dispatch((n+63)//64+1,1,1);barrier(0x2000|0x0200);assert err()==0
        assert read(bs[0],bo+16384+5)==[guard]*bo+expected_b+[guard]*5
        assert read(bs[1],mo+8192+5)==[guard]*mo+expected_m+[guard]*5
        assert read(bs[4],n+5)==expected_changes+[guard]*5
        for b in bs:delete(1,C.byref(b))
        total+=V
        print(f'Stage38 scene {scene}: {len(ops)} commands, {n} owners; CPU/GPU parity and guards PASS',flush=True)
    print(f'Stage38: {total} block/meta comparisons; stable grouping and edit counts PASS')
