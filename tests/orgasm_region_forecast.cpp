#include "world/chunks/Orgasm_Region_Forecast.h"
#include <cassert>
#include <set>
#include <iostream>
int main(){
    using P=Chunk_Residency::Region_Prewarm_Plan;
    assert(P::region(-1)==-1&&P::region(-8)==-1&&P::region(-9)==-2);
    for(int x:{-41,-8,-1,0,7,8,43})for(int z:{-20,-1,0,7,30})
      for(float v:{0.f,300.f,-300.f,1000.f,-1000.f}){
        auto p=P::predict(x,z,16,16,v,v*.5f,.5f);
        assert(p.count&&p.count<=P::capacity&&p.targets[0].x==P::region(x)&&p.targets[0].z==P::region(z));
        std::set<std::pair<int,int>> seen;float eta=-1;
        for(size_t i=0;i<p.count;++i){
            const auto& t=p.targets[i];assert(t.eta>=eta&&t.count>=1&&t.count<=4);
            eta=t.eta;assert(seen.emplace(t.x,t.z).second);
            for(size_t j=0;j<t.count;++j)assert(P::region(t.sample[j].x)==t.x&&P::region(t.sample[j].z)==t.z);
        }
        if(v==300.f||v==-300.f)assert(p.count>=2);
      }
    const auto fast=P::predict(0,0,16,16,1000,0,1);
    assert(fast.count>=4&&fast.count<=P::capacity);
    std::cout<<"175 signed region forecasts incl 300/1000 block/s, bounded path targets PASS\n";
}
