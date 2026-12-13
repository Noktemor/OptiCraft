// Canonical sky-column geometry. One main island and 18 satellites; no native
// transcendental pow/sin/cos instructions and no 64-bit shader requirement.
uvec2 skyMul(uvec2 a,uvec2 b){uint hi,lo;umulExtended(a.x,b.x,hi,lo);return uvec2(lo,hi+a.x*b.y+a.y*b.x);}
uvec2 skySigned(int x){return uvec2(uint(x),x<0?0xffffffffu:0u);}
uvec2 skyShift(uvec2 a,uint n){return n>=32u?uvec2(a.y>>(n-32u),0u):uvec2((a.x>>n)|(a.y<<(32u-n)),a.y>>n);}
uvec2 skyHash(int x,int z,uint seed,uint salt){
 uvec2 h=uvec2(seed,0u)^skyMul(skySigned(x),uvec2(0x85ebca87u,0x9e3779b1u))^skyMul(skySigned(z),uvec2(0x27d4eb4fu,0xc2b2ae3du))^skyMul(uvec2(salt,0u),uvec2(0x9e3779f9u,0x165667b1u));
 h^=skyShift(h,29u);h=skyMul(h,uvec2(0x1ce4e5b9u,0xbf58476du));h.x^=h.y;return h;
}
uint skyMod(uvec2 h,uint n){uint base=((0xffffffffu%n)+1u)%n;return ((h.y%n)*base+h.x%n)%n;}
float skySin(float x){
 precise float r=x-floor((x+3.141592653589793f)/6.283185307179586f)*6.283185307179586f,r2=r*r;
 precise float p=-1.0f/39916800.0f;p=p*r2+1.0f/362880.0f;p=p*r2-1.0f/5040.0f;p=p*r2+1.0f/120.0f;p=p*r2-1.0f/6.0f;
 precise float result=r*(1.0f+r2*p);return result;
}
float skyCos(float x){return skySin(x+1.5707963267948966f);}
// Use an explicit signed remainder; GLSL negative % is not portable.
int skyFloorDiv(int x,int d){int q=x/d;return q-((x-q*d<0)?1:0);}
struct SkyColumn {ivec2 ranges[19];};
// Keep the CPU/GPU packet at 19 ranges. Merge touching masses before
// applying the bound so overlapping islands cannot crowd out other layers.
void skyAddRange(SKY_INOUT(SkyColumn) column,SKY_INOUT(int) count,ivec2 r){
 if(r.x>r.y)return;
 int first=0;while(first<count&&column.ranges[first].y+1<r.x)++first;
 int end=first;
 while(end<count&&column.ranges[end].x<=r.y+1){
  r.x=min(r.x,column.ranges[end].x);r.y=max(r.y,column.ranges[end].y);++end;
 }
 if(first==end){
  if(first>=19)return;
  for(int j=min(count,18);j>first;--j)column.ranges[j]=column.ranges[j-1];
  count=min(count+1,19);
 }else{
  int outIndex=first+1;
  for(int j=end;j<count;++j)column.ranges[outIndex++]=column.ranges[j];
  count=outIndex;
 }
 column.ranges[first]=r;
}
int skyAnchorHeight(int cx,int cz,uvec2 h,bool ground){
 if(!ground)return 290+int(skyMod(skyShift(h,24u),61u));
 precise float c=clamp(skyField(2,float(cx),float(cz),5,0.00022f),-1.0f,1.0f);
 // The old ocean tier peaked below this generator's Y=200 floor.
 if(c< -0.19f)return -10000;
 precise float m=clamp(skyField(7,float(cx),float(cz),4,0.00125f)*0.5f+0.5f,0.0f,1.0f);
 if(m<=0.75f)return -10000;
 precise float erosion=clamp(skyField(3,float(cx),float(cz),4,0.0018f)*0.5f+0.5f,0.0f,1.0f);
 if(erosion<=0.25f)return -10000;
 precise float peak=skyHeight(cx,cz);
 return peak>80.0f?int(floor(peak+0.5f))+100+int(skyMod(skyShift(h,24u),51u)):-10000;
}
#ifndef SKY_ANCHOR_HEIGHT
#define SKY_ANCHOR_HEIGHT skyAnchorHeight
#endif
SkyColumn skyColumn(int x,int z,uint seed,int high,bool ground){
 SkyColumn outColumn;int count=0;
 for(int i=0;i<19;++i)outColumn.ranges[i]=ivec2(1,0);
 int cellX=skyFloorDiv(x,384),cellZ=skyFloorDiv(z,384);
 // Evaluate each contributing lattice cell, not one nearest anchor for
 // the entire tile. A satellite can cross a 384-cell boundary without
 // being sliced flat at it. No supported radius reaches two cells away.
 for(int jz=-1;jz<=1;++jz)for(int jx=-1;jx<=1;++jx){
  int gx=cellX+jx,gz=cellZ+jz;uvec2 h=skyHash(gx,gz,seed,0x51a7u);
  int cx=gx*384+48+int(h.x&255u),cz=gz*384+48+int((h.x>>8u)&255u);
  precise float dx=float(x-cx),dz=float(z-cz),center2=dx*dx+dz*dz;
  if(center2>430.0f*430.0f)continue;
  int cy=SKY_ANCHOR_HEIGHT(cx,cz,h,ground);if(cy<180||cy>high+80)continue;
  precise float px=float(x)+float(cx)*0.37f,pz=float(z)+float(cz)*0.61f;
  if(center2<260.0f*260.0f){
   precise float radius=80.0f+float(skyMod(skyShift(h,16u),96u));
   precise float az=(float((h.y>>8u)&65535u)/65535.0f)*6.28318530718f;
   precise float ca=skyCos(az),sa=skySin(az);
   precise float u=dx*ca+dz*sa,v=(-dx*sa+dz*ca);
   precise float stretch=0.70f+float(h.y&255u)*(0.45f/255.0f);
   v*=1.0f/stretch;
   precise float n=clamp(skyField(6,px,pz,2,0.018f),-1.0f,1.0f);
   precise float edge=clamp(skyField(6,px+97.0f,pz-83.0f,1,0.042f),-1.0f,1.0f);
   precise float r=radius*(0.96f+0.18f*n+0.07f*edge);
   precise float q=sqrt(u*u+v*v)/r;
   if(q<=1.0f){
    precise float t=1.0f-q,top=float(cy)+t*(12.0f+9.0f*n+4.0f*edge)-0.45f;
    precise float bottom=float(cy)-(0.75f+t*(43.0f+17.0f*t+8.0f*edge));
    skyAddRange(outColumn,count,ivec2(max(200,int(ceil(bottom))),min(high,int(floor(top)))));
   }
  }
  precise float centerDistance=sqrt(center2);
  for(int i=0;i<18;++i){
   uvec2 sat=skyHash(cx+i*17,cz-i*31,seed,0xa11ceu);
   precise float angle=(float(sat.x&65535u)/65535.0f)*6.28318530718f;
   precise float radial=95.0f+float(skyMod(skyShift(sat,16u),255u));
   // Reject distant candidates before evaluating direction and noise.
   precise float radialDelta=centerDistance-radial;
   if(abs(radialDelta)>72.0f)continue;
   precise float ca=skyCos(angle),sa=skySin(angle);
   precise float sx=dx-ca*radial,sz=dz-sa*radial;
   if(sx*sx+sz*sz>72.0f*72.0f)continue;
   precise float r=10.0f+float(skyMod(skyShift(sat,32u),42u));
   precise float wav=clamp(skyField(6,px+float(i)*29.0f,pz-float(i)*17.0f,2,0.035f),-1.0f,1.0f);
   precise float along=sx*ca+sz*sa,across=(-sx*sa+sz*ca);
   precise float aspect=0.74f+float((sat.y>>7u)&127u)*(0.38f/127.0f);
   across*=1.0f/aspect;
   precise float q=sqrt(along*along+across*across)/(r*(0.97f+0.21f*wav));
   if(q>1.0f)continue;
   int sy=cy+int(skyMod(skyShift(sat,40u),31u))-15;
   precise float t=1.0f-q,top=float(sy)+t*(6.5f+4.0f*wav)-0.45f;
   precise float bottom=float(sy)-(0.75f+t*(16.0f+10.0f*t+5.0f*wav));
   skyAddRange(outColumn,count,ivec2(max(200,int(ceil(bottom))),min(high,int(floor(top)))));
  }
 }
 for(int i=count;i<19;++i)outColumn.ranges[i]=ivec2(1,0);
 return outColumn;
}
#undef SKY_ANCHOR_HEIGHT
bool skySolid(SkyColumn column,int y){for(int i=0;i<19;++i)if(y>=column.ranges[i].x&&y<=column.ranges[i].y)return true;return false;}
