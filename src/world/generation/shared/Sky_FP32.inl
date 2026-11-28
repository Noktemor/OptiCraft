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
float skyPower(float x,int numerator,int denominator){
 if(x<=0.0f)return 0.0f;if(x>=1.0f)return 1.0f;
 precise float target=x;
 precise float lo=0.0f,hi=1.0f;
 for(int i=0;i<25;++i){precise float mid=(lo+hi)*0.5f,p=1.0f;for(int j=0;j<denominator;++j)p*=mid;if(p<target)lo=mid;else hi=mid;}
 precise float root=(lo+hi)*0.5f,result=x;for(int i=0;i<numerator-denominator;++i)result*=root;return result;
}
// Use an explicit signed remainder; GLSL negative % is not portable.
int skyFloorDiv(int x,int d){int q=x/d;return q-((x-q*d<0)?1:0);}
struct SkyColumn {ivec2 ranges[19];};
SkyColumn skyColumn(int x,int z,uint seed,int high,bool ground){
 SkyColumn outColumn;for(int i=0;i<19;++i)outColumn.ranges[i]=ivec2(1,0);
 int cellX=skyFloorDiv(x,384),cellZ=skyFloorDiv(z,384),cx=0,cz=0,radius=0,cy=0;
 // Anchor selection is a function of the cell's fixed center. The legacy
 // cache selected using the first queried voxel and depended on load order.
 precise float best=1e30f;
 for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx){
  int gx=cellX+dx,gz=cellZ+dz;uvec2 h=skyHash(gx,gz,seed,0x51a7u);
  int ax=gx*384+48+int(h.x&255u),az=gz*384+48+int((h.x>>8u)&255u);
  precise float ddx=float(cellX*384+192-ax),ddz=float(cellZ*384+192-az),distance=ddx*ddx+ddz*ddz;
  if(distance>=best)continue;best=distance;cx=ax;cz=az;radius=80+int(skyMod(skyShift(h,16u),96u));
  precise float c=clamp(skyField(2,float(cx),float(cz),5,0.00022f),-1.0f,1.0f);
  precise float erosion=clamp(skyField(3,float(cx),float(cz),4,0.0018f)*0.5f+0.5f,0.0f,1.0f);
  precise float m=clamp(skyField(7,float(cx),float(cz),4,0.00125f)*0.5f+0.5f,0.0f,1.0f);
  precise float peak=skyHeight(cx,cz);
  bool valid=!ground||(m>0.75f&&erosion>0.25f&&peak>80.0f)||c< -0.19f;
  cy=valid?(!ground?290+int(skyMod(skyShift(h,24u),61u)):c< -0.19f?133+int(skyMod(skyShift(h,24u),9u))-4:int(floor(peak+0.5f))+100+int(skyMod(skyShift(h,24u),51u))):-10000;
 }
 if(cy< -1000)return outColumn;
 precise float ax=float(x-cx),az=float(z-cz),distance=sqrt(ax*ax+az*az);
 if(distance>375.0f)return outColumn;
 if(distance<=float(radius)){
  precise float px=float(x)+float(cx)*0.37f,pz=float(z)+float(cz)*0.61f;
  precise float n=clamp(skyField(6,px,pz,2,0.055f)*0.5f+0.5f,0.0f,1.0f),r=float(radius)*(0.86f+n*0.20f);
  if(distance<=r){precise float q=distance/max(1.0f,r),top=float(cy)+6.0f*(1.0f-q*q),bottom=float(cy)-(8.0f+58.0f*skyPower(1.0f-q,31,20));
   outColumn.ranges[0]=ivec2(max(200,int(ceil(bottom))),min(high,int(floor(top))));}
 }
 for(int i=0;i<18;++i){
  uvec2 h=skyHash(cx+i*17,cz-i*31,seed,0xa11ceu);
  precise float angle=(float(h.x&65535u)/65535.0f)*6.28318530718f,radial=95.0f+float(skyMod(skyShift(h,16u),255u));
  precise float sx=float(cx)+skyCos(angle)*radial,sz=float(cz)+skySin(angle)*radial,dx=float(x)-sx,dz=float(z)-sz,horizontal=sqrt(dx*dx+dz*dz),r=10.0f+float(skyMod(skyShift(h,32u),42u));
  if(horizontal>r)continue;
  int sy=cy+int(skyMod(skyShift(h,40u),31u))-15;
  precise float q=horizontal/max(1.0f,r),top=float(sy)+3.0f*(1.0f-q*q),bottom=float(sy)-(4.0f+22.0f*skyPower(1.0f-q,3,2));
  outColumn.ranges[i+1]=ivec2(max(200,int(ceil(bottom))),min(high,int(floor(top))));
 }
 return outColumn;
}
bool skySolid(SkyColumn column,int y){for(int i=0;i<19;++i)if(y>=column.ranges[i].x&&y<=column.ranges[i].y)return true;return false;}
