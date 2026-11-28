#!/usr/bin/env python3
from pathlib import Path
import sys,re
root=Path(__file__).resolve().parents[1]
header=(root/'assets/vulkan_shaders/worldgen_region_height.comp').read_text().split('layout(std430,binding=3)')[0]
terrain=(root/'src/world/generation/shared/Terrain_FP32.inl').read_text()
layer=(root/'src/world/generation/shared/Layers_FP32.inl').read_text()
a=layer.index('float smoothCurve(');b=layer.index('bool nearOcean(',a);layer=layer[:a]+layer[b:]
source=header+'''struct Layer {float height;uint biome,packed_layers,pad;};
struct Profile {int river,top,water,bed,fall,lake;};
layout(std430,binding=3) readonly buffer Layers {Layer layers[];};
layout(std430,binding=4) readonly buffer Rivers {Profile profiles[];};
layout(std430,binding=5) readonly buffer Caves {uint kinds[];};
layout(std430,binding=6) writeonly buffer Records {uvec4 records[];};
layout(push_constant) uniform Params {int origin_x,origin_z,offset_x,offset_z,min_y,max_y;uint seed;};
const uint single_biome=0u,selected_biome=0u;
#define WG_INT8 int[8]
#define WG_FLOAT8 float[8]
#define WG_FLOAT9 float[9]
#define WG_LAYER_CONST const
'''+(root/'src/world/generation/shared/Climate_FP32.inl').read_text()+terrain+layer+'''
Raw floraRaw(int x,int z){Raw raw;for(int f=0;f<8;++f)raw.value[f]=sampleField(f,float(x),float(z));return raw;}
uint floraBiome(int x,int z){Terrain t=reconstruct(floraRaw(x,z),floraRaw(x+1,z),floraRaw(x,z+1),min_y,max_y);return classify(t);}
#define WG_FLORA_CONST const
#define WG_FLORA_ARRAY uint[]
#define WG_INOUT(T) inout T
'''+(root/'src/world/generation/shared/Flora_FP32.inl').read_text()+'''
void main(){uint i=gl_GlobalInvocationID.x;if(i>=1024u)return;
 Layer layer=layers[i];int h=int(floor(layer.height));uint surface=layer.packed_layers&65535u;
 Profile river=profiles[(offset_z+int(i/32u))*256+offset_x+int(i%32u)];
 if(river.river!=0&&h>river.bed){if(h<=river.water)surface=7u;else if(h<=river.top)surface=0u;}
 if(surface!=0u&&surface!=7u&&h>=-150&&h<=130){uint index=uint(h+150)*1024u+i,kind=(kinds[index/8u]>>((index%8u)*4u))&15u;if(kind!=0u)surface=(kind==2u||kind==4u)?7u:0u;}
 records[i]=floraRecord(origin_x+int(i%32u),origin_z+int(i/32u),seed,h,layer.biome,surface,max_y);
}
'''
p=root/'assets/vulkan_shaders/worldgen_flora_columns.comp'
if '--check' in sys.argv:assert p.read_text()==source,p
else:p.write_text(source)
