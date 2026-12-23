#include "world/generation/River_Basin_Seed_Mask.h"
#include <algorithm>
#include <cassert>
#include <iostream>
#include <random>
#include <vector>
int main(){
 std::mt19937 rng(31337);size_t cells=0;uint64_t hash=1469598103934665603ULL;
 for(int t=0;t<20000;++t){
  const size_t n=rng()%2048;std::vector<uint16_t> g(n+4),f(n+4),a(n+4,4321),b(n+4,4321);
  for(size_t i=0;i<n;++i){g[i+1]=uint16_t(rng());f[i+1]=uint16_t(rng());}
  const int64_t sea=t%8==0?-999999:t%8==1?65535:t%8==2?999999:int64_t(rng()%65536);
  const size_t cap=t%5==0?0:t%5==1?n:size_t(rng()%(n+1));
  std::vector<size_t> aa,bb;bool x=true,y=true;
  for(size_t i=0;i<n;++i){
   bool dep=g[i+1]>sea&&f[i+1]>g[i+1];a[i+1]=dep?65535:65534;
   if(x&&dep){if(aa.size()==cap)x=false;else aa.push_back(i);}
  }
  River_Detail::classify_basin_seeds(g.data()+1,f.data()+1,b.data()+1,n,sea,y,[&](size_t i){
   if(bb.size()==cap)y=false;else bb.push_back(i);
  });
  assert(a==b&&aa==bb&&x==y);
  for(size_t i=0;i<n;++i)hash=(hash^b[i+1])*1099511628211ULL;cells+=n;
 }
 std::cout<<"BASIN MASK EXACT "<<cells<<" cells "<<hash<<" PASS\n";
}
