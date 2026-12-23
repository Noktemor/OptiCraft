#include "world/chunks/Far_Wall_Run_Merger.h"
#include <random>
#include <vector>
#include <tuple>
#include <algorithm>
#include <cassert>
#include <iostream>
#include <chrono>
using namespace Chunk_Residency;
using Key=std::tuple<int,int,int,uint32_t,uint32_t,uint16_t,bool,bool,int,int>;
struct Counts{size_t raw=0,merged=0;};
Counts test(std::span<const Far_Voxel_Patch> grid,int n){
 std::vector<Key>a,b;
 size_t raw=0,merged=0;
 Far_Wall_Run_Merger m;
 auto key=[&](auto& out,const auto& p,int d,int l,int r,float low){
    const int plane=d==0?p.x:d==1?p.x+p.w:d==2?p.z:p.z+p.d;
    for(int v=l;v<r;++v)out.emplace_back(d,plane,v,std::bit_cast<uint32_t>(low),std::bit_cast<uint32_t>(p.top),p.material,p.water,p.caveFloor,p.w,p.d);
 };
 auto output=[&](const auto& p,int d,int l,int r,float low){++merged;key(b,p,d,l,r,low);};
 // Include variable boundary pieces to exercise runs across external LOD.
 auto outside=[&](int x,int z,Far_Voxel_Patch& q){
   const int w=std::max(1,grid[0].w/2),d=std::max(1,grid[0].d/2);
   const auto fl=[](int v,int s){return v>=0?v/s:(v+1)/s-1;};
   q={fl(x,w)*w,fl(z,d)*d,w,d,float(30+((x/8+z/16)&3)),2,false,false,0};
   return true;
 };
 for(int j=0;j<n;++j)for(int i=0;i<n;++i){
    const auto& p=grid[j*n+i];
    far_voxel_grid_walls(grid,n,i,j,outside,[&](int d,int l,int r,float low){
       ++raw;key(a,p,d,l,r,low);m.add(p,i,j,d,l,r,low,output);
    });
 }
 m.finish(output);
 std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());assert(a==b);
 return {raw,merged};
}
int main(){
 std::mt19937 rng(31337);size_t raw=0,merged=0;
 for(int k=0;k<4000;++k){
   int n=1<<(k%6),w=1<<(k%5),d=1<<((k+1)%5),x0=-8192+k*16,z0=6144-k*8;
   std::vector<Far_Voxel_Patch> grid(size_t(n)*n);
   for(int j=0;j<n;++j)for(int i=0;i<n;++i){
     bool water=(rng()%13)==0,cave=(rng()%31)==0;
     float top=40.f+float(k%3==0?i/3:k%3==1?j/2:int(rng()%8));
     if(water)top+=.875f;
     grid[j*n+i]={x0+i*w,z0+j*d,w,d,top,uint16_t(1+rng()%((k%2)?1:6)),water,cave,0};
   }
   auto c=test(grid,n);raw+=c.raw;merged+=c.merged;
 }
 std::cout<<"exact expanded wall runs "<<raw<<" -> "<<merged<<" PASS\n";
}
