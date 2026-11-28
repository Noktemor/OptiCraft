#!/usr/bin/env python3
from pathlib import Path
import sys
root=Path(__file__).resolve().parents[1]
macros='#define WG_INT8 int[8]\n#define WG_FLOAT8 float[8]\n#define WG_FLOAT9 float[9]\n'
for file,shared,start in [('worldgen_climate.comp','Climate_FP32.inl','float noise2d'),('worldgen_terrain.comp','Terrain_FP32.inl','float expNegative')]:
 p=root/'assets/vulkan_shaders'/file;old=p.read_text()
 a=old.find('#define WG_INT8');a=old.index(start) if a<0 else a
 b=old.index('void main()',a)
 new=old[:a]+macros+(root/'src/world/generation/shared'/shared).read_text()+old[b:]
 if '--check' in sys.argv:assert new==old,file
 else:p.write_text(new)
# Standalone GPU producer: generates a regular coarse/halo height grid from seeded
# tables. No uploaded height field, layer reference or CPU terrain samples.
header=(root/'assets/vulkan_shaders/worldgen_climate.comp').read_text().split('struct Raw')[0]
header=header.replace('readonly buffer Lattices { Lattice lattice[]; };','readonly buffer Lattices { Lattice lattice[]; };')
new=header+'''struct Raw { float value[8]; };
struct Terrain { float height,slope,temperature,humidity,continental,erosion,weirdness,mountain; };
layout(std430,binding=3) writeonly buffer Heights { int heights[]; };
layout(push_constant) uniform Params { int origin_x,origin_z,step,width,min_y,max_y; };
'''+macros+(root/'src/world/generation/shared/Climate_FP32.inl').read_text()+(root/'src/world/generation/shared/Terrain_FP32.inl').read_text()+'''
void main(){
 uint i=gl_GlobalInvocationID.x;
 if(width<=0||width>1024||step<=0||step>32||i>=uint(width*width))return;
 float x=float(origin_x+int(i%uint(width))*step),z=float(origin_z+int(i/uint(width))*step);
 Raw r;for(int f=0;f<8;++f)r.value[f]=sampleField(f,x,z);
 heights[i]=int(floor(heightAt(r,min_y,max_y)));
}
'''
p=root/'assets/vulkan_shaders/worldgen_region_height.comp'
if '--check' in sys.argv:assert p.read_text()==new,p
else:p.write_text(new)
