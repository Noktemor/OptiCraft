#include "world/chunks/Orgasm_Far_Voxel.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>
#include <unordered_map>
using namespace Chunk_Residency;
using namespace std::chrono_literals;
using Clock=std::chrono::steady_clock;
auto height=[](int x,int z){return 64+int((uint32_t(x)*33u^uint32_t(z)*57u)%71u);};
auto material=[](int x,int z){return uint16_t((uint32_t(x)^uint32_t(z))%7+1);};
auto detail=[](int cx,int cz,int x,int z,int foot){
 const bool hydro=std::max(std::abs(int64_t(x)-int64_t(cx)*32),std::abs(int64_t(z)-int64_t(cz)*32))<512;
 const auto h=uint32_t(x)*23456789u^uint32_t(z)*31523u;
 return std::pair{int(h%41)+45+(hydro?17:0),uint16_t(1+(h%5)+((hydro?2:0)+foot)%7)};
};
auto build(int x,int z,uint64_t owner=41,uint64_t generation=92,bool hydro=true){
 return build_far_horizon(x,z,height,material,63,7,{},[&](int a,int b,int f){return detail(hydro?x:INT32_MAX/64,hydro?z:INT32_MAX/64,a,b,f);},
 nullptr,nullptr,nullptr,true,{{},owner,generation,hydro,false});
}
auto refine(const std::shared_ptr<const Far_Horizon_Frame>& base,int cx,int cz,uint64_t& calls,
        const std::shared_ptr<const Far_Horizon_Frame>& old={},uint32_t budget=160000){
 return refine_far_surface(base,cx,cz,[&](int a,int b,int f){++calls;return detail(cx,cz,a,b,f);},{},old,true,budget);
}
int main(){
 uint64_t total=0,checks=0;
 for(auto [baseX,baseZ]:{std::pair{-32,16},std::pair{0,0},std::pair{96,-64}}){
  auto base=build(baseX,baseZ);uint64_t calls=0;
  auto old=refine(base,baseX+24,baseZ+4,calls);assert(old&&old->refined);
  for(auto [dx,dz]:{std::pair{32,0},std::pair{32,16},std::pair{48,0},std::pair{-32,0}}){
    const int nx=baseX+dx,nz=baseZ+dz;
    auto next=build(nx,nz);assert(next&&next->coveredColumns==250000);
    const auto begin=Clock::now();auto carry=carry_far_refinement(next,old);
    const auto us=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-begin).count();
    assert(carry&&carry->coveredColumns==250000);
    if(carry!=next){
      assert(carry->coarseSource==next&&carry->requestedSamples==0&&carry->detailCenterX==old->detailCenterX);
      assert(carry->carriedSamples<=160000);
      std::unordered_map<uint64_t,const Far_Horizon_Cell*> map;
      auto key=[](int x,int z){return uint64_t(uint32_t(x))<<32|uint32_t(z);};
      for(const auto& c:old->cells)map.emplace(key(c.x,c.z),&c);
      for(size_t k=0;k<carry->cells.size();++k){
        const auto& c=carry->cells[k];const auto& b=next->cells[k];assert(c.w==b.w&&c.d==b.d&&c.x==b.x&&c.z==b.z);
        if(c.detailN==b.detailN)continue;
        auto p=map.at(key(c.x,c.z));assert(p->detailN==c.detailN&&p->w==c.w&&p->d==c.d);
        for(int j=0;j<c.detailN;++j)for(int i=0;i<c.detailN;++i){
          auto a=far_voxel_patch(*carry,c,i,j),b=far_voxel_patch(*old,*p,i,j);
          assert(a.top==b.top&&a.material==b.material&&a.x==b.x&&a.z==b.z&&a.water==b.water);
          ++checks;
        }
      }
    }
    uint64_t c=0,d=0;auto after=refine(next,nx,nz,c,carry);auto direct=refine(next,nx,nz,d);
    assert(after&&direct&&after->refinedSamples==direct->refinedSamples&&after->cells.size()==direct->cells.size());
    uint64_t exact=0;
    for(size_t k=0;k<after->cells.size();++k){const auto& a=after->cells[k];const auto& b=direct->cells[k];
     assert(a.detailN==b.detailN);
     for(int j=0;j<a.detailN;++j)for(int i=0;i<a.detailN;++i){
      auto p=far_voxel_patch(*after,a,i,j),q=far_voxel_patch(*direct,b,i,j);
      assert(p.top==q.top&&p.material==q.material&&p.water==q.water&&p.x==q.x&&p.z==q.z);++exact;
     }
    } 
    std::cout<<"CASE "<<baseX<<" "<<baseZ<<" "<<dx<<" "<<dz<<" carry "<<carry->carriedSamples
      <<" cells "<<carry->carriedCells<<" actualreuse "<<after->reusedSamples<<" fresh "<<c<<" vs "<<d<<" copy_us "<<us<<" exact "<<exact<<std::endl;
    total+=carry->carriedSamples;
  }
  auto other=build(baseX+32,baseZ,42);assert(carry_far_refinement(other,old)==other);
  other=build(baseX+32,baseZ,41,93);assert(carry_far_refinement(other,old)==other);
  other=build(baseX+32,baseZ,41,92,false);assert(carry_far_refinement(other,old)==other);
  other=build(baseX+320,baseZ);assert(carry_far_refinement(other,old)==other);
  std::stop_source stop;stop.request_stop();other=build(baseX+32,baseZ);assert(carry_far_refinement(other,old,stop.get_token())==other);
 }
 assert(total>0&&checks==total);
 Far_Horizon_Lane lane;
 auto poll=[&](auto pred,int x,int z,bool allow=true){for(int i=0;i<3000;++i){lane.update(x,z,[](int a,int b,std::stop_token){return build(a,b);},allow);if(pred())return;std::this_thread::sleep_for(1ms);}assert(false);};
 poll([&]{return bool(lane.snapshot());},0,0);
 auto oldBase=lane.snapshot();
 lane.refine_once(24,0,[](auto b,auto p,int x,int z,uint32_t budget,std::stop_token){uint64_t c=0;return refine(b,x,z,c,p,budget);});
 poll([&]{return lane.snapshot()->refined;},24,0);
 poll([&]{return lane.snapshot()->centerX==32;},32,0);
 assert(lane.snapshot()->carriedSamples>0&&lane.snapshot()->coarseSource!=oldBase&&lane.snapshot()->requestedSamples==0);
 lane.refine_once(32,0,[](auto b,auto p,int x,int z,uint32_t budget,std::stop_token){uint64_t c=0;return refine(b,x,z,c,p,budget);});
 poll([&]{return lane.snapshot()->requestedSamples==160000;},32,0);
 poll([&]{return lane.snapshot()->centerX==64;},64,0,false);
 assert(!lane.snapshot()->refined&&lane.snapshot()->carriedSamples==0);
 std::cout<<"TOTAL "<<checks<<" carried exact; coordinate, world, generation, policy, cancellation, pressure PASS\n";
}
