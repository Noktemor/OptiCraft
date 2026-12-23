#include "world/chunks/Orgasm_Far_Horizon.h"
#include <cassert>
#include <iostream>
using namespace Chunk_Residency;
static uint64_t digest(const Far_Horizon_Frame& f){
 uint64_t h=1469598103934665603ULL;auto mix=[&](uint64_t v){h=(h^v)*1099511628211ULL;};
 for(auto& c:f.cells){mix(c.detailN);mix(c.fineOffset);for(auto v:c.detailHeight)mix(uint16_t(v));for(auto v:c.detailMaterial)mix(v);}
 for(auto v:f.fineSamples){mix(uint16_t(v.height));mix(v.material);}
 return h;
}
int main(){
 auto height=[](int x,int z){return 100+int(20*std::sin(.013*x)+12*std::cos(.018*z));};
 auto material=[](int,int){return uint16_t(1);};
 auto fn=[&](int cx,int cz,int x,int z,int foot){
  bool hydro=std::max(std::abs(int64_t(x)-int64_t(cx)*32),std::abs(int64_t(z)-int64_t(cz)*32))<16*32;
  return std::pair{height(x,z)+(hydro?3:0)+foot%3,uint16_t(hydro?7:1)};
 };
 auto base=build_far_horizon(0,0,height,material,63,7,{},[&](int x,int z,int foot){return fn(0,0,x,z,foot);});assert(base);
 auto make=[&](int cx,int cz,int view,const std::shared_ptr<const Far_Horizon_Frame>& previous,bool history,uint32_t budget=96000){
  return refine_far_surface(base,cx,cz,[&](int x,int z,int foot){return fn(cx,cz,x,z,foot);},{},previous,true,budget,nullptr,nullptr,nullptr,view,history);
 };
 auto a=make(0,0,1,{},true),b=make(0,0,5,a,true),again=make(0,0,1,b,true);
 auto b0=make(0,0,5,a,false),again0=make(0,0,1,b0,false);
 assert(a&&b&&again&&b0&&again0&&digest(*b)==digest(*b0)&&digest(*again)==digest(*again0));
 assert(b->turnHistory&&b->historyStoredSamples&&b->historyBytes<350000);
 assert(again->historyReusedSamples>0&&again->reusedSamples==again->refinedSamples&&again->refinedSamples==96000);
 assert(!again0->turnHistory&&again0->historyReusedSamples==0&&again0->reusedSamples<again0->refinedSamples);
 auto moved=make(4,-4,7,again,true), moved0=make(4,-4,7,again,false);
 auto returned=make(0,0,1,moved,true),returned0=make(0,0,1,moved0,false);
 assert(moved&&moved0&&returned&&returned0&&digest(*moved)==digest(*moved0)&&digest(*returned)==digest(*returned0));
 auto noCache=make(0,0,5,again,false);assert(noCache&&!noCache->turnHistory&&noCache->historyReusedSamples==0);
 auto full=make(0,0,1,again,true,160000);assert(full&&!full->turnHistory&&full->historyReusedSamples==0&&full->detailViewOctant==-1);
 std::cout<<"TURN HISTORY "<<b->historyStoredSamples<<" samples "<<b->historyBytes<<" bytes; return "<<again0->reusedSamples<<" -> "<<again->reusedSamples<<" history "<<again->historyReusedSamples<<" exact; moved policy and pressure PASS\n";
}
