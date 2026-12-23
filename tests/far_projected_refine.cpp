#include "world/chunks/Orgasm_Far_Horizon.h"
#include <cassert>
#include <iostream>
using namespace Chunk_Residency;
int main(){
 auto h=[](int x,int z){return 100+int(20*std::sin(.013*x)+12*std::cos(.018*z)+8*std::sin(.031*(x+z)));};
 auto m=[](int,int){return uint16_t(1);};
 auto detail=[&](int x,int z,int){return std::pair{h(x,z),m(x,z)};};
 auto base=build_far_horizon(0,0,h,m,63,7,{},detail);assert(base&&base->coveredColumns==250000);
 auto n=refine_far_surface(base,0,0,detail,{}, {},true,96000,nullptr,nullptr,nullptr,1);
 auto s=refine_far_surface(base,0,0,detail,{}, n,true,96000,nullptr,nullptr,nullptr,5);
 assert(n&&s&&n->coveredColumns==250000&&s->coveredColumns==250000);
 assert(n->refinedSamples<=96000&&s->refinedSamples<=96000&&n->detailViewSensitive&&s->detailViewSensitive);
 size_t protect=0,nForward=0,sForward=0,exact=0;
 for(size_t k=0;k<base->cells.size();++k){
  auto &c=base->cells[k];int d=far_horizon_distance(0,0,c.x,c.z,c.w,c.d);
  if(d<8){assert(n->cells[k].detailN==s->cells[k].detailN);protect+=size_t(n->cells[k].detailN)*n->cells[k].detailN;}
  for(auto f:{n,s}){
   auto &a=f->cells[k];if(a.detailN<=c.detailN)continue;
   int rank=far_refinement_facing_rank(a,0,0,f->detailViewOctant);
   if(rank==2)(f==n?nForward:sForward)+=size_t(a.detailN)*a.detailN;
   int W=a.w*32/a.detailN,D=a.d*32/a.detailN;
   for(int j=0;j<a.detailN;++j)for(int i=0;i<a.detailN;++i){
    auto v=a.detailN>8?f->fineSamples[a.fineOffset+j*a.detailN+i]:Far_Surface_Sample{a.detailHeight[j*a.detailN+i],a.detailMaterial[j*a.detailN+i]};
    assert(v.height==h(a.x*32+i*W+W/2,a.z*32+j*D+D/2)&&v.material==1);++exact;
   }
  }
 }
 assert(protect>0&&nForward>30000&&sForward>30000);
 auto full=refine_far_surface(base,0,0,detail,{}, {},true,160000,nullptr,nullptr,nullptr,1);
 assert(full&&full->detailViewOctant==-1);
 std::cout<<"PROJECTED PROTECTED "<<protect<<" exact "<<exact<<" forward "<<nForward<<' '<<sForward<<" PASS\n";
}
