#!/usr/bin/env python3
"""Actual overlay compute body via Mesa/EGL, not native Vulkan."""
from pathlib import Path
helper=Path(__file__).with_name('test_vulkan_stage90_93_climate.py').read_text()
exec(helper[:helper.index('# Use production C++ export')],globals())
# Overlay uses std430 in its push layout; adapt only that declaration.
shader=(ROOT/'assets/vulkan_shaders/worldgen_overlay.comp').read_bytes()
shader=re.sub(rb'layout\(push_constant,std430\) uniform Params \{.*?\};',b'uniform uint taskCount;uniform uint blockBase;uniform uint metaBase;uniform uint nativeFloraOffset;uniform int nativeOriginY,nativeOriginX,nativeOriginZ;uniform uint nativeVillageOffset;',shader,flags=re.S)
s=create(0x91B9);src=C.c_char_p(shader);source(s,1,C.byref(src),None);compile_(s);ok=i();getsh(s,0x8B81,C.byref(ok))
if not ok.value:
 log=C.create_string_buffer(8192);getlog(s,len(log),None,log);raise RuntimeError(log.value.decode())
p=newprog();attach(p,s);link(p);getpr(p,0x8B82,C.byref(ok));assert ok.value;use(p)
u1ui=gl('glUniform1ui',None,[i,u]);delete=gl('glDeleteBuffers',None,[i,C.POINTER(u)])
u1ui(loc(p,b'taskCount'),0x80000003);u1ui(loc(p,b'blockBase'),0);u1ui(loc(p,b'metaBase'),0)
r=random.Random(145);offset=8192+1024+3*8192;guard=0xdeadbeef
pack=lambda a:struct.pack('<%dI'%len(a),*a)
for case in range(160):
 n=case%12+1;ids=r.sample(range(65536),n)
 if case==0:ids=[0]
 if case==1:ids=[65535,0]
 plane=ids+[r.choice(ids) for _ in range(1024-len(ids))];r.shuffle(plane)
 if case==2:plane=[7]*1023+[0]
 words=[0xaabbccdd]*15872+[plane[k]|plane[k+1]<<16 for k in range(0,1024,2)]
 handles=[buffer(k,pack(a)) for k,a in enumerate([words,[guard],[guard],[guard],[guard]*(offset+9+4)])]
 dispatch(1,1,1);barrier(0x2200);assert err()==0
 out=(u*(offset+13))();bind(0x90D2,handles[4]);getsub(0x90D2,0,C.sizeof(out),out)
 expected=set(plane);count=out[offset];assert count==(len(expected) if len(expected)<=8 else 0)
 if count:assert set(out[offset+1:offset+1+count])==expected
 assert all(v==guard for v in out[:offset]) and list(out[-4:])==[guard]*4
 for h in handles:delete(1,C.byref(h))
print('Stage145 roof palette: 160 planes, 163840 IDs, overflow and scratch guards PASS (Mesa EGL)')
