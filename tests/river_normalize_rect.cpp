#include "world/generation/River_Normalize_Anchor_Rect.h"
#include <array>
#include <cassert>
#include <climits>
#include <iostream>
#include <random>
#include <vector>
int main(){
 std::mt19937 rng(31337);size_t cells=0;uint64_t hash=1469598103934665603ULL;
 for(int t=0;t<12000;++t){
  const size_t w=rng()%194,h=rng()%18,ss=w+3+rng()%11,ds=w+4+rng()%13;
  std::vector<int32_t> src(ss*h+4);
  std::vector<uint16_t> a(ds*h+4,0x3456),b=a;
  const int32_t base=int32_t(rng());
  int amin=t%4?INT_MAX:int32_t(rng()),amax=t%4?INT_MIN:int32_t(rng()),bmin=amin,bmax=amax;
  for(size_t y=0;y<h;++y)for(size_t x=0;x<w;++x){
   int32_t v=int32_t(rng());if(t%3==0)v=int32_t(uint32_t(base)+rng()%65536);
   if((x+y)%127==0)v=(x%2)?INT_MIN:INT_MAX;
   src[1+y*ss+x]=v;amin=std::min(amin,int(v));amax=std::max(amax,int(v));
   a[1+y*ds+x]=uint16_t(uint32_t(v)-uint32_t(base));
  }
  River_Detail::normalize_anchor_rect(src.data()+1,ss,b.data()+1,ds,w,h,base,bmin,bmax);
  assert(a==b&&amin==bmin&&amax==bmax);
  for(size_t y=0;y<h;++y)for(size_t x=0;x<w;++x){hash=(hash^b[1+y*ds+x])*1099511628211ULL;++cells;}
 }
 std::cout<<"NORMALIZE RECT "<<cells<<" exact values+padding/extrema hash "<<hash<<" PASS\n";
}
