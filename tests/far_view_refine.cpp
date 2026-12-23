#include "world/chunks/Orgasm_Far_Horizon.h"
#include <cassert>
#include <iostream>
#include <map>
#include <thread>
using namespace Chunk_Residency;
int main(){
 auto h=[](int x,int z){return 96+int(6*std::sin(.008*x)+4*std::cos(.01*z));};auto m=[](int,int){return uint16_t(1);};
 auto detail=[&](int x,int z,int){return std::pair{h(x,z),m(x,z)};};
 auto base=build_far_horizon(0,0,h,m,63,7,{},detail);assert(base);
 constexpr uint32_t budget=7000;
 auto make=[&](int view,const std::shared_ptr<const Far_Horizon_Frame>& previous={},uint32_t b=7000){
  return refine_far_surface(base,0,0,detail,{},previous,true,b,nullptr,nullptr,nullptr,view);
 };
 auto north=make(1),south=make(5,north),neutral=make(-1);assert(north&&south&&neutral);
 auto stats=[&](const Far_Horizon_Frame& f,int view){
  std::map<int,size_t> distance;size_t facing=0;
  for(size_t i=0;i<f.cells.size();++i){const auto& c=f.cells[i];if(c.detailN<=base->cells[i].detailN)continue;
   const size_t count=c.detailN*c.detailN;distance[far_refinement_distance_band(far_horizon_distance(0,0,c.x,c.z,c.w,c.d))]+=count;
   if(far_refinement_facing_rank(c,0,0,view)==2)facing+=count;}
  return std::pair{distance,facing};
 };
 auto n=stats(*north,1),s=stats(*south,1),old=stats(*neutral,1);assert(n.first==s.first&&n.first==old.first);
 assert(north->detailViewOctant==1&&south->detailViewOctant==5&&n.second>s.second&&n.second>=old.second);
 assert(south->reusedSamples>0);std::cout<<"north selected "<<n.second<<" south selected north "<<s.second<<" neutral "<<old.second<<" reused "<<south->reusedSamples<<"\n";
 auto full=make(1,{},160000),reference=make(-1,{},160000);assert(full&&reference&&full->detailViewOctant==-1&&full->refinedSamples==reference->refinedSamples);
 assert(full->fineSamples.size()==reference->fineSamples.size());
 for(size_t i=0;i<full->fineSamples.size();++i)assert(full->fineSamples[i].height==reference->fineSamples[i].height&&full->fineSamples[i].material==reference->fineSamples[i].material);
 Far_Horizon_Lane lane;auto builder=[&](int,int,std::stop_token){return base;};
 auto poll=[&](int view){for(int k=0;k<1000;++k){lane.update(0,0,builder);auto f=lane.snapshot();if(f&&(view==-2||f->detailViewOctant==view))return;std::this_thread::sleep_for(std::chrono::milliseconds(2));}assert(false);};
 lane.update(0,0,builder);poll(-2);
 auto refine=[&](int v){lane.refine_once(0,0,[&,v](auto const&,auto const& old,int,int,uint32_t b,std::stop_token){return make(v,old,b);},{8,budget},v);};
 refine(1);poll(1);refine(5);poll(5);assert(lane.snapshot()->detailViewOctant==5);
 std::cout<<"bands preserved, full canonical, turn updates PASS\n";
}
