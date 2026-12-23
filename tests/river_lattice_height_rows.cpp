#include "world/generation/River_Lattice_Height_Rows.h"
#include <array>
#include <cassert>
#include <random>
#include <iostream>
#include <chrono>
using Clock=std::chrono::steady_clock;
template<int N>void go(){
 std::mt19937 r(N);
 std::array<int,32*32> h;std::array<int,N*N>a,b;
 uint64_t hash=0;double oldus=0,newus=0;
 auto g=[&](int x,int z){return h[z*32+x];};
 for(int k=0;k<2048;++k){
  for(auto& v:h)v=int(r()%2000001)-1000000;
  int ox=r()%16,oz=r()%16;
  auto first=Clock::now();
  for(int z=0;z<N;++z)for(int x=0;x<N;++x){
   const int ix=(ox+x)/4,iz=(oz+z)/4,dx=(ox+x)%4,dz=(oz+z)%4;
   int l=g(ix,iz)*(4-dx)+g(ix+1,iz)*dx,r=g(ix,iz+1)*(4-dx)+g(ix+1,iz+1)*dx;
   int v=l*(4-dz)+r*dz+8;a[z*N+x]=v>=0?v/16:-((-v+15)/16);
  }
  auto mid=Clock::now();river_lattice_height_rows<N>(b,ox,oz,g);auto end=Clock::now();
  assert(a==b);for(auto v:a)hash=(hash^uint32_t(v))*1099511628211ull;
  oldus+=std::chrono::duration<double,std::micro>(mid-first).count();newus+=std::chrono::duration<double,std::micro>(end-mid).count();
 }
 std::cout<<N<<" "<<2048ull*N*N<<" exact hash "<<std::hex<<hash<<std::dec<<" us "<<oldus/2048<<" "<<newus/2048<<" PASS\n";
}
int main(){go<13>();go<44>();}
