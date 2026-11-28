#!/usr/bin/env python3
"""Compare complete GPU-produced stamp multisets with shared CPU FP32 producer."""
import ctypes as C
import struct,subprocess,tempfile
from pathlib import Path
import test_gpu_worldgen_parity as gl
from test_vulkan_stage90_93_climate import program,set_int
root=Path(__file__).resolve().parents[2]
cpp=r'''
#include "world/generation/Cave_Stamps_FP32.h"
#include "world/generation/Cave_Network.h"
extern "C" int generate(const int* p,const float* g,const Gpu_Fp32_Material::Node* nodes,int count,const int* starts,const int* heights,int rx,int rz,int cx,int cz,unsigned seed,Gpu_Cave_Dispatch::Stamp* out){
 Gpu_Noise_Tables t;for(int i=0;i<2048;++i)t.permutation[i]=p[i];for(int i=0;i<8192;++i)t.gradients[i]=g[i];for(int i=0;i<8;++i)t.starts[i]=starts[i];
 for(int i=0;i<count;++i){Gpu_Lattice_Node v{};v.delta[0]=nodes[i].dx;v.delta[1]=nodes[i].dy;v.delta[2]=nodes[i].dz;for(int j=0;j<4;++j){v.offsets[j]=nodes[i].offsets[j];v.next[j]=nodes[i].next[j];}t.nodes.push_back(v);}
 Worldgen_FP32::CaveStamps kernel(t,{heights,896*896},rx,rz,cx,cz);kernel.generate(seed);
 if(kernel.stamps.size()>65535)return -1;std::copy(kernel.stamps.begin(),kernel.stamps.end(),out);return int(kernel.stamps.size());
}
extern "C" void production(unsigned seed,int rx,int rz,int cx,int cz,unsigned* kinds,Gpu_Cave_Dispatch::Tables* tables){
 Cave_Network network(seed,[=](int x,int z){return 64+(((x-(rx-320))/32+(z-(rz-320))/32)%20);},63);
 network.use_fp32_contract(true);network.export_gpu_tables(*tables);
 for(int y=-150;y<=130;++y)for(int z=0;z<32;++z)for(int x=0;x<32;x+=8){
  unsigned word=0;for(int k=0;k<8;++k)word|=unsigned(network.kind_at(cx+x+k,y,cz+z))<<(k*4);
  kinds[((y+150)*32+z)*4+x/8]=word;
 }
}

'''
with tempfile.TemporaryDirectory() as d:
 d=Path(d);(d/'test.cpp').write_text(cpp)
 subprocess.run(['cc','-O2','-fPIC','-c',str(root/'external/opensimplex/OpenSimplex2S.c'),'-o',str(d/'noise.o')],check=True)
 subprocess.run(['c++','-std=c++20','-O3','-march=native','-ffp-contract=fast','-shared','-fPIC','-I'+str(root/'src'),'-I'+str(root/'external/opensimplex'),str(d/'test.cpp'),str(root/'src/world/generation/Cave_Network.cpp'),str(d/'noise.o'),'-o',str(d/'test.so')],check=True)
 lib=C.CDLL(str(d/'test.so'));lib.generate.argtypes=[C.c_void_p]*3+[C.c_int]+[C.c_void_p]*2+[C.c_int]*4+[C.c_uint,C.c_void_p]
 carve=program('worldgen_cave_carve.comp',b'uniform int origin_x,origin_z,sea;uniform uint count;')
 resolve=program('worldgen_cave_resolve.comp',b'uniform int origin_x,origin_z,sea;uniform uint count;')
 lib.production.argtypes=[C.c_uint]+[C.c_int]*4+[C.c_void_p]*2
 p=program('worldgen_cave_stamps.comp',b'uniform int region_x,region_z,chunk_x,chunk_z;uniform uint seed,capacity;')
 for seed,rx,rz,cx,cz in [(1,0,0,0,0),(42,0,0,96,128),(4202026,-256,-256,-32,-32),(12345,-512,256,-512,256)]:
  grad=gl.lib.newOpenSimplexGradients(gl.env,seed)
  perm=[grad.contents.perm[x] for x in range(2048)]
  grads=[q for ix in range(2048) for q in (grad.contents.grad3[ix].x,grad.contents.grad3[ix].y,grad.contents.grad3[ix].z,0.)]
  idx={};nodes=[]
  def add(ptr):
   if not ptr:return -1
   addr=C.addressof(ptr.contents)
   if addr in idx:return idx[addr]
   k=len(nodes);idx[addr]=k;nodes.append(None);n=ptr.contents;f=add(n.fail);s=add(n.success)
   nodes[k]=struct.pack('<4f8i',n.dxr,n.dyr,n.dzr,0.,n.xrv,n.yrv,n.zrv,0,f,s,0,0);return k
  starts=[add(gl.env.contents.lookup3[i]) for i in range(8)]
  heights=[64+(x//32+z//32)%20 for z in range(896) for x in range(896)]
  raw=[struct.pack('<2048i',*perm),struct.pack('<8192f',*grads),b''.join(nodes),struct.pack('<8i',*starts),struct.pack('<%di'%len(heights),*heights)]
  bs=[gl.buffer(i,v) for i,v in enumerate(raw)]
  capacity=65535;guard=b'\xa5'*32;out=gl.buffer(5,bytes(capacity*32)+guard);state=gl.buffer(6,bytes(8))
  gl.use(p)
  for name,value in [('region_x',rx),('region_z',rz),('chunk_x',cx),('chunk_z',cz)]:set_int(p,name,value)
  for name,value in [('seed',seed),('capacity',capacity)]:gl.u1v(gl.loc(p,name.encode()),1,(gl.u*1)(value))
  gl.dispatch(8,1,1);gl.barrier(0x2000)
  status=(gl.u*2)();gl.bind(0x90D2,state);gl.getsub(0x90D2,0,8,status);assert status[1]==0,list(status)
  gpu=C.create_string_buffer(capacity*32+32);gl.bind(0x90D2,out);gl.getsub(0x90D2,0,len(gpu),gpu);assert gpu.raw[-32:]==guard
  args=[C.create_string_buffer(v) for v in raw];cpu=C.create_string_buffer(capacity*32)
  count=lib.generate(args[0],args[1],args[2],len(nodes),args[3],args[4],rx,rz,cx,cz,seed,cpu)
  assert count==status[0],(seed,count,status[0])
  a=sorted(gpu.raw[i*32:i*32+32] for i in range(count));b=sorted(cpu.raw[i*32:i*32+32] for i in range(count))
  bad=sum(x!=y for x,y in zip(a,b));assert not bad,(seed,count,bad)
  print(f'Seed {seed}: {count} GPU-generated cave stamps bit-exact, origin {cx},{cz}',flush=True)

  # Compare production Cave_Network voxel classifications, not just shared stamps.
  expected=C.create_string_buffer(35968*4);tables=C.create_string_buffer(2048*4+2048*16+32*32)
  lib.production(seed,rx,rz,cx,cz,expected,tables)
  tableBytes=tables.raw;inputs=[gl.buffer(0,tableBytes[:8192]),gl.buffer(1,tableBytes[8192:40960]),gl.buffer(2,tableBytes[40960:])]
  inputs.append(gl.buffer(3,gpu.raw[:count*32]))
  halo=[64+(((cx+x-1-(rx-320))//32+(cz+z-1-(rz-320))//32)%20) for z in range(34) for x in range(34)]
  inputs.append(gl.buffer(4,struct.pack('<1156i',*halo)));mask=gl.buffer(5,bytes(8992*8));kinds=gl.buffer(6,bytes(35968*4))
  for shader,groups in [(carve,count),(resolve,562)]:
   gl.use(shader)
   for name,value in [('origin_x',cx),('origin_z',cz),('sea',63)]:set_int(shader,name,value)
   gl.u1v(gl.loc(shader,b'count'),1,(gl.u*1)(count));gl.dispatch(groups,1,1);gl.barrier(0x2000)
  actual=C.create_string_buffer(35968*4);gl.bind(0x90D2,kinds);gl.getsub(0x90D2,0,len(actual),actual)
  assert expected.raw==actual.raw,(seed,'production cave voxel mismatch')
  print(f'Seed {seed}: 287744 production CPU cave kinds exactly match GPU',flush=True)
