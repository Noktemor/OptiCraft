#!/usr/bin/env python3
"""Execute GPU flood/accumulation/basin generation against independent heapq CPU."""
import ctypes as C
import heapq
import math
import random
import struct
import test_vulkan_stage90_93_climate as gl
NAMES=b'uniform int width,sea;uniform uint budget,reset;'
p=gl.program('worldgen_river_graph.comp',NAMES)
u1ui=gl.gl('glUniform1ui',None,[gl.i,gl.u])
delete=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])

def reference(width,sea,h,s):
 n=width*width;parent=[-1]*n;filled=[0.]*n;order=[];q=[]
 def neighbors(c):
  x,z=c%width,c//width
  for dz,dx in ((-1,-1),(-1,0),(-1,1),(0,-1),(0,1),(1,-1),(1,0),(1,1)):
   xx,zz=x+dx,z+dz
   if 0<=xx<width and 0<=zz<width:yield zz*width+xx
 for c in range(n):
  if h[c]<=sea or c%width in (0,width-1) or c//width in (0,width-1):
   parent[c]=-2;filled[c]=s[c];heapq.heappush(q,(s[c],c))
 while q:
  level,c=heapq.heappop(q);order.append(c)
  for v in neighbors(c):
   if parent[v]!=-1:continue
   parent[v]=c;filled[v]=max(s[v],level);heapq.heappush(q,(filled[v],v))
 area=[1]*n
 for c in reversed(order):
  if parent[c]>=0:area[parent[c]]+=area[c]
 basin=[-1]*n;basins=[]
 for c in range(n):
  if basin[c]>=0 or h[c]<=sea or filled[c]<=s[c]+.5:continue
  b=len(basins);spill=filled[c];bottom=s[c];stack=[c];basin[c]=b
  while stack:
   v=stack.pop();bottom=min(bottom,s[v])
   for w in neighbors(v):
    if basin[w]>=0 or h[w]<=sea or filled[w]<=s[w]+.5 or filled[w]!=spill:continue
    basin[w]=b;stack.append(w)
  basins.append([spill,bottom,0])
 for c in range(n):
  v=parent[c]
  if v>=0 and basin[v]>=0 and basin[v]!=basin[c]:basins[basin[v]][2]+=area[c]
 f32=lambda f:struct.unpack('<f',struct.pack('<f',f))[0]
 levels=[-1e30 if inflow<400 else f32(bottom+min(f32(spill-bottom),f32(1.5*f32(1.+f32(math.log2(f32(inflow/400.))))))) for spill,bottom,inflow in basins]
 graph=[]
 for c in range(n):
  wet=basin[c]>=0 and s[c]<levels[basin[c]]
  graph.extend((area[c],int(wet),math.floor(levels[basin[c]]) if wet else 0))
 return parent,filled,area,basin,order,graph

def read(b,n):
 raw=C.create_string_buffer(n);gl.bind(0x90D2,b);gl.getsub(0x90D2,0,n,raw);return raw.raw

total_lakes=0
for width,mode,compact in [(8,0,False),(32,1,False),(64,2,False),(96,3,False),(768,4,False),(96,5,False),(8,0,True),(64,2,True),(96,3,True),(768,4,True),(96,5,True),(768,0,True)]:
 n=width*width;rng=random.Random(218+mode)
 h=[(60 if mode==0 else 80+(x*x+z*z)//100 if mode==1 else rng.randrange(45,95) if mode==2 else 100+(x-z)//8 if mode==4 else 80+int(25*math.sin(x*.1)*math.cos(z*.1))) for z in range(-width//2,width//2) for x in range(-width//2,width//2)]
 if mode==5:
  # A closed low ring with a large inner hill: external catchment drains into
  # the basin, exercising nonzero lake inflow and the logarithmic lake level.
  h=[]
  for z in range(width):
   for x in range(width):
    r=max(abs(x-width//2),abs(z-width//2))
    h.append(100 if r>40 else 90 if r>34 else 70 if r>28 else 110+r)
 # Quantized smooth input exercises plateaus, negative heights and basins.
 s=[float(v) for v in h];sea=40 if mode==1 else 63
 expected=reference(width,sea,h,s)
 guard=b'\xa5'*32
 sizes=[n*4,n*4,n*16,n*12+((n+31)//32)*4,n*16,32,n*12]
 data=[struct.pack('<%di'%n,*h),struct.pack('<%df'%n,*s)]+[bytes(size) for size in sizes[2:]]
 bs=[gl.buffer(i,d+guard) for i,d in enumerate(data)]
 gl.use(p);gl.set_int(p,'width',width);gl.set_int(p,'sea',sea)
 u1ui(gl.loc(p,b'reset'),1);u1ui(gl.loc(p,b'budget'),4096)
 gl.dispatch((n+63)//64,1,1);gl.barrier(0x2000)
 u1ui(gl.loc(p,b'reset'),7 if compact else 6);gl.dispatch((n+63)//64,1,1);gl.barrier(0x2000)
 u1ui(gl.loc(p,b'reset'),0)
 for _ in range((8*n+32+4095)//4096):gl.dispatch(1,1,1);gl.barrier(0x2000)
 for phase in (2,3,4,5):
  u1ui(gl.loc(p,b'reset'),phase);gl.dispatch(1 if phase==5 else (n+63)//64,1,1);gl.barrier(0x2000)
 state=struct.unpack('<8I',read(bs[5],32));assert state[0]==7 and state[-2:]==(0,1),state
 cells=list(struct.iter_unpack('<fiii',read(bs[2],n*16)))
 assert [c[0] for c in cells]==expected[1],(width,'filled')
 assert [c[1] for c in cells]==expected[0],(width,'parent')
 assert [c[2] for c in cells]==expected[2],(width,'area')
 assert [c[3] for c in cells]==expected[3],(width,'basin')
 got=list(struct.unpack('<%di'%n,read(bs[3],n*8)[n*4:]))
 if compact:
  interior={c for c in range(n) if 0<c%width<width-1 and 0<c//width<width-1 and h[c]<=sea and all(h[c+dz*width+dx]<=sea for dz,dx in ((-1,-1),(-1,0),(-1,1),(0,-1),(0,1),(1,-1),(1,0),(1,1)))}
  assert set(got[:len(interior)])==interior
  assert got[len(interior):]==[c for c in expected[4] if c not in interior],(width,'active order')
 else:assert got==expected[4],(width,'order')
 actual=struct.unpack('<%di'%(n*3),read(bs[6],n*12));assert list(actual)==expected[5],(width,'graph')
 total_lakes+=sum(actual[1::3])
 for b,size in zip(bs,sizes):assert read(b,size+32)[-32:]==guard
 print(f'GPU river {width}x{width} compact={compact}: exact parents/active order/area/basins/lake IDs; guards intact',flush=True)
 for b in bs:delete(1,C.byref(b))

assert total_lakes>0, "Lake tests never exercised wet basins"
print(f"Wet lake cells checked: {total_lakes}")
