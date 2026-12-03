#include "rendering/vulkan/streaming/WorldResidencyBudget.h"
#include "rendering/vulkan/streaming/AdaptiveWorldWorkBudget.h"
#include <cassert>
#include <iostream>
#include <limits>
using namespace OptiCraft::Vulkan;
using namespace Gpu_World_Streaming;
int main(){
    Distances d;d.setRender(48);d.setCpu(6);d.setVertical(12);
    auto w=d.window(0,0,0);assert(zone(w,6,0,0)==Zone::Cpu&&zone(w,7,0,0)==Zone::Guard&&zone(w,8,0,0)==Zone::Gpu);
    assert(zone(w,30,1,0)==Zone::Outside&&zone(w,30,0,0)==Zone::Gpu);
    assert(zone(w,INT32_MIN,0,0)==Zone::Outside);
    for(int r:{2,5,23,24,48})for(int y:{-8,0,32})for(int h:{0,4,12}){
        Window q{0,y,0,r,h,6};uint64_t brute=0;
        for(int x=-r;x<=r;++x)for(int z=-r;z<=r;++z)for(int k=Config::world_min_chunk_y;k<=Config::world_max_chunk_y;++k){
            brute+=visible(q,x,k,z);assert((zone(q,x,k,z)==Zone::Gpu)==candidate(q,x,k,z));
        }assert(brute==requestedSlots(q));
    }
    d.setRender(3);assert(d.cpu()==3&&d.requestedCpu()==6);d.setRender(48);assert(d.cpu()==6&&d.cpu(false)==48);
    d.setVertical(0);assert(d.vertical()==Config::auto_vertical_render_distance(48));
    d.setRender(INT32_MAX);d.setCpu(INT32_MIN);assert(d.render()==48&&d.cpu()==2);
    std::cout<<"Stage76 exact window capacity, independent settings, guard, taper, fallback PASS\n";
    WorldResidencyBudget b({100,30,10,1000});
    auto dec=b.update({30,5,100,50},w,50,10);assert(dec.admissions==25&&!dec.pressure);
    dec=b.update({85,5,200,0},w,5,10);assert(dec.pressure&&!dec.hardLimit&&!dec.admissions);
    assert(b.update({81,0,200,0},w,5,10).pressure);assert(!b.update({70,0,200,0},w,5,10).pressure);
    assert(b.update({1,0,UINT64_MAX,1},w,5,10).hardLimit);
    assert(!b.update({1,0,0,0},w,5,0).admissions);
    assert(WorldResidencyBudget::plannedCapacity(w,1000,10,60)==60);
    assert(WorldResidencyBudget::evictionCandidate(w,49,0,0)&&!WorldResidencyBudget::evictionCandidate(w,48,0,0));
    std::cout<<"Stage75 slot/byte/queue pressure, hysteresis, saturation and safe eviction filter PASS\n";
    AdaptiveWorldWorkBudget a(10);auto q=a.quotaMs();using A=AdaptiveWorldWorkBudget;
    A::Sample s{1,20,{1,1,1,1,1},{20,20,20,20,20}};
    assert(a.observe(s)&&a.quotaMs()<q&&!a.observe(s));
    s.serial=2;s.frameMs=std::numeric_limits<double>::quiet_NaN();assert(!a.observe(s));
    A::Counts pending{100,100,100,100,100},caps{2,2,2,2,2},total{};
    for(int f=0;f<5;++f){auto grant=a.allocate(pending,caps);for(size_t i=0;i<A::Count;++i){assert(grant[i]<=caps[i]);total[i]+=grant[i];}}
    for(auto n:total){assert(n==1);}q=a.quotaMs();
    for(int f=2;f<=4;++f){s.serial=f;s.frameMs=5;assert(a.observe(s));}assert(a.quotaMs()>q);
    assert(a.allocate({},caps)==A::Counts{});assert(a.allocate(pending,{})==A::Counts{});
    std::cout<<"Stage77 timestamp validation, AIMD, per-lane caps and bounded fairness PASS\n";
}
