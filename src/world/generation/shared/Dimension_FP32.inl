// Shared CPU/GLSL dimension geometry. All world decisions use binary32.
// Fixed FP32 operation sequence: GPU sqrt/div implementations may differ by
// one ULP from CPU instructions. No platform intrinsic controls a world edge.
float dimensionReciprocal(float value){
 precise float r=uintBitsToFloat(0x7ef311c3u-floatBitsToUint(value));
 for(int i=0;i<4;++i){precise float product=value*r,correction=2.0f-product;r=r*correction;}
 return r;
}
float dimensionSqrt(float value){
 if(value<=0.0f)return 0.0f;
 precise float r=uintBitsToFloat((floatBitsToUint(value)>>1u)+0x1fc00000u);
 for(int i=0;i<4;++i){precise float reciprocal=dimensionReciprocal(r),quotient=value*reciprocal,sum=r+quotient;r=0.5f*sum;}
 return r;
}
int dimFloorDiv(int x,int d){int q=x/d;return q-int(x-q*d<0);}
// Deterministic expedition sites on a fraction of large outer islands.
uint dimensionRiftHash(uint v){
 v^=v>>16u;v*=0x7feb352du;v^=v>>15u;v*=0x846ca68bu;return v^(v>>16u);
}
struct EndShape {float top,bottom;int pillar;uint island,rift;};
EndShape dimensionEndShape(int x,int z,uint seed){
 EndShape shape;shape.top=0.0f;shape.bottom=0.0f;shape.pillar=-1;shape.island=0u;shape.rift=0u;
 for(int i=0;i<6;++i){int px=i==0?48:i==1||i==5?24:i==2||i==4?-24:-48;
  int pz=i==0||i==3?0:i<3?42:-42,dx=x-px,dz=z-pz;
  if(dx>=-3&&dx<=3&&dz>=-3&&dz<=3&&dx*dx+dz*dz<=9)shape.pillar=max(shape.pillar,84+(i%3)*6);
 }
 precise float fx=float(x),fz=float(z),distance2=fx*fx+fz*fz,d=dimensionSqrt(distance2),radius=0.0f;
 // The Rift's primary landmass is about 310 blocks in radius (288..332 with noise).
 // The empty annulus is absolute: no secondary island voxels may exist at r<=1000.
 precise float jitter=dimensionNoise2(0,fx*.009f,fz*.009f)*22.0f;
 precise float centralRadius=310.0f+jitter;
 if(distance2<centralRadius*centralRadius)radius=max(0.0f,(centralRadius-d)*0.0032258065f);
 if(distance2>1000000.0f){int cx=dimFloorDiv(x,105),cz=dimFloorDiv(z,105);
  for(int iz=-1;iz<=1;++iz)for(int ix=-1;ix<=1;++ix){
   uint h=seed^(uint(cx+ix)*0x9e3779b9u)^(uint(cz+iz)*0x85ebca6bu),a=h^(h>>16u);if(a%100u<24u)continue;
   int ox=(cx+ix)*105+52+int((a>>8u)%43u)-21,oz=(cz+iz)*105+52+int((a>>17u)%43u)-21;
   int ixDistance=x-ox,izDistance=z-oz,r=19+int(a%34u);
   // A point exactly on an integer circle is outside, on every device.
   if(ixDistance*ixDistance+izDistance*izDistance>=r*r)continue;
   // Radius >= 27 guarantees that the whole 35x13 foundation lies on the island.
   if(r>=27 && ixDistance>=-17 && ixDistance<=17 && izDistance>=-17 && izDistance<=17){
    uint signal=dimensionRiftHash(h^0xb71216afu);
    // Keep every existing observatory. Other slots add new, distinct sites.
    uint slot=signal&15u;
    uint kind=(signal&7u)==0u?1u:slot>=1u&&slot<=3u?slot+1u:0u;
    if(kind!=0u && (ox>1020||ox< -1020||oz>1020||oz< -1020||ox*ox+oz*oz>1040400)){
     int u=(signal&8u)!=0u?izDistance:ixDistance,v=(signal&8u)!=0u?ixDistance:izDistance;
     if(v>=-6&&v<=6)shape.rift=(1u+uint(u+17)+35u*uint(v+6))|((kind-1u)<<9u);
    }
   }
   precise float dx=float(ixDistance),dz=float(izDistance),distance=dimensionSqrt(dx*dx+dz*dz);
   precise float f=1.0f-distance*dimensionReciprocal(float(r));radius=max(radius,f);
  }
 }
 if(radius<=0.0f)return shape;
 shape.island=1u;shape.top=65.0f+dimensionNoise2(1,fx*.035f,fz*.035f)*5.0f;
 precise float thickness=3.0f+min(1.0f,radius*2.0f)*16.0f;shape.bottom=shape.top-thickness;return shape;
}
uint dimensionEndBlock(EndShape shape,int y,WG_DIM_IDS){
 if(y<24||y>112)return 0u;
 uint site=dimensionRiftVoxel(shape.rift,y);if(site==31u)return 0u;if(site!=0u)return ids[site-1u];
 if(shape.pillar>=0&&y>=63&&y<=shape.pillar)return ids[6];
 return shape.island!=0u&&float(y)<=shape.top&&float(y)>=shape.bottom?ids[5]:0u;
}
// Five deterministic Nether ecologies. Integer Voronoi sites keep both the
// native GPU kernel and the scalar CPU implementation in exact agreement.
uint dimensionNetherHash(int x,int z,uint seed){
 uint h=uint(x)*0x9e3779b9u ^ uint(z)*0x85ebca6bu ^ seed ^ 0x4e455448u;
 h^=h>>16u;h*=0x7feb352du;h^=h>>15u;h*=0x846ca68bu;return h^(h>>16u);
}
int dimensionNetherBiome(int x,int z,uint seed){
 const int cell=224,cx=dimFloorDiv(x,cell),cz=dimFloorDiv(z,cell);
 const int lx=x-cx*cell,lz=z-cz*cell;
 int best=2147483647,kind=0;
 for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx){
  uint h=dimensionNetherHash(cx+dx,cz+dz,seed);
  int sx=dx*cell+112+int(h&127u)-63,sz=dz*cell+112+int((h>>8u)&127u)-63;
  int ox=lx-sx,oz=lz-sz,dist=ox*ox+oz*oz;
  if(dist<best){best=dist;kind=int((h>>19u)%5u);}
 }
 return kind;
}
uint dimensionNetherOre(int x,int y,int z,uint seed){
 // 4x4x4 low-frequency mineral clusters, not one RNG draw per floating point voxel.
 uint h=dimensionNetherHash(dimFloorDiv(x,4),dimFloorDiv(z,4),seed ^ uint(dimFloorDiv(y,4))*0x27d4eb2du);
 if((h&255u)<3u && y>=38 && y<=170)return 19u; // ancient alloy
 if((h&63u)<4u && y>=35 && y<=230)return 13u; // quartz
 return 0u;
}
bool dimensionNetherBasalt(int x,int z){
 precise float fx=float(x),fz=float(z);
 return dimensionNoise2(1,fx*.011f,fz*.011f)>.45f;
}
uint dimensionNetherClassifyKnownBasalt(int x,int y,int z,uint seed,int biome,float density,int basalt,WG_DIM_IDS){
 if(density<=.06f)return y<=31?ids[4]:0u;
 // Low-probability ore pockets are embedded inside stone, never floating in air.
 if(density>.20f){
  uint ore=dimensionNetherOre(x,y,z,seed);
  if(ore!=0u)return ids[ore];
 }
 if(y<=35 && biome==4)return ids[11];
 if(y<=35 && (basalt<0?dimensionNetherBasalt(x,z):basalt!=0))return ids[3];
 if(density<.21f && y>=32 && y<=440){
  if(biome==1)return ids[7];     // red fungal forest soil
  if(biome==2)return ids[8];     // blue fungal forest soil
  if(biome==3)return ((x^z)&3)==0?ids[9]:ids[10]; // ash and soul silt
  if(biome==4)return ((x^z)&7)==0?ids[12]:ids[11]; // basalt delta / scoria
 }
 if(biome==4 && density<.45f)return ids[11];
 return ids[1];
}
uint dimensionNetherBlockWithBiome(int x,int y,int z,uint seed,int biome,WG_DIM_IDS){
 if(y<0||y>512)return 0u;
 if(y==0||y==512)return ids[0];
 // Preserve the legacy safe entry chamber and its floor.
 if(x>=-24&&x<=24&&z>=-24&&z<=24){
  if(y==59)return (x/12*12==x&&z/12*12==z)?ids[2]:ids[1];
  if(y>=60&&y<=78)return 0u;
 }
 precise float fx=float(x),fy=float(y),fz=float(z);
 precise float large=dimensionNoise3(0,vec3(fx*.027f,fy*.028f,fz*.027f));
 precise float detail=dimensionNoise3(1,vec3(fx*.075f,fy*.075f,fz*.075f));
 precise float boundary=max(0.0f,(24.0f-fy)*.033333335f)+max(0.0f,(fy-485.0f)*.045454547f);
 precise float density=large*.78f+detail*.22f+boundary*.70f;
 return dimensionNetherClassifyKnownBasalt(x,y,z,seed,biome,density,-1,ids);
}

// Convenience single-voxel API. Bulk column fills use WithBiome to avoid
// recomputing the nine-site Voronoi biome selection at every Y coordinate.
uint dimensionNetherBlock(int x,int y,int z,uint seed,WG_DIM_IDS){
 return dimensionNetherBlockWithBiome(x,y,z,seed,dimensionNetherBiome(x,z,seed),ids);
}
