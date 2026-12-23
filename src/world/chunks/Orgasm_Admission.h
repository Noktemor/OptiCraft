#pragma once
#include "world/chunks/Chunk_Residency_Plan.h"
#include "world/chunks/ChunkLoadScanBudget.h"
#include "world/chunks/Gpu_World_Streaming_Policy.h"

namespace Chunk_Residency {
// Snapshot of the owner's existing RAM/time pressure for one admission pass.
// CPU capacity is already reduced by Mesh_Work_Budget. Reserve part of that
// capacity against background work only, so a turn can still admit a near face.
struct Admission {
    std::size_t reserve, cpu_scan, gpu_scan, gpu_checks, gpu_offers;

    static Admission limits(unsigned pressure,std::size_t capacity,const Forecast& forecast){
        if(pressure>=3)return {};
        const auto& v=forecast.velocity;
        const bool fast=v[0]*v[0]+v[1]*v[1]+v[2]*v[2]>=128.f*128.f;
        const auto face=fast ? std::min<std::size_t>(9,capacity/4) : 0;
        const auto keep=pressure==2 ? capacity/2 : pressure==1 ? capacity/4 : face;
        using GPU=Gpu_World_Streaming::Budget;
        return {keep,ChunkLoadScanBudget::defaultScanLimit>>pressure,
                std::size_t{128}>>pressure,GPU::max_checks>>pressure,
                GPU::max_admissions>>pressure};
    }

    std::size_t slots(int priority,std::size_t remaining)const noexcept{
        if(!cpu_scan)return 0;
        if(priority<Forecast::background)return remaining;
        return remaining>reserve ? remaining-reserve : 0;
    }
    bool can_probe(std::size_t scanned,const Gpu_World_Streaming::Budget& gpu)const noexcept{
        return scanned<gpu_scan && gpu.checks<gpu_checks && gpu.admissions<gpu_offers;
    }
};
}
