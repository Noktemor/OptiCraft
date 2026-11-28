#!/usr/bin/env python3
"""GPU layer ABI -> river/cave pack -> original Base, using synthetic inputs and Mesa/EGL."""
import ctypes as C
import struct, re, subprocess, tempfile
from pathlib import Path
import test_vulkan_stage90_93_climate as gl
ROOT=gl.ROOT
with tempfile.TemporaryDirectory() as d:
 exe=Path(d)/'test'
 subprocess.run(['g++','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=undefined','-I'+str(ROOT/'src'),'-I'+str(ROOT/'external/opensimplex'),str(ROOT/'tools/tests/test_vulkan_stage122_125.cpp'),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
init=gl.program('worldgen_material_input.comp',b'uniform uint count,flags; uniform int sea; uniform uint water_floor; uniform int ys[9];')
river=gl.program('worldgen_river_pack.comp',b'uniform uint offset_x,offset_z;')
cave=gl.program('worldgen_cave_batch_column_pack.comp',b'uniform uint column,columns,count;')
code=(ROOT/'assets/vulkan_shaders/worldgen_material.comp').read_bytes()
code=re.sub(rb'layout\(push_constant, std430\) uniform Params \{.*?\};',b'uniform int uChunkX,uChunkZ,uChunkCount,uWorldMinY,uWorldMaxY; uniform uint uBlocks[10]; uniform uint uCertify; uniform uint uWorldSeed; uniform uint uGenerationAlgorithm;',code,flags=re.S)
sh=gl.create(0x91B9);src=C.c_char_p(code);gl.source(sh,1,C.byref(src),None);gl.compile_(sh);ok=gl.i();gl.getsh(sh,0x8B81,C.byref(ok));assert ok.value
base=gl.newprog();gl.attach(base,sh);gl.link(base);gl.getpr(base,0x8B82,C.byref(ok));assert ok.value
u1ui=gl.gl('glUniform1ui',None,[gl.i,gl.u]);i1v=gl.gl('glUniform1iv',None,[gl.i,gl.i,C.POINTER(gl.i)])
delete=gl.gl('glDeleteBuffers',None,[gl.i,C.POINTER(gl.u)])
def read(b,n):
 a=C.create_string_buffer(n);gl.bind(0x90D2,b);gl.getsub(0x90D2,0,n,a);assert gl.err()==0;return a.raw
def run(p,x,y=1,**kw):
 gl.use(p)
 for k,v in kw.items():u1ui(gl.loc(p,k.encode()),v)
 gl.dispatch(x,y,1);gl.barrier(0x2000|0x0200);assert gl.err()==0
def bind(slot,b):gl.bbase(0x90D2,slot,b)
def words(values):return struct.pack('<'+'I'*len(values),*(v&0xffffffff for v in values))
guard=b'\xa5'*64
layers=[(65.25+(i%11)*.125, i%39, 12|(34<<16)) for i in range(1024)]
layerbytes=b''.join(struct.pack('<fIII',*l,0) for l in layers)
profiles=[(int(i%3==0),67,63,40+(i%7),-2147483648,int(i%5==0)) for i in range(65536)]
profbytes=b''.join(struct.pack('<6i',*r) for r in profiles)
kindwords=[sum(((i*3+j+col)%5)<<(4*j) for j in range(8)) for col in range(3) for i in range(35968)]
k=35968+150*128;kindwords[k]=(kindwords[k]&~15)|9
kindbytes=words(kindwords)
buffers=[gl.buffer(0,layerbytes+guard),gl.buffer(1,bytes(16384)+guard),gl.buffer(2,b'\xcc'*(22539*4)+guard),gl.buffer(6,profbytes+guard),gl.buffer(7,kindbytes+guard)]
bl,bc,bm,br,bk=buffers
packed=0;materialvox=0
for ys,sky,with_river,with_cave,col in [([4,-5,0,1,-1,2,-2,3,-3],True,True,True,1),([0,4,-5],False,False,True,2),([0],False,False,False,0),([0],False,True,True,1)]:
 n=len(ys);flags=3 if sky else 1;size=(4107+n*2048)*4
 before=read(bm,22539*4+64);bind(0,bl);bind(1,bc);bind(2,bm)
 gl.use(init);gl.set_int(init,'sea',63);i1v(gl.loc(init,b'ys'),9,(gl.i*9)(*(ys+[0]*(9-n))))
 run(init,17,count=n,flags=flags,water_floor=4|(5<<16))
 expected=ys+[0]*(9-n)+[63,4|(5<<16)]
 expectedcols=b''.join(struct.pack('<fiII',h,int(__import__('math').floor(h)),b,flags) for h,b,_ in layers)
 assert read(bc,16384+64)==expectedcols+guard
 for _,_,layer in layers:expected.extend([2147483647,0,0,layer])
 expected.extend([0]*(n*2048));assert read(bm,22539*4+64)==words(expected)+before[size:]
 if with_river:
  bind(6,br);bind(7,bm);run(river,17,offset_x=224,offset_z=0)
  for i in range(1024):
   r,top,water,bed,_,_=profiles[(i//32)*256+224+i%32];expected[11+i*4:14+i*4]=[bed if r else 2147483647,water,top]
 if with_cave:
  bind(6,bk);bind(7,bm);run(cave,33,n+1,column=col,columns=3,count=n)
  for level,cy in enumerate(ys):
   for i in range(2048):
    y=cy*32+i//64
    if -150<=y<=130:
     row=(y+150)*64+i%64;w=0
     for j in range(16):
      k=(kindwords[col*35968+row*2+j//8]>>(4*(j%8)))&15
      v=(0,1,2,1,2)[k] if k<=4 else 3;w|=v<<(2*j)
     expected[4107+level*2048+i]=w
  packed+=n*32768
 assert read(bm,22539*4+64)==words(expected)+before[size:]
 if n==1:
  # Well-formed zero-noise tables exercise the consumer ABI, not ore parity.
  tmp=[gl.buffer(0,bytes(2048*4)),gl.buffer(1,bytes(2048*16)),gl.buffer(2,struct.pack('<4f8i',0,0,0,0,0,0,0,0,-1,-1,0,0)),gl.buffer(3,bytes(8*4))]
  def material(c,m):
   bind(4,c);bind(5,m);out=gl.buffer(6,bytes(n*(16384+1)*4)+guard);gl.use(base)
   for k,v in [('uChunkX',-1),('uChunkZ',-8),('uChunkCount',n),('uWorldMinY',-256),('uWorldMaxY',1024)]:gl.set_int(base,k,v)
   gl.u1v(gl.loc(base,b'uBlocks'),10,(gl.u*10)(*range(1,11)))
   run(base,n*512,uCertify=1);raw=read(out,n*(16384+1)*4+64);assert raw[-64:]==guard;delete(1,C.byref(out));return raw[:-64]
  a=material(bc,bm);refc=gl.buffer(4,expectedcols);refm=gl.buffer(5,words(expected));b=material(refc,refm);assert a==b
  cert=struct.unpack_from('<I',a,len(a)-4)[0];assert cert==(511 if with_cave else 512),(cert,with_cave)
  if with_cave:assert struct.unpack_from('<H',a)[0]==0xffff
  materialvox+=32768
  for buf in tmp+[refc,refm]:delete(1,C.byref(buf))
assert read(bl,len(layerbytes)+64)==layerbytes+guard;assert read(br,len(profbytes)+64)==profbytes+guard;assert read(bk,len(kindbytes)+64)==kindbytes+guard
for b in buffers:delete(1,C.byref(b))
print(f'4 exact GPU-built column inputs; {packed} cave-mask voxels; {materialvox} material IDs and certificate parity; inactive bytes, guards, fallback and reuse PASS')
