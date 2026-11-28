#!/usr/bin/env python3
"""Bitwise CPU/compute comparison using real OpenSimplex tables and shared code."""
import ctypes as C
import random
import re
import struct
import subprocess
import tempfile
from pathlib import Path
import test_gpu_worldgen_parity as gl
root=Path(__file__).resolve().parents[2]
subprocess.run(['python3',str(root/'tools/sync_worldgen_kernel.py'),'--check'],check=True)
wrapper=r'''
#include "world/generation/OpenSimplex_FP32.h"
extern "C" void evaluate(const int* p,const float* g,const Gpu_Fp32_Material::Node* n,int count,const int* starts,const float* xyz,float* out,int samples){
 Gpu_Noise_Tables t;
 for(int i=0;i<2048;++i)t.permutation[i]=p[i];
 for(int i=0;i<8192;++i)t.gradients[i]=g[i];
 for(int i=0;i<8;++i)t.starts[i]=starts[i];
 for(int i=0;i<count;++i){Gpu_Lattice_Node v{};v.delta[0]=n[i].dx;v.delta[1]=n[i].dy;v.delta[2]=n[i].dz;for(int j=0;j<4;++j){v.offsets[j]=n[i].offsets[j];v.next[j]=n[i].next[j];}t.nodes.push_back(v);}
 Worldgen_FP32::Kernel k;if(!k.initialize(t))return;
 for(int i=0;i<samples;++i)out[i]=k.open_simplex3(glm::vec3(xyz[3*i],xyz[3*i+1],xyz[3*i+2]));
}
'''
noise_wrapper = wrapper
wrapper += noise_wrapper.replace('void evaluate(', 'void evaluateMaterial(').replace('out[i]=k.open_simplex3(glm::vec3(xyz[3*i],xyz[3*i+1],xyz[3*i+2]));', 'out[i]=float(k.sharedMaterial(int(xyz[3*i]),int(xyz[3*i+1]),int(xyz[3*i+2]),5+i%300,uint32_t(i%12),{1,2,3,4,5,6,7,8,9,10}));')
wrapper += wrapper[wrapper.index('extern "C" void evaluateMaterial'):].replace('void evaluateMaterial(', 'void evaluateChunk(').replace('5+i%300,uint32_t(i%12)', '120-int(xyz[3*i+1]),4u')
with tempfile.TemporaryDirectory() as td:
 p=Path(td);(p/'test.cpp').write_text(wrapper)
 subprocess.run(['c++','-std=c++20','-O3','-ffp-contract=fast','-march=native','-shared','-fPIC','-I'+str(root/'src'),str(p/'test.cpp'),'-o',str(p/'test.so')],check=True)
 lib=C.CDLL(str(p/'test.so'));lib.evaluate.argtypes=[C.c_void_p]*3+[C.c_int]+[C.c_void_p]*3+[C.c_int]
 shader=(root/'assets/vulkan_shaders/worldgen_material.comp').read_text()
 shader=shader[:shader.index('layout(push_constant')]+'#define WG_CONST\n#define WG_IDS uint ids[10]\n'+(root/'src/world/generation/shared/OpenSimplex_FP32.inl').read_text()+'''\nlayout(std430,binding=7) readonly buffer Points {vec4 points[];};
 void main(){uint i=gl_GlobalInvocationID.x;materials[i]=floatBitsToUint(open_simplex3(points[i].xyz));}'''
 sh=gl.create(0x91B9);s=C.c_char_p(shader.encode());gl.source(sh,1,C.byref(s),None);gl.compile_(sh);ok=gl.i();gl.getsh(sh,0x8B81,C.byref(ok));assert ok.value
 prog=gl.newprog();gl.attach(prog,sh);gl.link(prog);gl.getpr(prog,0x8B82,C.byref(ok));assert ok.value;gl.use(prog)
 noise_program=prog
 for seed in (1,14594,287617,4202026):
  grad=gl.lib.newOpenSimplexGradients(gl.env,seed)
  gl.perm=[grad.contents.perm[x] for x in range(2048)]
  gl.grads=[q for ix in range(2048) for q in (grad.contents.grad3[ix].x,grad.contents.grad3[ix].y,grad.contents.grad3[ix].z,0.)]
  idx={};gl.nodes=[]
  def add(ptr):
   if not ptr:return -1
   addr=C.addressof(ptr.contents)
   if addr in idx:return idx[addr]
   k=len(gl.nodes);idx[addr]=k;gl.nodes.append(None);n=ptr.contents
   f=add(n.fail);success=add(n.success)
   gl.nodes[k]=struct.pack('<4f8i',n.dxr,n.dyr,n.dzr,0.,n.xrv,n.yrv,n.zrv,0,f,success,0,0)
   return k
  gl.starts=[add(gl.env.contents.lookup3[x]) for x in range(8)]
  gl.use(noise_program)
  # The imported integration test exposes its final real seed tables.
  buffers=[gl.buffer(0,struct.pack('<2048i',*gl.perm)),gl.buffer(1,struct.pack('<8192f',*gl.grads)),gl.buffer(2,b''.join(gl.nodes)),gl.buffer(3,struct.pack('<8i',*gl.starts))]
  rng=random.Random(216);points=[]
  for scale in (1.,32.,32768.,1000000.):
   for _ in range(8192):points.append(tuple(rng.uniform(-scale,scale) for _ in range(3)))
  points=[tuple(C.c_float(v).value for v in pt) for pt in points]
  count=len(points);buffers.append(gl.buffer(6,b'\0'*(count*4)));buffers.append(gl.buffer(7,b''.join(struct.pack('<4f',*pt,0.) for pt in points)))
  gl.dispatch(count//64,1,1);gl.barrier(0x2000);gpu=(C.c_uint*count)();gl.bind(0x90D2,buffers[-2]);gl.getsub(0x90D2,0,count*4,gpu)
  raw=[C.create_string_buffer(v) for v in (struct.pack('<2048i',*gl.perm),struct.pack('<8192f',*gl.grads),b''.join(gl.nodes),struct.pack('<8i',*gl.starts),b''.join(struct.pack('<3f',*pt) for pt in points))]
  cpu=(C.c_float*count)();lib.evaluate(raw[0],raw[1],raw[2],len(gl.nodes),raw[3],raw[4],cpu,count)
  bits=struct.unpack('<'+str(count)+'I',bytes(cpu));bad=[i for i in range(count) if bits[i]!=gpu[i]]
  assert not bad, f'{len(bad)} bitwise mismatches; first {bad[:8]}'
  print(f'Shared FP32 OpenSimplex: {count} CPU/GPU results bit-exact')

  # Recompile the same compute harness to exercise the shared material decisions.
  material_shader=shader.replace('materials[i]=floatBitsToUint(open_simplex3(points[i].xyz));','uint ids[10]=uint[10](1,2,3,4,5,6,7,8,9,10);materials[i]=sharedMaterial(int(points[i].x),int(points[i].y),int(points[i].z),5+int(i%300u),i%12u,ids);')
  sh=gl.create(0x91B9);s=C.c_char_p(material_shader.encode());gl.source(sh,1,C.byref(s),None);gl.compile_(sh);gl.getsh(sh,0x8B81,C.byref(ok));assert ok.value
  prog=gl.newprog();gl.attach(prog,sh);gl.link(prog);gl.getpr(prog,0x8B82,C.byref(ok));assert ok.value;gl.use(prog)
  gl.dispatch(count//64,1,1);gl.barrier(0x2000);gl.bind(0x90D2,buffers[-2]);gl.getsub(0x90D2,0,count*4,gpu)
  lib.evaluateMaterial.argtypes=lib.evaluate.argtypes
  lib.evaluateMaterial(raw[0],raw[1],raw[2],len(gl.nodes),raw[3],raw[4],cpu,count)
  bad=[i for i in range(count) if int(cpu[i])!=gpu[i]]
  assert not bad,f'{len(bad)} material mismatches: {bad[:8]}'
  print(f'Shared FP32 materials: {count} CPU/GPU IDs exact')

  # Execute the complete production Vulkan material shader, including packing.
  actual=(root/'assets/vulkan_shaders/worldgen_material.comp').read_text()
  actual=re.sub(r'layout\(push_constant, std430\) uniform Params \{.*?\};','uniform int uChunkX,uChunkZ,uChunkCount,uWorldMinY,uWorldMaxY; uniform uint uBlocks[10],uCertify,uWorldSeed,uGenerationAlgorithm;',actual,flags=re.S)
  sh=gl.create(0x91B9);s=C.c_char_p(actual.encode());gl.source(sh,1,C.byref(s),None);gl.compile_(sh);gl.getsh(sh,0x8B81,C.byref(ok));assert ok.value
  actual_program=gl.newprog();gl.attach(actual_program,sh);gl.link(actual_program);gl.getpr(actual_program,0x8B82,C.byref(ok));assert ok.value;gl.use(actual_program)
  for name,value in (('uChunkX',-7),('uChunkZ',9),('uChunkCount',1),('uWorldMinY',-256),('uWorldMaxY',1024)):
   gl.u1i(gl.loc(actual_program,name.encode()),value)
  for name,value in (('uGenerationAlgorithm',4),('uCertify',0),('uWorldSeed',seed)):
   gl.u1v(gl.loc(actual_program,name.encode()),1,(gl.u*1)(value))
  gl.u1v(gl.loc(actual_program,b'uBlocks'),10,(gl.u*10)(*range(1,11)))
  extra=[gl.buffer(4,struct.pack('<fiII',120.,120,4,0)*1024),gl.buffer(5,struct.pack('<9i',*([0]*9))),gl.buffer(6,b'\0'*(32768*4))]
  gl.dispatch(512,1,1);gl.barrier(0x2000);packed=(gl.u*16384)();gl.bind(0x90D2,extra[-1]);gl.getsub(0x90D2,0,65536,packed)
  xyz=C.create_string_buffer(b''.join(struct.pack('<3f',-224+i%32,i//1024,288+(i//32)%32) for i in range(32768)))
  lib.evaluateChunk.argtypes=lib.evaluate.argtypes
  lib.evaluateChunk(raw[0],raw[1],raw[2],len(gl.nodes),raw[3],xyz,cpu,32768)
  assert all(((packed[i//2]>>((i%2)*16))&65535)==int(cpu[i]) for i in range(32768)), 'Production packed material mismatch'
  print('V4 production shader: 32768 packed material IDs exact')
  # Certification path: prepared river profiles and cave masks, no CPU oracle.
  payload=[0]*9+[63,12]
  for c in range(1024):payload.extend([5 if c%3==0 else 2147483647,10,15,1|(1<<16)])
  for word in range(2048):payload.append(sum(((word*16+lane)%3)<<(lane*2) for lane in range(16)))
  base_buffers=[gl.buffer(4,struct.pack('<fiII',120.,120,4,1)*1024),gl.buffer(5,struct.pack('<'+str(len(payload))+'I',*payload)),gl.buffer(6,b'\0'*(16385*4))]
  gl.u1v(gl.loc(actual_program,b'uCertify'),1,(gl.u*1)(1))
  gl.dispatch(512,1,1);gl.barrier(0x2000);certified=(gl.u*16385)();gl.bind(0x90D2,base_buffers[-1]);gl.getsub(0x90D2,0,16385*4,certified)
  for i in range(32768):
   y=i//1024;c=i%1024;kind=i%3
   expected=int(cpu[i])
   if c%3==0 and y>5 and y<=15:expected=12 if y<=10 else 0
   elif kind:expected=0 if kind==1 else 12
   assert ((certified[i//2]>>((i%2)*16))&65535)==expected,(seed,i,expected)
  assert certified[16384]==512, certified[16384]
  print('V4 base shader: river/cave composition exact; full GPU certificate')
