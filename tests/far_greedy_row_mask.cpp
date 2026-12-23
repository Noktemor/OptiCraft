#include "world/chunks/Orgasm_Far_Voxel.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <random>
namespace Chunk_Residency {
template<bool WithShelter,class Emit>
size_t far_voxel_greedy_reference(std::span<const Far_Voxel_Patch> grid,int n,Emit emit,
                                std::span<const uint8_t> shelter){
    std::array<uint64_t,16> used{};size_t count=0;
    const auto marked=[&](size_t k){return (used[k>>6]&(uint64_t{1}<<(k&63)))!=0;};
    const auto mark=[&](size_t k){used[k>>6]|=uint64_t{1}<<(k&63);};
    for(int j=0;j<n;++j)for(int i=0;i<n;++i){
        if(marked(j*n+i))continue;
        const auto& p=grid[j*n+i];
        const auto equal=[&](int x,int z){
            const auto& q=grid[z*n+x];
            return !marked(z*n+x)&&q.top==p.top&&q.material==p.material&&q.water==p.water&&q.caveFloor==p.caveFloor&&q.waterDepth==p.waterDepth&&q.w==p.w&&q.d==p.d&&
                (!WithShelter||shelter[z*n+x]==shelter[j*n+i]);
        };
        int w=1,d=1;
        while(i+w<n&&equal(i+w,j))++w;
        while(j+d<n){
            bool row=true;for(int k=0;k<w;++k)if(!equal(i+k,j+d)){row=false;break;}
            if(!row)break;++d;
        }
        for(int z=0;z<d;++z)for(int x=0;x<w;++x)mark((j+z)*n+i+x);
        emit(p,w,d);++count;
    }
    return count;
}

}
using namespace Chunk_Residency;
using Clock=std::chrono::steady_clock;
template<bool Shel>
auto run(std::span<const Far_Voxel_Patch> grid,int n,std::span<const uint8_t> shelter,bool bulk){
 uint64_t h=1469598103934665603ull;uint32_t faces=0,area=0;
 auto emit=[&](auto p,int w,int d){for(auto x:{uint32_t(p.x),uint32_t(p.z),uint32_t(w),uint32_t(d),uint32_t(p.material)})h=(h^x)*1099511628211ull;faces++;area+=w*d;};
 if(bulk)far_voxel_greedy_tops_impl<Shel>(grid,n,emit,shelter);else far_voxel_greedy_reference<Shel>(grid,n,emit,shelter);
 return std::array<uint64_t,3>{h,faces,area};
}
int main(){
 std::mt19937 r(31337);uint64_t count=0;
 for(int n:{1,2,3,4,5,7,8,16,31,32})for(int rep=0;rep<500;++rep){
  std::vector<Far_Voxel_Patch> g(n*n);std::vector<uint8_t> s(n*n);
  for(int j=0;j<n;++j)for(int i=0;i<n;++i){
   const auto t=rep%3==0?0:rep%3==1?((i/3+j/4+rep)%4):int(r()%7);
   g[j*n+i]={i,j,1,1,60.f+t,uint16_t(t+1),false};s[j*n+i]=uint8_t(rep%2?t:0);
  }
  assert(run<true>(g,n,s,0)==run<true>(g,n,s,1));
  assert(run<false>(g,n,s,0)==run<false>(g,n,s,1));count+=2;
 }
 std::cout<<"EXACT "<<count<<" grids and face order PASS\n";
 auto detail=[](int x,int z,int foot){const auto h=uint32_t(x)*1234567u^uint32_t(z)*31337u;return std::pair{40+int(h%71),uint16_t((h+foot)%7+1)};};
 auto b=build_far_horizon(0,0,[](int,int){return 80;},[](int,int){return uint16_t(1);},63,7,{},detail);
 auto f=refine_far_surface(b,24,0,detail);assert(f);
 Far_Voxel_Patch_Cache cache;cache.build(*f);
 for(int style=0;style<2;++style)for(int mode:{0,1,1,0,0,1,1,0}){
  uint64_t hash=0;auto start=Clock::now();
  for(int rep=0;rep<12;++rep)for(size_t k=0;k<f->cells.size();++k){
   const auto g=cache.grid(k);int n=cache.ranges[k].n;
   if(style==0){auto h=run<false>(g,n,{},mode);hash+=h[0];}
   else {std::array<Far_Voxel_Patch,1024> same;std::fill_n(same.begin(),n*n,g[0]);auto h=run<false>(std::span(same).first(n*n),n,{},mode);hash+=h[0];}
  }
  std::cout<<"BENCH "<<style<<" "<<mode<<" ms "<<std::chrono::duration<double,std::milli>(Clock::now()-start).count()<<" hash "<<std::hex<<hash<<std::dec<<std::endl;
 }
}
