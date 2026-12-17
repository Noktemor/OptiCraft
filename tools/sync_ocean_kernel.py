#!/usr/bin/env python3
from pathlib import Path
import sys
root=Path(__file__).resolve().parents[1]
flora=(root/'assets/vulkan_shaders/worldgen_flora_columns.comp').read_text()
a=flora.index('struct Layer');b=flora.index('const uint single_biome')
source=flora[:a]+'''layout(std430,binding=3) writeonly buffer Records {uvec4 records[];};
layout(push_constant) uniform Params {int origin_x,origin_z,min_y,max_y;uint seed,single_biome,selected_biome;};
'''+flora[b:flora.index('void main()')]+'''
void main(){uint i=gl_GlobalInvocationID.x;if(i>=1296u)return;
 int x=origin_x+int(i%36u)-2,z=origin_z+int(i/36u)-2;
 int gx=floraDiv(x,8),gz=floraDiv(z,8);uvec2 anchor=floraHash(gx,gz,seed,0x0ceau);
 records[i]=uvec4(0);
 if(floraMod(floraShift(anchor,40u),100u)>=70u||x!=gx*8+4+int(floraMod(floraShift(anchor,8u),5u))-2||z!=gz*8+4+int(floraMod(floraShift(anchor,24u),5u))-2)return;
 Terrain t=reconstruct(floraRaw(x,z),floraRaw(x+1,z),floraRaw(x,z+1),min_y,max_y);
 int h=int(floor(t.height));if(h>=61)return;
 uvec2 hash=floraHash(x,z,seed,0x0cebu);records[i]=uvec4(uint(h),classify(t)+1u,hash);
}
'''
source=source.replace('const uint single_biome=0u,selected_biome=0u;', '')
p=root/'assets/vulkan_shaders/worldgen_ocean_columns.comp'
if '--check' in sys.argv:assert p.read_text()==source,p
else:p.write_text(source)
