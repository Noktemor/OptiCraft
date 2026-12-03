#include "rendering/vulkan/streaming/GpuOwnedReservePolicy.h"
#include "world/chunks/Gpu_World_Distances.h"
#include <cassert>
#include <cstdint>
#include <iostream>

int main() {
    using OptiCraft::Vulkan::GpuOwnedReservePolicy;
    assert(GpuOwnedReservePolicy::choose(63,6)==0);
    assert(GpuOwnedReservePolicy::choose(512,6)==128);
    assert(GpuOwnedReservePolicy::choose(4096,6)==2746);
    assert(GpuOwnedReservePolicy::choose(4096,8)==1930);
    assert(GpuOwnedReservePolicy::choose(4096,12)==1024);
    // Never starve the CPU mirror or exceed the actual shared slot table.
    for (uint32_t total=64;total<=4096;total+=16) {
        for(int near=2;near<=48;++near){
            const auto owned=GpuOwnedReservePolicy::choose(total,near);
            assert(owned<=total && total-owned>=total/4);
            if(total>1024)assert(owned>=total/4);
        }
    }
    for(int near=2;near<=48;++near)
        assert(GpuOwnedReservePolicy::choose(4096,near)>=
               GpuOwnedReservePolicy::choose(4096,near+1));
    using namespace Gpu_World_Streaming;
    for(int radius=2;radius<=20;++radius){
        for(int cpu=2;cpu<=radius;++cpu){
            const Window w{0,0,0,radius,4,cpu};
            uint64_t brute=0;
            for(int x=-radius;x<=radius;++x)
                for(int z=-radius;z<=radius;++z)
                    for(int y=-4;y<=4;++y)
                        if(candidate(w,x,y,z))++brute;
            assert(requestedGpuSlots(w)==brute);
        }
    }
    Budget b{};
    for(size_t i=0;i<Budget::max_admissions;++i){assert(b.available());++b.admissions;++b.checks;}
    assert(!b.available());
    std::cout<<"GPU-owned adaptive reserve and bounded admission: PASS\n";
}
