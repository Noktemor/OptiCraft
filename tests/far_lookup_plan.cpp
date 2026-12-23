#include "world/chunks/Orgasm_Far_Voxel.h"
#include <cassert>
#include <bit>
#include <chrono>
#include <iostream>
#include <random>
using namespace Chunk_Residency;
using Clock=std::chrono::steady_clock;
int main(){
 auto detail=[](int x,int z,int f){const auto h=uint32_t(x)*1234567u^uint32_t(z)*31337u;return std::pair{40+int(h%71),uint16_t((h+f)%7+1)};};
 auto b=build_far_horizon(-48,-80,[](int,int){return 80;},[](int,int){return uint16_t(1);},63,7,{},detail);
 auto f=refine_far_surface(b,-24,-80,detail);assert(f);
 Far_Voxel_Patch_Cache cache;cache.build(*f);
 std::vector<Far_Voxel_Lookup_Plan> plan;size_t nonPow=0;
 for(size_t k=0;k<f->cells.size();++k){const auto& c=f->cells[k];auto p=Far_Voxel_Lookup_Plan::make(c,cache.ranges[k].n);plan.push_back(p);if(p.shiftW==255||p.shiftD==255)++nonPow;for(int v:{-1,-33,-129,0,1}){assert(p.i(v)==v/(c.w*32/cache.ranges[k].n));assert(p.j(v)==v/(c.d*32/cache.ranges[k].n));}}
 std::mt19937 r(31337);struct Query{size_t k;int x,z;};std::vector<Query> queries;queries.reserve(2000000);
 for(int i=0;i<2000000;++i){
  size_t k=r()%f->cells.size();const auto& c=f->cells[k];int x=int(r()%(c.w*32)),z=int(r()%(c.d*32));queries.push_back({k,x,z});
 }
 auto same=[](const Far_Voxel_Patch&a,const Far_Voxel_Patch&b){
  return a.x==b.x&&a.z==b.z&&a.w==b.w&&a.d==b.d&&a.top==b.top&&a.material==b.material&&a.water==b.water&&a.caveFloor==b.caveFloor&&a.waterDepth==b.waterDepth;
 };
 for(auto q:queries){auto& c=f->cells[q.k];auto range=cache.ranges[q.k];const auto i=q.x/(c.w*32/range.n),j=q.z/(c.d*32/range.n);
  const auto& p=plan[q.k];assert(p.i(q.x)==i&&p.j(q.z)==j);assert(same(cache.patches[range.first+j*range.n+i],cache.patches[range.first+p.j(q.z)*range.n+p.i(q.x)]));}
 std::cout<<"EXACT "<<queries.size()<<" lookups nonpower cells "<<nonPow<<" PASS\n";
 for(int mode:{0,1,1,0,0,1,1,0}){
  uint64_t h=1469598103934665603ull;auto t=Clock::now();
  for(auto q:queries){const auto& c=f->cells[q.k];auto range=cache.ranges[q.k];
   const auto& p=plan[q.k];int i=mode?p.i(q.x):q.x/(c.w*32/range.n),j=mode?p.j(q.z):q.z/(c.d*32/range.n);
   const auto& v=cache.patches[range.first+j*range.n+i];h=(h^uint32_t(v.material+v.x+v.z))*1099511628211ull;
  }
  std::cout<<"BENCH "<<mode<<" ms "<<std::chrono::duration<double,std::milli>(Clock::now()-t).count()<<" hash "<<std::hex<<h<<std::dec<<std::endl;
 }
}
