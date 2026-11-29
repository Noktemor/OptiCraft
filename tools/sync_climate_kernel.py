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
layout(push_constant) uniform Params { int origin_x,origin_z,step,width,min_y,max_y; int rect_x,rect_z,rect_w,rect_h; };
'''+macros+(root/'src/world/generation/shared/Climate_FP32.inl').read_text()+(root/'src/world/generation/shared/Terrain_FP32.inl').read_text()+'''
void main(){
 uint i=gl_GlobalInvocationID.x;
 if(width<=0||width>1024||step<=0||step>32)return;
 if(rect_w>0){
  if(rect_h<=0||rect_x<0||rect_z<0||rect_x+rect_w>width||rect_z+rect_h>width||i>=uint(rect_w*rect_h))return;
  i=uint((rect_z+int(i/uint(rect_w)))*width+rect_x+int(i%uint(rect_w)));
 }else if(i>=uint(width*width))return;
 float x=float(origin_x+int(i%uint(width))*step),z=float(origin_z+int(i/uint(width))*step);
 // heightAt consumes only continentalness, erosion, hills, detail and
 // mountain. Do not evaluate temperature, humidity or weirdness here.
 // Explicit constant field IDs also let the driver specialize octave loops.
 Raw r;r.value[0]=0.0;r.value[1]=0.0;r.value[4]=0.0;
 r.value[2]=sampleField(2,x,z);r.value[3]=sampleField(3,x,z);
 r.value[5]=sampleField(5,x,z);r.value[6]=sampleField(6,x,z);
 r.value[7]=sampleField(7,x,z);
 heights[i]=int(floor(heightAt(r,min_y,max_y)));
}
'''
p=root/'assets/vulkan_shaders/worldgen_region_height.comp'
if '--check' in sys.argv:assert p.read_text()==new,p
else:p.write_text(new)
