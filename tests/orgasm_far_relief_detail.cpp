#include "world/chunks/Orgasm_Far_Voxel.h"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace Chunk_Residency;
int main(){
 auto h=[](int x,int z){return 155+int(70*std::sin(x*.015)+50*std::cos(z*.013));};
 auto mat=[](int x,int z){return uint16_t(1+(int64_t(x)*x+int64_t(z)*z)%6);};
 auto detail=[&](int x,int z,int){return std::pair{h(x,z),mat(x,z)};};
 auto base=build_far_horizon(-47,81,h,mat,63,7,{},detail);
 assert(base&&base->coveredColumns==250000);
 auto refined=refine_far_surface(base,-47,81,detail);
 assert(refined&&refined->reliefSamples&&refined->reliefSamples<=16384&&refined->refinedSamples<=160000);
 size_t selected=0,exact=0; std::array<size_t,3> bands{};
 auto check=[&](const Far_Horizon_Frame& f){
  uint32_t coverage=0,samples=0;
  for(size_t i=0;i<f.cells.size();++i){
   const auto& c=f.cells[i];const auto& old=base->cells[i];
   assert(c.x==old.x&&c.z==old.z&&c.w==old.w&&c.d==old.d);
   coverage+=uint32_t(c.w)*c.d;
   if(!c.reliefDetail)continue;
   ++selected;const int n=c.detailN; if(&f==refined.get()){int dist=far_horizon_distance(f.detailCenterX,f.detailCenterZ,c.x,c.z,c.w,c.d); bands[dist<64?0:dist<128?1:2]+=n*n;}
   assert(n<=8&&n>old.detailN&&c.fineOffset==UINT32_MAX);
   assert(far_horizon_distance(f.detailCenterX,f.detailCenterZ,c.x,c.z,c.w,c.d)>=32);
   const int w=c.w*32/n,d=c.d*32/n;
   for(int j=0;j<n;++j)for(int i=0;i<n;++i){
    const int x=c.x*32+i*w+w/2,z=c.z*32+j*d+d/2;
    const auto q=detail(x,z,std::max(w,d));
    assert(c.detailHeight[j*n+i]==q.first&&c.detailMaterial[j*n+i]==q.second);
    const auto p=far_voxel_patch(f,c,i,j);
    assert(p.w==w&&p.d==d&&(!p.water||q.first<63||q.second==7));
    ++exact;++samples;
   }
  }
  assert(coverage==250000&&samples==f.reliefSamples&&f.reliefSamples<=16384&&f.reliefReusedSamples<=f.reliefSamples);
 };
 check(*refined);
 auto same=refine_far_surface(base,-47,81,detail,{},refined);
 assert(same&&same->reliefReusedSamples==same->reliefSamples&&same->reliefSamples==refined->reliefSamples);
 check(*same);
 auto fast=refine_far_surface(base,-39,81,detail,{},same,true,96000);
 assert(fast&&fast->reliefReusedSamples==fast->reliefSamples);
 check(*fast);
 auto coldFast=refine_far_surface(base,-47,81,detail,{},nullptr,true,96000);
 assert(coldFast&&!coldFast->reliefSamples);
 auto flat=build_far_horizon(0,0,[](int,int){return 120;},mat,63,7,{},[](int,int,int){return std::pair{120,uint16_t(1)};});
 auto flatRefined=refine_far_surface(flat,0,0,[](int,int,int){return std::pair{120,uint16_t(1)};});
 assert(flatRefined&&!flatRefined->reliefSamples);
 assert(bands[0]<=6144&&bands[0]>0&&bands[1]<=6144&&bands[1]>0&&bands[2]<=4096&&bands[2]>0);
 std::cout<<"BANDS "<<bands[0]<<" "<<bands[1]<<" "<<bands[2]<<"\n";
 std::cout<<"RELIEF "<<refined->reliefSamples<<" same "<<same->reliefReusedSamples<<" fast "<<fast->reliefReusedSamples<<" selected "<<selected<<" exact "<<exact<<" full footprint PASS\n";
}
