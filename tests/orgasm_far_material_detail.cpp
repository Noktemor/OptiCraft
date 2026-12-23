#include "world/chunks/Orgasm_Far_Voxel.h"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace Chunk_Residency;
int main(){
 auto h=[](int x,int z){return 90+int(3*std::sin(x*.003)+2*std::cos(z*.004));};
 auto mat=[](int x,int z){return uint16_t(std::sin(x*.005)+std::cos(z*.006)>0?1:2);};
 auto detail=[&](int x,int z,int){return std::pair{h(x,z),mat(x,z)};};
 auto base=build_far_horizon(-47,81,h,mat,63,7,{},detail);
 assert(base&&base->coveredColumns==250000);
 auto f=refine_far_surface(base,-47,81,detail);
 assert(f&&f->materialSamples&&f->materialSamples<=8192);
 size_t checks=0;
 auto validate=[&](const Far_Horizon_Frame& frame){
  uint32_t selected=0;std::array<uint32_t,3> bands{};
  for(size_t k=0;k<frame.cells.size();++k){
   const auto& c=frame.cells[k];const auto& prior=base->cells[k];
   assert(c.x==prior.x&&c.z==prior.z&&c.w==prior.w&&c.d==prior.d);
   if(!c.materialDetail)continue;
   assert(!c.reliefDetail&&!c.shoreDetail&&c.detailN>prior.detailN&&c.detailN<=8);
   const int near=far_horizon_distance(frame.detailCenterX,frame.detailCenterZ,c.x,c.z,c.w,c.d);
   assert(near>=32);
   const int n=c.detailN,w=c.w*32/n,d=c.d*32/n;
   bands[near<64?0:near<128?1:2]+=n*n;
   for(int j=0;j<n;++j)for(int i=0;i<n;++i){
    const int x=c.x*32+i*w+w/2,z=c.z*32+j*d+d/2;
    assert(c.detailHeight[j*n+i]==h(x,z));
    assert(c.detailMaterial[j*n+i]==mat(x,z));
    assert(far_voxel_patch(frame,c,i,j).material==mat(x,z));
    ++checks;++selected;
   }
  }
  assert(selected==frame.materialSamples&&selected<=8192);
  assert(bands[0]<=3072&&bands[1]<=3072&&bands[2]<=2048);
  std::cout<<"BANDS "<<bands[0]<<" "<<bands[1]<<" "<<bands[2]<<'\n';
 };
 validate(*f);
 auto same=refine_far_surface(base,-47,81,detail,{},f);
 assert(same&&same->materialReusedSamples==same->materialSamples&&same->materialSamples==f->materialSamples);
 validate(*same);
 auto fast=refine_far_surface(base,-39,81,detail,{},same,true,96000);
 assert(fast&&fast->materialSamples==fast->materialReusedSamples);validate(*fast);
 auto coldFast=refine_far_surface(base,-47,81,detail,{},nullptr,true,96000);assert(coldFast&&!coldFast->materialSamples);
 auto flat=build_far_horizon(0,0,[](int,int){return 120;},mat,63,7,{},[](int,int,int){return std::pair{120,uint16_t(1)};});
 auto flatRefined=refine_far_surface(flat,0,0,[](int,int,int){return std::pair{120,uint16_t(1)};});
 assert(flatRefined&&!flatRefined->materialSamples);
 std::cout<<"MATERIAL "<<f->materialSamples<<" same "<<same->materialReusedSamples<<" fast "<<fast->materialReusedSamples<<" exact "<<checks<<" PASS\n";
}
