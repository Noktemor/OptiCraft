#!/usr/bin/env python3
"""Production resident shader: preview roof clipping and opaque ceiling seed suppression.
Mesa EGL, not a native Vulkan execution test."""
from pathlib import Path
resident_helper=Path(__file__).with_name('test_vulkan_stage46_resident_light.py').read_text()
exec(resident_helper[resident_helper.index('helper='):resident_helper.index("\ncpp=r'''")],globals())
exec(resident_helper[resident_helper.index('dirs='):resident_helper.index('with tempfile.TemporaryDirectory() as td:')],globals())
# Uniform ID words, plus a dense wall in the core. Keep the old block nibble.
bits=[0xffffffff]*2048;bits[0]&=~((1<<7)|(1<<8))
core=(0,0,0);ceiling=4
full=[core]+[(x,y,z) for x in range(-1,2) for z in range(-1,2) for y in range(-1,ceiling+1) if (x,y,z)!=core]
for cutoff in (2,4,5):
 def opaque(c):return (c[1]==1 and (c[0],c[2])!=(0,0)) or (c[1]==cutoff and (c[0],c[2])==(0,0))
 clipped=[c for c in full if c[1]<=1 or ((c[0],c[2])==(0,0) and c[1]<=cutoff)]
 def run(coords, suppress=False):
  n=len(coords);slots=[];jobs=[];blocks=[guard]*7;masks=[]
  for j,c in enumerate(coords):
   ns=[coords.index(add(c,d)) if add(c,d) in coords else 0xffffffff for d in dirs]
   jobs.extend([j,*ns,0]);flags=32|64|256;word=0
   if opaque(c):
    flags&=~64;word=len(blocks)
    # Mixed opaque IDs in only the highest plane, everything below is air.
    blocks.extend([0]*(16384-512)+[0x00080007]*512)
   if c==core:
    flags&=~64;word=len(blocks)
    a=[7 if y==15 and x<16 else 0 for y in range(32) for z in range(32) for x in range(32)]
    blocks.extend(a[i]|a[i+1]<<16 for i in range(0,N,2))
   slots.extend([word,0,0,1,*[(32*v)&0xffffffff for v in c],flags,*ns,0,0x07070707])
   masks.extend([0xffffffff if c[1]==ceiling and not (suppress and opaque(c)) else 0]*32)
  scratch=[guard]*(2*n*W+19)
  hs=[buffer(binding,a) for binding,a in [(0,blocks),(1,slots),(2,jobs),(3,bits+masks),(4,scratch),(9,[guard])]]
  u1ui(loc(prog,b'jobCount'),n);u1ui(loc(prog,b'readBank'),4);u1ui(loc(prog,b'writeBank'),1);dispatch(4,n,1);barrier(0x2200)
  direct=read(hs[4],len(scratch))[n*W:(n+1)*W]
  if any(masks):
   for step in range(14):
    bank=1^(step&1);u1ui(loc(prog,b'readBank'),5+bank);u1ui(loc(prog,b'writeBank'),bank^1);dispatch(128,n,1);barrier(0x2000)
  barrier(0x2200);assert err()==0
  out=read(hs[4],len(scratch));assert out[-19:]==[guard]*19
  for h in hs:delete(1,C.byref(h))
  return direct,out[n*W:(n+1)*W]
 a=run(full);b=run(clipped,True);assert a==b
 assert all((w&0x0f0f0f0f)==0x07070707 for w in b[1])
 if cutoff>ceiling:assert any(w&0xf0f0f0f0 for w in b[1]) and any(w==0x07070707 for w in b[0])
 else:assert all(w==0x07070707 for w in b[1])
 print(f'Stage146 cutoff={cutoff}: {len(full)} -> {len(clipped)} jobs, {N} direct and {N} final bytes identical')
