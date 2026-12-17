#!/usr/bin/env python3
from pathlib import Path
import sys
root=Path(__file__).resolve().parents[1]
directory=root/'assets/vulkan_shaders'
flora=(directory/'worldgen_flora_columns.comp').read_text()
a=flora.index('struct Layer');b=flora.index('const uint single_biome')
base=flora[:a]+'''struct DecorColumn {float height,slope;uint biome,surface;};
layout(std430,binding=3) writeonly buffer Columns {DecorColumn columns[];};
layout(std430,binding=4) readonly buffer Caves {uint caveKinds[];};
layout(push_constant) uniform Params {int origin_x,origin_z,min_y,max_y;uint seed;int first_y,last_y;uint single_biome,selected_biome;};
'''+flora[b:flora.index('void main()')]
overlay=(directory/'worldgen_overlay.comp').read_text()
trees=overlay[overlay.index('struct Candidate'):overlay.index('bool nativeVillageTerritory')]
sky=(directory/'worldgen_sky_columns.comp').read_text()
sky=sky[sky.index('float skyField('):sky.index('void main()')]
source=base+trees+'''
bool decorGrid(int x,int z,int cell,int jitter,uint salt,uint chance){
 int gx=fd(x,cell),gz=fd(z,cell);uvec2 hash=floraHash(gx,gz,seed,salt);uint span=uint(jitter*2+1);
 return floraMod(floraShift(hash,40u),100u)<chance&&x==gx*cell+cell/2+int(floraMod(floraShift(hash,8u),span))-jitter&&z==gz*cell+cell/2+int(floraMod(floraShift(hash,24u),span))-jitter;
}
void main(){uint i=gl_GlobalInvocationID.x;if(i>=2304u)return;
 int x=origin_x+int(i%48u)-8,z=origin_z+int(i/48u)-8;
 Terrain t=reconstruct(floraRaw(x,z),floraRaw(x+1,z),floraRaw(x,z+1),min_y,max_y);
 int height=int(floor(t.height));uint biome=classify(t),surface=surfaceBlock(t,biome,x,z),flags=0u;
 bool land=height>=63&&height<=max_y-20&&height+44>=first_y&&height<=last_y;
 if(land){
  uvec2 rng=floraHash(x,z,seed,2u);uint unused=floraRoll(rng),treeRoll=floraRoll(rng);
  Candidate candidate=Candidate(x,height,z,biome,1u,uint(t.slope<=4.0f),uint(treeRoll==0u),0u);
  if(selectTree(candidate,seed)!=0xffffffffu){
   flags|=0x20000u;
  }
 }
 if(first_y<=130&&last_y>=-150&&decorGrid(x,z,11,3,0xca7eu,68u)){
  int run=0;uint previous=0u;
  for(int y=-150;y<=131;++y){uint index=uint(y+150)*2304u+i,kind=y<=130?(caveKinds[index/8u]>>((index%8u)*4u))&15u:0u;
   bool dry=kind==1u||kind==3u;
   if(dry){if(run==0)previous=y>-150?(caveKinds[(index-2304u)/8u]>>(((index-2304u)%8u)*4u))&15u:0u;++run;}
   else{if(run>=9&&previous==0u&&y-run-1<=height){flags|=0x40000u;break;}run=0;}
  }
 }
 columns[i]=DecorColumn(t.height,t.slope,biome,surface|flags);
}
'''
source=source.replace('const uint single_biome=0u,selected_biome=0u;', '')
p=directory/'worldgen_decor_columns.comp'
if '--check' in sys.argv:assert p.read_text()==source,p
else:p.write_text(source)
shared=(root/'src/world/generation/shared/Flora_FP32.inl').read_text()
shared=shared[:shared.index('uint floraPlant(')]
header='''#version 450
layout(local_size_x=64) in;
struct DecorColumn {float height,slope;uint biome,surface;};
struct Profile {int river,top,water,bed,fall,lake;};
layout(std430,binding=0) readonly buffer Columns {DecorColumn columns[];};
layout(std430,binding=1) readonly buffer Caves {uint kinds[];};
layout(std430,binding=2) readonly buffer Rivers {Profile profiles[];};
layout(std430,binding=3) writeonly buffer Records {ivec4 records[];};
layout(push_constant) uniform Params {int x,z;uint seed;};
#define WG_FLORA_CONST const
#define WG_INOUT(T) inout T
'''+shared+'''
uint kindAt(uint anchor,int y){if(y< -150||y>130)return 0u;uint i=uint(y+150)*2304u+anchor;return(kinds[i/8u]>>((i%8u)*4u))&15u;}
'''
ground=header+'''
layout(std430,binding=4) readonly buffer Sites {ivec4 sites[];};
layout(std430,binding=5) buffer Status {uint error;};
'''+trees+'''
void main(){uint i=gl_GlobalInvocationID.x;if(i>=2304u)return;
 DecorColumn c=columns[i];int h=int(floor(c.height));records[i]=ivec4(h,-1,0,0);
 if((c.surface&0x20000u)==0u)return;
 Profile p=profiles[i];if(p.top==(-2147483647-1)){atomicOr(error,64u);return;}
 uint surface=c.surface&65535u;
 if(p.river!=0&&h>p.bed){if(h<=p.water)surface=7u;else if(h<=p.top)surface=0u;}
 if(kindAt(i,h)!=0u)return;
 if(surface==0u||surface==7u||surface==14u||surface==49u||surface==42u||surface==13u)return;
 if((surface==4u||surface==12u)&&c.biome!=9u&&c.biome!=32u&&c.biome!=31u)return;
 int wx=x+int(i%48u)-8,wz=z+int(i/48u)-8;
 for(int site=0;site<4;++site){ivec4 s=sites[site];if(s.z<=0)continue;ivec2 d=ivec2(wx,wz)-s.xy;if(d.x*d.x+d.y*d.y<=s.z*s.z)return;}
 uvec2 rng=floraHash(wx,wz,seed,2u);uint unused=floraRoll(rng),roll=floraRoll(rng);
 Candidate candidate=Candidate(wx,h,wz,c.biome,1u,uint(c.slope<=4.0f),uint(roll==0u),0u);
 uint handle=selectTree(candidate,seed);records[i]=ivec4(h,int(handle),int(handle!=0xffffffffu&&handle/36u==1u),int(c.biome));
}
'''
glow=header+'''
layout(std430,binding=4) buffer Status {uint error;};
uvec2 glowSeed(int x,int y,int z){uvec2 h=floraHash(x,z,seed,0xca7fu);h^=floraMul(floraSigned(y),uvec2(0x6659fd93u,0xd6e8feb8u));h^=floraShift(h,31u);h=floraMul(h,uvec2(0x133111ebu,0x94d049bbu));return h^floraShift(h,33u);}
void main(){uint i=gl_GlobalInvocationID.x;if(i>=2304u)return;
 for(uint j=0u;j<32u;++j)records[i*32u+j]=ivec4(1,0,0,0);
 DecorColumn c=columns[i];if((c.surface&0x40000u)==0u)return;
 Profile p=profiles[i];if(p.top==(-2147483647-1)){atomicOr(error,64u);return;}
 int wx=x+int(i%48u)-8,wz=z+int(i/48u)-8,run=0,used=0;
 for(int y=-150;y<=131;++y){uint kind=kindAt(i,y);bool dry=y<=130&&(kind==1u||kind==3u);
  if(dry){++run;continue;}
  int floor=y-run-1,ceiling=y;
  if(run>=9&&kindAt(i,floor)==0u&&floor<=int(floor(c.height))&&!(p.river!=0&&floor>p.bed&&(floor<=p.water||floor<=p.top))){
   if(used>=32){atomicOr(error,32u);return;}
   uvec2 hash=glowSeed(wx,floor,wz);records[i*32u+uint(used++)]=ivec4(floor,ceiling,hash);
  }
  run=0;
 }
}
'''
# Avoid shadowing the GLSL floor() builtin with a local variable.
glow=glow.replace('int floor=y-run-1,ceiling=y;','int floorY=y-run-1,ceiling=y;').replace('kindAt(i,floor)','kindAt(i,floorY)').replace('floor<=int(floor(c.height))','floorY<=int(floor(c.height))').replace('floor>p.bed','floorY>p.bed').replace('floor<=p.water','floorY<=p.water').replace('floor<=p.top','floorY<=p.top').replace('glowSeed(wx,floor,wz)','glowSeed(wx,floorY,wz)').replace('ivec4(floor,ceiling,hash)','ivec4(floorY,ceiling,hash)')
for name,source in [('worldgen_decor_trees.comp',ground),('worldgen_decor_glowwood.comp',glow)]:
 p=directory/name
 if '--check' in sys.argv:assert p.read_text()==source,p
 else:p.write_text(source)
