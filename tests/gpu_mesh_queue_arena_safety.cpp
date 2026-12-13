#include "rendering/vulkan/meshing/GpuMeshTransactions.h"
#include <cstdlib>
#include <iostream>
#include <new>
#include <array>
using namespace OptiCraft::Vulkan;
namespace { long failAfter=-1; size_t allocations=0; int passed=0, total=0; }
void* operator new(size_t n) {
    if(failAfter==0) throw std::bad_alloc();
    if(failAfter>0) --failAfter;
    ++allocations;
    if(void* p=std::malloc(n?n:1))return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete(void* p,size_t) noexcept {std::free(p);}
void check(bool ok,const char* name){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
int main(){
    {
        GpuMeshTransactions q(8,4096,4096,2);
        const auto start=allocations;
        for(uint32_t i=1;i<=100000;++i){q.dirty(0,i);q.dirty(0,i,1,true);q.evict(0,i);}
        const auto churn=allocations-start;
        std::cout<<"Queue allocation calls during 100000 churn cycles: "<<churn<<'\n';
        check(churn==0,"no allocation on enqueue/promotion/cancel");
        check(q.pendingCount()==0&&!q.startCount(),"cancelled work absent");
        q.dirty(0,100001);q.dirty(1,1,1,true);
        check(q.startCount()&&q.jobs().size()==1&&q.jobs()[0].slot==1,"priority retained");
        const uint32_t zero=0;
        if(!q.finishCount({&zero,1},{&zero,1}))return 2; q.acceptPublish(q.verifyEmit({&zero,1},{&zero,1}));
        check(q.startCount()&&q.jobs()[0].slot==0,"ordinary task preserved");
        q.cancelInFlight();
    }
    for(int fault=0;fault<3;++fault){
        RangeArena a(1024);auto first=a.allocate(1,1);bool threw=false;
        failAfter=fault;try{(void)a.allocate(64,64);}catch(const std::bad_alloc&){threw=true;}failAfter=-1;
        auto next=a.allocate(64,64);
        check(threw&&first&&a.owns(*first)&&next&&next->offset==64&&a.used()==65,"allocation failure preserves arena");
    }
    for(int fault=0;fault<5;++fault){
        RangeArena a(1024);auto slab=*a.allocate(256,1);std::array<BufferRange,2> retained{{{32,32},{96,32}}};
        bool threw=false;failAfter=fault;try{(void)a.partition(slab,retained);}catch(const std::bad_alloc&){threw=true;}failAfter=-1;
        check(threw&&a.owns(slab)&&a.used()==256&&a.freeFragments()==1,"partition failure preserves slab");
    }
    {
        RangeArena a(1024);auto x=*a.allocate(128,1);auto y=*a.allocate(128,1);a.release(x);
        bool ok=false;failAfter=0;try{ok=a.release(y);}catch(const std::bad_alloc&){}failAfter=-1;
        check(ok&&a.used()==0&&a.freeFragments()==1&&a.allocate(1024,1).has_value(),"release coalesces without host allocation");
    }
    {
        RangeArena a(1024);auto slab=*a.allocate(256,1);std::array<BufferRange,2> retained{{{32,32},{96,32}}};
        check(a.partition(slab,retained)&&a.used()==64&&a.owns(retained[0])&&a.owns(retained[1]),"successful partition retains exact ranges");
        check(a.release(retained[0])&&a.release(retained[1])&&a.freeFragments()==1&&a.used()==0,"partition ranges coalesce");
    }
    std::cout<<passed<<'/'<<total<<'\n';return passed==total?0:1;
}
