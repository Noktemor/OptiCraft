#include "rendering/vulkan/streaming/VulkanFeedLifecycleInbox.h"
#include <cstdlib>
#include <new>
#include <iostream>
using namespace OptiCraft::Vulkan;
namespace OptiCraft::Vulkan {size_t ChunkKeyHash::operator()(const ChunkKey& k)const noexcept{return size_t(uint32_t(k.x));}}
// Fault only the tested allocation on this thread, not the test's logging.
static thread_local int fail_after=-1;
void* operator new(std::size_t n){
    if(fail_after>=0 && fail_after--==0){fail_after=-1;throw std::bad_alloc();}
    if(auto* p=std::malloc(n?n:1))return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}
int main(){int pass=0,total=0;auto check=[&](bool b,const char* n){++total;pass+=b;std::cout<<(b?"PASS ":"FAIL ")<<n<<'\n';};
    for(int failure=0;failure<3;++failure){
        VulkanFeedLifecycleInbox inbox;bool accepted=false;fail_after=failure;
        try{accepted=inbox.chunkUnloaded({0,1,0,0},0);}catch(const std::bad_alloc&){}
        fail_after=-1;auto b=inbox.take();
        check(accepted&&b.reset&&b.unloaded.empty(),"allocation failure posting unload becomes safe rebuild");
        check(inbox.chunkUnloaded({0,2,0,0},0)&&inbox.take().unloaded.size()==1,"normal post recovers after failed allocation");
    }
    for(int failure=0;failure<3;++failure){
        VulkanFeedLifecycleInbox inbox;inbox.chunkUnloaded({0,1,0,0});auto old=inbox.take();inbox.chunkUnloaded({0,2,0,0});
        bool threw=false;fail_after=failure;
        try{inbox.retry(std::move(old));}catch(const std::bad_alloc&){threw=true;}
        fail_after=-1;auto b=inbox.take();
        check(!threw&&b.reset&&b.unloaded.empty(),"allocation failure merging retry becomes safe rebuild");
    }
    std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;
}
