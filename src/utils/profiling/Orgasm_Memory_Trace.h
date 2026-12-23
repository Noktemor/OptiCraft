#pragma once
#include "utils/profiling/Mesh_Trace.h"
#if defined(__linux__) && defined(__GLIBC__)
#include <malloc.h>
#endif

namespace Orgasm_Trace {
inline long long rss_bytes() noexcept {
    long long rss=-1;
#if defined(__linux__)
    if(auto* f=std::fopen("/proc/self/status","r")){
        char line[256];
        long long kb;
        while(std::fgets(line,sizeof(line),f)){
            if(std::sscanf(line,"VmRSS: %lld kB",&kb)==1){rss=kb*1024;break;}
        }
        std::fclose(f);
    }
#endif
    return rss;
}
// Called by the existing once-per-second host sampler, outside scheduler locks.
inline void host(unsigned pressure,std::size_t capacity,std::size_t outstanding,
                 uint64_t available,uint64_t total) noexcept {
    if(!Mesh_Trace::on())return;
    Mesh_Trace::event("oc_host",rss_bytes(),pressure,capacity,outstanding,available,total);
#if defined(__linux__) && defined(__GLIBC__)
#if __GLIBC_PREREQ(2,33)
    const auto alloc=::mallinfo2();
    Mesh_Trace::event("oc_host_allocator",alloc.uordblks,alloc.fordblks,alloc.hblkhd,alloc.arena,alloc.keepcost,alloc.ordblks);
#endif
#endif
}

// Reuse the renderer's snapshot, without an extra Vulkan query.
template<class Memory>
inline void gpu(uint64_t frame,const Memory& memory) noexcept {
    if(!frame)return;
    Mesh_Trace::event("oc_vk_memory",frame,memory.local(),memory.total(),
        memory.driverBudget?static_cast<int64_t>(memory.localUsed()):-1,
        memory.localBudget());
}
}
