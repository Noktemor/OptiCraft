#!/usr/bin/env python3
from pathlib import Path
import sys
root=Path(__file__).resolve().parents[1]
header=(root/'assets/vulkan_shaders/worldgen_region_height.comp').read_text().split('layout(std430,binding=3)')[0]
# Strip the standalone producer's write buffer/params, retain climate table ABI.
core=(root/'src/world/generation/shared/Climate_FP32.inl').read_text()+(root/'src/world/generation/shared/Terrain_FP32.inl').read_text()
source=header+'''layout(std430,binding=3) writeonly buffer Columns {ivec2 ranges[];};
layout(push_constant) uniform Params {int origin_x,origin_z,min_y,max_y;uint seed,ground;};
#define WG_INT8 int[8]
#define WG_FLOAT8 float[8]
#define WG_FLOAT9 float[9]
#define SKY_INOUT(type) inout type
'''+core+'''
float skyField(int field,float x,float z,int octaves,float frequency){
 precise float amp=1.0,sum=0.0,weight=0.0;
 for(int i=0;i<octaves;++i){precise float px=x*frequency,pz=z*frequency;sum+=noise2d(field,px,pz)*amp;weight+=amp;frequency*=2.0;amp*=0.5;}
 precise float result=sum/weight;return result;
}
float skyHeight(int x,int z){Raw raw;
 for(int f=0;f<8;++f)raw.value[f]=sampleField(f,float(x),float(z));
 return heightAt(raw,min_y,max_y);
}
'''+(root/'src/world/generation/shared/Sky_FP32.inl').read_text()+'''
void main(){uint i=gl_GlobalInvocationID.x;if(i>=1024u)return;
 SkyColumn c=skyColumn(origin_x+int(i%32u),origin_z+int(i/32u),seed,max_y,ground!=0u);
 for(int j=0;j<19;++j)ranges[i*19u+uint(j)]=c.ranges[j];
}
'''
baseSource=source
p=root/'assets/vulkan_shaders/worldgen_sky_columns.comp'
if '--check' in sys.argv:assert p.read_text()==source,p
else:p.write_text(source)

decor=baseSource[:baseSource.index('void main()')].replace('ivec2 ranges[]','ivec4 ranges[]')+r"""
int skyDiv(int x,int d){int q=x/d;return q-int(x-q*d<0);}
uvec2 decorMix(uvec2 h){h=skyMul(h^skyShift(h,30u),uvec2(0x1ce4e5b9u,0xbf58476du));h=skyMul(h^skyShift(h,27u),uvec2(0x133111ebu,0x94d049bbu));return h^skyShift(h,31u);}
uint decorVariant(int x,int z,uint seed){int cx=skyDiv(x,16),cz=skyDiv(z,16),tx=skyDiv(cx,6),tz=skyDiv(cz,6);uvec2 h=decorMix(uvec2(seed,11u<<16));h=decorMix(h^skyMul(skySigned(tx),uvec2(0x85ebca87u,0x9e3779b1u)));h=decorMix(h^skyMul(skySigned(tz),uvec2(0x27d4eb4fu,0xc2b2ae3du)));return (uint((cz-tz*6)*6+cx-tx*6)+skyMod(h,36u))%36u;}
void main(){uint i=gl_GlobalInvocationID.x;if(i>=2304u)return;
 for(uint j=0u;j<4u;++j)ranges[i*4u+j]=ivec4(1,0,0,0);
 int x=origin_x+int(i%48u)-8,z=origin_z+int(i/48u)-8,gx=skyDiv(x,13),gz=skyDiv(z,13);
 uvec2 anchor=skyHash(gx,gz,seed,0x5a71u);
 if(skyMod(skyShift(anchor,40u),100u)>=62u||x!=gx*13+6+int(skyMod(skyShift(anchor,8u),7u))-3||z!=gz*13+6+int(skyMod(skyShift(anchor,24u),7u))-3)return;
 uint handle=396u+decorVariant(x,z,seed);
 SkyColumn c=skyColumn(x,z,seed,max_y,ground!=0u);
 for(int a=1;a<19;++a){ivec2 value=c.ranges[a];int b=a-1;while(b>=0&&c.ranges[b].x>value.x){c.ranges[b+1]=c.ranges[b];--b;}c.ranges[b+1]=value;}
 ivec2 merged[4];int count=0;for(int a=0;a<19;++a){ivec2 r=c.ranges[a];if(r.x>r.y)continue;
  if(count>0&&r.x<=merged[count-1].y+1)merged[count-1].y=max(merged[count-1].y,r.y);
  else if(count<4)merged[count++]=r;else break;
 }
 uvec2 vine=skyHash(x,z,seed,0x5a75u);
 uint flags=uint(skyMod(skyHash(x,z,seed,0x5a74u),5u)==0u);
 if(skyMod(vine,100u)<58u)flags|=(3u+skyMod(skyShift(vine,12u),10u))<<8u;
 for(int a=0;a<count;++a)ranges[i*4u+uint(a)]=ivec4(merged[a],int(handle),int(flags));
}
"""
p=root/'assets/vulkan_shaders/worldgen_sky_decor.comp'
if '--check' in sys.argv:assert p.read_text()==decor,p
else:p.write_text(decor)
