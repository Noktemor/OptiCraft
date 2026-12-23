// Shared deterministic cave producer; unsigned pair arithmetic needs no shaderInt64.
struct CaveU64 {uint lo,hi;};
CaveU64 cave64(uint lo,uint hi){CaveU64 v;v.lo=lo;v.hi=hi;return v;}
CaveU64 caveXor(CaveU64 a,CaveU64 b){return cave64(a.lo^b.lo,a.hi^b.hi);}
CaveU64 caveShift(CaveU64 a,uint n){return cave64((a.lo>>n)|(a.hi<<(32u-n)),a.hi>>n);}
CaveU64 caveAdd(CaveU64 a,CaveU64 b){uint lo=a.lo+b.lo;return cave64(lo,a.hi+b.hi+uint(lo<a.lo));}
CaveU64 caveMul(CaveU64 a,CaveU64 b){uint hi,lo;WG_UMUL(a.lo,b.lo,hi,lo);return cave64(lo,hi+a.lo*b.hi+a.hi*b.lo);}
CaveU64 caveMix(CaveU64 v){
 v=caveAdd(v,cave64(0x7f4a7c15u,0x9e3779b9u));
 v=caveMul(caveXor(v,caveShift(v,30u)),cave64(0x1ce4e5b9u,0xbf58476du));
 v=caveMul(caveXor(v,caveShift(v,27u)),cave64(0x133111ebu,0x94d049bbu));
 return caveXor(v,caveShift(v,31u));
}
CaveU64 caveNext(WG_INOUT(CaveU64) s){s=caveMix(s);return s;}
float caveUni(WG_INOUT(CaveU64) s){CaveU64 v=caveNext(s);return float(v.hi>>8u)*0.000000059604644775390625f;}
float caveRange(WG_INOUT(CaveU64) s,float a,float b){precise float v=a+(b-a)*caveUni(s);return v;}
CaveU64 caveKey(int x,int z,uint mx,uint mz,uint seed){
 CaveU64 a=caveMul(cave64(uint(x),x<0?0xffffffffu:0u),cave64(mx,0u));
 CaveU64 b=caveMul(cave64(uint(z),z<0?0xffffffffu:0u),cave64(mz,0u));
 return caveMix(caveXor(cave64(seed,0u),caveXor(a,b)));
}
float caveSin(float x){
 precise float r=x-floor((x+3.141592653589793f)/6.283185307179586f)*6.283185307179586f;
 precise float r2=r*r;
 precise float p=-1.0f/39916800.0f;
 p=p*r2+1.0f/362880.0f;p=p*r2-1.0f/5040.0f;p=p*r2+1.0f/120.0f;p=p*r2-1.0f/6.0f;
 precise float value=r*(1.0f+r2*p);return value;
}
float caveCos(float x){return caveSin(x+1.5707963267948966f);}
struct CaveWorm {float x,y,z,yaw,pitch,r;int life,budget;bool shaft;CaveU64 seed;};
float caveField(float x,float y,float z,float frequency,float ox,float oy,float oz){
 precise float a=x*frequency+ox,b=y*frequency+oy,c=z*frequency+oz;return caveNoise(a,b,c);
}
void caveSpawnCell(int cx,int cz,uint worldSeed){
 precise CaveWorm queue[16];int end=0;
 CaveU64 random=caveKey(cx,cz,73856093u,19349663u,worldSeed);
 float unused=caveUni(random); // preserve the original fractional-count RNG draw
 for(int k=0;k<2;++k){
  precise CaveWorm w;w.x=float(cx*64)+caveRange(random,0.0f,64.0f);w.z=float(cz*64)+caveRange(random,0.0f,64.0f);
  int h=caveHeight(int(floor(w.x)),int(floor(w.z)));
  if(caveUni(random)<0.9f){w.y=float(h);w.shaft=true;w.pitch=-1.25f;}
  else{w.y=caveRange(random,-52.0f,max(-51.0f,float(h)-25.0f));w.shaft=false;w.pitch=caveRange(random,-0.3f,0.3f);}
  w.yaw=caveRange(random,0.0f,6.2831853f);w.r=caveRange(random,2.1f,4.4f);
  w.life=int(caveRange(random,90.0f,240.0f));w.budget=3;w.seed=caveNext(random);queue[end++]=w;
 }
 for(int head=0;head<end;++head){
  precise CaveWorm w=queue[head];CaveU64 rng=w.seed;int age=0;
  while(w.life>0){
   // A branch has at most half its parent's remaining life. This bound also
   // covers chambers and prevents irrelevant walkers leaving the height atlas.
   if(!caveReachable(w.x,w.z,float(w.life)+32.0f))break;
#ifdef __cplusplus
   if(!couldReachDemand(w.x,w.z,w.life))break;
#endif
   bool shaft=w.shaft && age<14;
#ifdef __cplusplus
   if(couldEmitRadius(w.x,w.z)){
#endif
   precise float nr=caveField(w.x,w.y,w.z,0.03f,0.0f,0.0f,400.0f);
   precise float rr=w.r*(0.85f+0.15f*nr);
   caveEmit(w.x,w.y,w.z,rr,rr*0.7f,shaft?1u:0u);
#ifdef __cplusplus
   }
#endif
   if(age>20 && !shaft && caveUni(rng)<0.015f){float radius=caveRange(rng,6.0f,12.5f);caveEmit(w.x,w.y,w.z,radius,radius*0.6f,0u);}
   w.yaw+=0.10f*caveField(w.x,w.y,w.z,0.02f,0.0f,50.0f,900.0f);
   if(shaft)w.pitch+=0.25f*(-1.25f-w.pitch);
   else{w.pitch+=0.05f*caveField(w.x,w.y,w.z,0.02f,300.0f,0.0f,20.0f);w.pitch=clamp(w.pitch,-0.4f,0.4f);}
#ifdef __cplusplus
   if(clip_field_){
       if(w.y<-50.0f)w.pitch=max(w.pitch,0.25f);
       if(!shaft && w.pitch>-0.25f && w.y>float(caveHeight(int(floor(w.x)),int(floor(w.z))))-14.0f)
           w.pitch=-0.25f;
   }else
#endif
   {
   int h=caveHeight(int(floor(w.x)),int(floor(w.z)));
   if(w.y<-50.0f)w.pitch=max(w.pitch,0.25f);
   if(!shaft && w.y>float(h)-14.0f)w.pitch=min(w.pitch,-0.25f);
   }
   precise float cp=caveCos(w.pitch);
   w.x+=cp*caveCos(w.yaw);w.y+=caveSin(w.pitch);w.z+=cp*caveSin(w.yaw);--w.life;++age;
   if(age>10 && w.budget>0 && caveUni(rng)<0.008f){
    precise CaveWorm child=w;child.yaw+=caveRange(rng,-1.6f,1.6f);child.pitch=caveRange(rng,-0.4f,0.4f);
    child.r=w.r*0.7f;child.life=max(10,w.life/2);child.budget=w.budget-1;child.shaft=false;child.seed=caveNext(rng);
    if(end>=16){caveFailure();return;}queue[end++]=child;--w.budget;
   }
  }
 }
}
void caveSpawnSealed(int cx,int cz,uint worldSeed){
 CaveU64 rng=caveKey(cx,cz,83492791u,2971215073u,worldSeed^0x5ea1edu);
 if(caveUni(rng)>0.76f)return;
 precise float x=float(cx*144)+72.0f+caveRange(rng,-8.0f,8.0f),z=float(cz*144)+72.0f+caveRange(rng,-8.0f,8.0f);
 float rxz=caveRange(rng,29.0f,38.0f),ry=caveRange(rng,14.0f,20.0f);
 float y=caveRange(rng,-148.0f+ry,-64.0f-ry);
 bool flood=y-ry>=-120.0f && caveUni(rng)<0.55f;
 caveEmit(x,y,z,rxz,ry,flood?3u:2u);
 CaveU64 draw=caveNext(rng);int satellites=2+int(draw.lo%2u);
 for(int i=0;i<satellites;++i){
  float angle=caveRange(rng,0.0f,6.28318530718f),radius=caveRange(rng,14.0f,21.0f);
  precise float distance=rxz*0.56f+radius*0.28f;
  precise float sx=x+caveCos(angle)*distance,sz=z+caveSin(angle)*distance;
  precise float syRadius=ry*caveRange(rng,0.62f,0.88f);
  precise float sy=clamp(y+caveRange(rng,-5.0f,5.0f),-148.0f+syRadius,-64.0f-syRadius);
  caveEmit(sx,sy,sz,radius,syRadius,flood?3u:2u);
 }
}

// Rare, continent-sized deep caverns. Separate 384-block cells keep their
// centers stable across region boundaries; overlapping lobes break the shape
// into galleries, vaults, wide halls and irregular side chambers. All values
// are FP32 and use the same pair-of-uint RNG on CPU and GPU.
void caveSpawnGiant(int cx,int cz,uint worldSeed){
 CaveU64 rng=caveKey(cx,cz,1633421873u,357239917u,worldSeed^0x6b5e5a9du);
 if(caveUni(rng)>0.62f)return;
 precise float x=float(cx*384)+192.0f+caveRange(rng,-32.0f,32.0f);
 precise float z=float(cz*384)+192.0f+caveRange(rng,-32.0f,32.0f);
 float rxz=caveRange(rng,80.0f,115.0f),ry=caveRange(rng,26.0f,36.0f);
 float y=caveRange(rng,-150.0f+ry+2.0f,-63.0f-ry-2.0f);
 // The broad halls remain dry. Smaller neighboring caverns may still flood.
 caveEmit(x,y,z,rxz,ry,2u);
 // Join the high ceiling to the ordinary cave network across the -63/-62 seam.
 // Two overlapping primitives keep the pass independent of neighbor chunks.
 caveEmit(x,-72.0f,z,12.0f,20.0f,2u);
 caveEmit(x,-56.0f,z,10.0f,12.0f,0u);
 CaveU64 choice=caveNext(rng);
 int lobes=3+int(choice.lo%3u);
 for(int i=0;i<lobes;++i){
  float angle=caveRange(rng,0.0f,6.28318530718f);
  float radius=caveRange(rng,36.0f,68.0f);
  precise float distance=rxz*0.62f+radius*0.32f;
  precise float sx=x+caveCos(angle)*distance;
  precise float sz=z+caveSin(angle)*distance;
  float sr=ry*caveRange(rng,0.50f,0.91f);
  precise float sy=clamp(y+caveRange(rng,-10.0f,10.0f),-150.0f+sr+2.0f,-63.0f-sr-2.0f);
  caveEmit(sx,sy,sz,radius,sr,2u);
 }
}
