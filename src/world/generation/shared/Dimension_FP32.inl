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
struct EndShape {float top,bottom;int pillar;uint island;};
EndShape dimensionEndShape(int x,int z,uint seed){
 EndShape shape;shape.top=0.0f;shape.bottom=0.0f;shape.pillar=-1;shape.island=0u;
 for(int i=0;i<6;++i){int px=i==0?48:i==1||i==5?24:i==2||i==4?-24:-48;
  int pz=i==0||i==3?0:i<3?42:-42,dx=x-px,dz=z-pz;
  if(dx>=-3&&dx<=3&&dz>=-3&&dz<=3&&dx*dx+dz*dz<=9)shape.pillar=max(shape.pillar,84+(i%3)*6);
 }
 precise float fx=float(x),fz=float(z),distance2=fx*fx+fz*fz,d=dimensionSqrt(distance2),radius=0.0f;
 precise float jitter=dimensionNoise2(0,fx*.019f,fz*.019f)*8.0f;
 precise float centralRadius=85.0f+jitter;
 if(distance2<centralRadius*centralRadius)radius=max(0.0f,(centralRadius-d)*0.011764706f);
 if(d>160.0f){int cx=dimFloorDiv(x,105),cz=dimFloorDiv(z,105);
  for(int iz=-1;iz<=1;++iz)for(int ix=-1;ix<=1;++ix){
   uint h=seed^(uint(cx+ix)*0x9e3779b9u)^(uint(cz+iz)*0x85ebca6bu),a=h^(h>>16u);if(a%100u<24u)continue;
   int ox=(cx+ix)*105+52+int((a>>8u)%43u)-21,oz=(cz+iz)*105+52+int((a>>17u)%43u)-21;
   int ixDistance=x-ox,izDistance=z-oz,r=19+int(a%34u);
   // A point exactly on an integer circle is outside, on every device.
   if(ixDistance*ixDistance+izDistance*izDistance>=r*r)continue;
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
 if(shape.pillar>=0&&y>=63&&y<=shape.pillar)return ids[6];
 return shape.island!=0u&&float(y)<=shape.top&&float(y)>=shape.bottom?ids[5]:0u;
}
uint dimensionNetherBlock(int x,int y,int z,WG_DIM_IDS){
 if(y<0||y>512)return 0u;if(y==0||y==512)return ids[0];
 if(x>=-24&&x<=24&&z>=-24&&z<=24){
  if(y==59)return (x/12*12==x&&z/12*12==z)?ids[2]:ids[1];if(y>=60&&y<=78)return 0u;
 }
 precise float fx=float(x),fy=float(y),fz=float(z);
 precise float large=dimensionNoise3(0,vec3(fx*.027f,fy*.028f,fz*.027f));
 precise float detail=dimensionNoise3(1,vec3(fx*.075f,fy*.075f,fz*.075f));
 precise float boundary=max(0.0f,(24.0f-fy)*0.033333335f)+max(0.0f,(fy-485.0f)*0.045454547f);
 precise float density=large*.78f+detail*.22f+boundary*.70f;
 if(density<=.06f)return y<=31?ids[4]:0u;
 if(y<=35&&dimensionNoise2(1,fx*.011f,fz*.011f)>.45f)return ids[3];return ids[1];
}
