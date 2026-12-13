#include "rendering/vulkan/meshing/GpuMeshTransactions.h"
#include <array>
#include <cstdlib>
#include <iostream>
#include <new>
#include <stdexcept>
using namespace OptiCraft::Vulkan;
namespace { int failAfter=-1, passed=0,total=0; }
void* operator new(size_t n){if(failAfter==0)throw std::bad_alloc();if(failAfter>0)--failAfter;if(void* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void* p) noexcept{std::free(p);}
void operator delete(void* p,size_t) noexcept{std::free(p);}
void check(bool ok,const char* msg,int fault=-1){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<msg<<" fault="<<fault<<'\n';}
constexpr std::array<uint32_t,2> n{4,4}, m{3,3};
void seed(GpuMeshTransactions& q){q.dirty(0,1);q.dirty(1,1);if(!q.startCount()||!q.finishCount(n,m))throw std::logic_error("seed failed");q.acceptPublish(q.verifyEmit(n,m));}
int main(){
    // A failure in each opaque or misc allocation of either job must leave
    // only completed candidates and retry the remainder, preserving live draws.
    for(int fault=0;fault<8;++fault){
        GpuMeshTransactions q(2,4096,4096,2);seed(q);auto oldO=q.opaqueUsed(),oldM=q.miscUsed();
        q.dirty(0,1);q.dirty(1,1);if(!q.startCount())return 2;
        bool threw=false, any=false;failAfter=fault;try{any=q.finishCount(n,m);}catch(const std::bad_alloc&){threw=true;}failAfter=-1;
        if(threw){check(false,"count metadata failure",fault);continue;}
        size_t good=0;if(any){auto c=q.verifyEmit(n,m);for(auto d:c)good+=d.valid;q.acceptPublish(c);}
        check(q.pendingCount()+good==2 && q.opaqueUsed()==oldO+good*32 && q.miscUsed()==oldM+good*96 && q.inFlightCount()==0,"count metadata failure",fault);
    }
    for(int fault=0;fault<4;++fault){
        GpuMeshTransactions q(2,4096,4096,2);q.dirty(0,1);q.dirty(1,1);if(!q.startCount())return 2;
        bool threw=false;BufferRange slab;failAfter=fault;try{slab=q.reserveFastOpaque(16,16);}catch(const std::bad_alloc&){threw=true;}failAfter=-1;
        check(!threw&&!slab&&q.opaqueUsed()==0&&q.miscUsed()==0&&q.phase()==GpuMeshTransactions::Phase::Counting,"two-arena reserve rollback",fault);
        if(!threw&&!slab){if(!q.finishCount(n,m))return 2;q.acceptPublish(q.verifyEmit(n,m));}
    }
    // two vector reserves + opaque pieces (3) + misc pieces (4) = nine fault points.
    for(int fault=0;fault<9;++fault){
        GpuMeshTransactions q(2,4096,4096,2);seed(q);const auto oldO=q.opaqueUsed(),oldM=q.miscUsed();
        q.dirty(0,1);q.dirty(1,1);if(!q.startCount())return 2;
        auto slab=q.reserveFastOpaque(16,16);if(!slab)return 2;
        std::array<GpuMeshTransactions::FastDraw,2> draws{{{6,4,0,uint32_t(slab.offset/8)},{6,4,0,uint32_t(slab.offset/8+4)}}};
        bool threw=false;failAfter=fault;try{q.finishFastOpaque(n,draws,m);}catch(const std::bad_alloc&){threw=true;}failAfter=-1;
        if(threw){check(false,"two-arena partition rollback",fault);continue;}
        auto c=q.verifyEmit(n,m);bool none=!c[0].valid&&!c[1].valid;q.acceptPublish(c);
        bool retry=q.startCount()&&q.jobs()[0].forceLegacy&&q.jobs()[1].forceLegacy;
        check(none&&retry&&q.opaqueUsed()==oldO&&q.miscUsed()==oldM&&q.stats().published==2,"two-arena partition rollback",fault);
        if(retry){if(!q.finishCount(n,m))return 2;q.acceptPublish(q.verifyEmit(n,m));}
    }
    // Invalid second entry must not cause a partial publication of the first.
    {
        GpuMeshTransactions q(2,4096,4096,2);seed(q);q.dirty(0,1);q.dirty(1,1);if(!q.startCount()||!q.finishCount(n,m))return 2;
        auto c=q.verifyEmit(n,m);auto bad=c;bad[1].miscBase++;bool rejected=false;
        try{q.acceptPublish(bad);}catch(const std::logic_error&){rejected=true;}
        bool intact=rejected&&q.stats().published==2&&q.inFlightCount()==2;check(intact,"whole-batch validation before commit");
        if(intact){q.acceptPublish(c);check(q.stats().published==4,"valid retry commits both");}else check(false,"valid retry commits both");
    }
    // verifyEmit must fail before mutating on metadata OOM, then acceptPublish
    // must allocate nothing: the caller has already recorded draw commands.
    {
        GpuMeshTransactions q(2,4096,4096,2);seed(q);
        for(int i=0;i<2;++i){q.dirty(0,1);q.dirty(1,1);if(!q.startCount()||!q.finishCount(n,m))return 2;
            auto c=q.verifyEmit(n,m);bool threw=false;failAfter=0;try{q.acceptPublish(c);}catch(const std::bad_alloc&){threw=true;}failAfter=-1;
            check(!threw,"allocation-free commit after verification",i);if(threw){if(i==0)check(false,"allocation-free commit after verification",1);break;}}
    }
    // First publication has no retirement buffer yet: force failure before
    // the first mutation, including after the result vector was allocated.
    for(int fault=0;fault<2;++fault){
        GpuMeshTransactions q(2,4096,4096,2);q.dirty(0,1);q.dirty(1,1);if(!q.startCount()||!q.finishCount(n,m))return 2;
        auto oldO=q.opaqueUsed(),oldM=q.miscUsed();bool threw=false;failAfter=fault;
        try{(void)q.verifyEmit(n,m);}catch(const std::bad_alloc&){threw=true;}failAfter=-1;
        auto c=q.verifyEmit(n,m);bool intact=threw&&c[0].valid&&c[1].valid&&q.stats().published==0&&q.opaqueUsed()==oldO&&q.miscUsed()==oldM;
        check(intact,"verification OOM preserves candidates",fault);q.acceptPublish(c);
    }
    // A rejected candidate cannot be resurrected by repeating verification.
    {
        GpuMeshTransactions q(2,4096,4096,2);seed(q);q.dirty(0,1);q.dirty(1,1);if(!q.startCount()||!q.finishCount(n,m))return 2;
        auto bad=n;bad[0]--;
        auto c=q.verifyEmit(bad,m);auto again=q.verifyEmit(n,m);
        check(!c[0].valid&&!again[0].valid&&again[1].valid,"rejected candidate cannot be revalidated");
        if(!again[0].valid)q.acceptPublish(again);
    }
    {
        GpuMeshTransactions q(2,4096,4096,2);seed(q);auto oldO=q.opaqueUsed(),oldM=q.miscUsed();
        q.dirty(0,1);q.dirty(1,1);if(!q.startCount())return 2;auto slab=q.reserveFastOpaque(16,16);if(!slab)return 2;
        std::array<GpuMeshTransactions::FastDraw,2> draws{{{6,4,0,uint32_t(slab.offset/8)},{6,4,0,uint32_t(slab.offset/8+4)}}};
        q.finishFastOpaque(n,draws,m);auto c=q.verifyEmit(n,m);q.acceptPublish(c);
        for(int i=0;i<3;++i)q.completedFrame();
        check(c[0].valid&&c[1].valid&&q.opaqueUsed()==oldO&&q.miscUsed()==oldM&&q.pendingCount()==0,"successful mixed fast publish and retirement");
    }
    std::cout<<passed<<'/'<<total<<'\n';return passed==total?0:1;
}
