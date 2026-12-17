#!/usr/bin/env python3
from pathlib import Path
import sys
root=Path(__file__).resolve().parents[1]
noise=(root/'src/world/generation/shared/OpenSimplex_FP32.inl').read_text().split('// V4 material contract')[0]
source='''#version 450
layout(local_size_x=32) in;
layout(std430,binding=0) readonly buffer Permutations {int permutation[2048];};
layout(std430,binding=1) readonly buffer Gradients {vec4 gradients[2048];};
struct LatticeNode {vec4 delta;ivec4 offsets;ivec4 next;};
layout(std430,binding=2) readonly buffer Nodes {LatticeNode nodes[];};
layout(std430,binding=3) readonly buffer Starts {int starts[8];};
layout(std430,binding=4) readonly buffer Heights {int heights[];};
struct Stamp {float x,y,z,rxz,ry;uint type,pad,pad2;};
layout(std430,binding=5) writeonly buffer Stamps {Stamp stamps[];};
layout(std430,binding=6) buffer State {uint stampCount,error;};
layout(push_constant) uniform Params {int region_x,region_z,chunk_x,chunk_z;uint seed,capacity;};
#define WG_CONST
'''+noise+'''
#define WG_INOUT(T) inout T
#define WG_UMUL(a,b,hi,lo) umulExtended(a,b,hi,lo)
void caveFailure(){atomicOr(error,1u);}
int caveHeight(int x,int z){int lx=x-(region_x-320),lz=z-(region_z-320);
 if(lx<0||lz<0||lx>=896||lz>=896){atomicOr(error,2u);return 0;}return heights[lz*896+lx];}
float caveNoise(float x,float y,float z){return open_simplex3(vec3(x,y,z));}
bool caveReachable(float x,float z,float radius){return x+radius>=float(chunk_x) && x-radius<=float(chunk_x+31) && z+radius>=float(chunk_z) && z-radius<=float(chunk_z+31);}
void caveEmit(float x,float y,float z,float rxz,float ry,uint type){
 precise float radius=rxz*(type>=2u?1.10:1.0);
 if(int(floor(x-radius))>chunk_x+31||int(ceil(x+radius))<chunk_x||int(floor(z-radius))>chunk_z+31||int(ceil(z+radius))<chunk_z)return;
 uint i=atomicAdd(stampCount,1u);if(i>=capacity){atomicOr(error,4u);return;}
 stamps[i]=Stamp(x,y,z,rxz,ry,type,0u,0u);
}
'''+(root/'src/world/generation/shared/Cave_Stamps_FP32.inl').read_text()+'''
int floorDiv(int x,int d){int q=x/d;return q-((x-q*d<0)?1:0);}
void main(){
 uint i=gl_GlobalInvocationID.x;
 if(i<196u){caveSpawnCell(region_x/64-5+int(i%14u),region_z/64-5+int(i/14u),seed);return;}
 i-=196u;int x0=floorDiv(region_x-64,144),z0=floorDiv(region_z-64,144);
 int w=floorDiv(region_x+320,144)-x0+1,h=floorDiv(region_z+320,144)-z0+1;
 if(i<uint(w*h)){caveSpawnSealed(x0+int(i%uint(w)),z0+int(i/uint(w)),seed);return;}
 i-=uint(w*h);
 int gx0=floorDiv(region_x-384,384),gz0=floorDiv(region_z-384,384);
 int gw=floorDiv(region_x+640,384)-gx0+1;
 int gh=floorDiv(region_z+640,384)-gz0+1;
 if(i<uint(gw*gh))caveSpawnGiant(gx0+int(i%uint(gw)),gz0+int(i/uint(gw)),seed);
}
'''
p=root/'assets/vulkan_shaders/worldgen_cave_stamps.comp'
if '--check' in sys.argv:assert p.read_text()==source,p
else:p.write_text(source)

# Dynamic stamp count stays on GPU; no CPU readback between emission and carving.
carve=(root/'assets/vulkan_shaders/worldgen_cave_carve.comp').read_text()
carve=carve.replace('float noise2d(', 'layout(std430,binding=6) readonly buffer StampStatus {uint generatedCount,generationError;};\nfloat noise2d(',1)
carve=carve.replace('if(si>=count) return;', 'if(generationError!=0u||si>=generatedCount||si>=65535u) return;')
p=root/'assets/vulkan_shaders/worldgen_cave_carve_generated.comp'
if '--check' in sys.argv:assert p.read_text()==carve,p
else:p.write_text(carve)
