#include "rendering/vulkan/worldgen/ResumableWorldgenBudget.h"
#include "rendering/vulkan/worldgen/RegionalFloodSchedule.h"
#include "world/chunks/Gpu_World_Streaming_Policy.h"
#include "world/chunks/ChunkLoadScanBudget.h"
#include "world/chunks/GpuVisualScanPolicy.h"
#include <cassert>
#include <chrono>
#include <cmath>
#include <limits>
#include <iostream>
using namespace OptiCraft::Vulkan;
int main(){
    using Clock=ResumableWorldgenBudget::Clock;
    const auto now=Clock::now();
    ResumableWorldgenBudget b;
    b.reset(now);
    b.setRenderingLoad(9.0,true);
    assert(b.maySubmit(now));
    assert(!b.forced(now));
    assert(b.batchLimit()==8);
    // A fast GPU should amortize more command-buffer/fence overhead.
    b.dispatched(now,false);
    b.completed(now,0.16,8);
    assert(b.batchLimit()==16);
    b.dispatched(Clock::now(),false);
    b.completed(now,0.32,16);
    assert(b.batchLimit()==32);
    assert(b.batchLimit()<=ResumableWorldgenBudget::maxBatchSegments);
    assert(b.completedBatches()==2);
    assert(std::fabs(b.estimatedSegmentGpuMs()-0.02)<1e-8);
    // Heavy dispatches must quickly shrink back to single-segment batches.
    b.completed(now,25.0,8);
    assert(b.batchLimit()<=4);
    // Bad instrumentation must not divide by zero or poison the estimate.
    const auto previous=b.batchLimit();
    b.completed(now,std::numeric_limits<double>::quiet_NaN(),0);
    assert(b.batchLimit()==previous);
    assert(std::isfinite(b.estimatedSegmentGpuMs()));
    b.reset(now);
    b.setRenderingLoad(19.0,false);
    assert(!b.maySubmit(now+std::chrono::milliseconds(1)));
    assert(b.maySubmit(now+std::chrono::milliseconds(251)));
    assert(b.forced(now+std::chrono::milliseconds(251)));
    b.dispatched(now+std::chrono::milliseconds(251),true);
    assert(b.forcedBatches()==1);
    // A running region must continue under large frame headroom even when
    // the scheduler has not admitted another *new* worldgen job.
    b.reset(now);
    b.setRenderingLoad(1.9,false);
    assert(b.continuationHasHeadroom());
    assert(b.maySubmit(now));
    assert(!b.forced(now));
    b.setRenderingLoad(15.0,false);
    assert(!b.continuationHasHeadroom());
    assert(!b.maySubmit(now+std::chrono::milliseconds(1)));
    assert(b.maySubmit(now+std::chrono::milliseconds(251)));
    assert(b.forced(now+std::chrono::milliseconds(251)));
    // Every flood pass performs the exact same serial steps regardless of
    // where dispatch boundaries fall. The count covers the original bound.
    constexpr uint64_t actions = RegionalFloodSchedule::maxActions;
    constexpr uint64_t budgetedDispatches = RegionalFloodSchedule::maxDispatches;
    assert(budgetedDispatches*RegionalFloodSchedule::actionsPerDispatch>=actions);
    assert((budgetedDispatches-1)*RegionalFloodSchedule::actionsPerDispatch<actions);
    assert(budgetedDispatches<(actions+1023)/1024);
    b.reset(now);
    b.setRenderingLoad(8.0,true);
    b.dispatched(now,false);
    // Missing timestamps must not collapse an otherwise healthy batch.
    b.completed(now,std::numeric_limits<double>::quiet_NaN(),8);
    assert(b.batchLimit()==8);
    assert(b.maySubmit(Clock::now()));
    // Even under overload, NaN must never be converted to a time duration.
    b.reset(now);
    b.setRenderingLoad(19.0,true);
    b.dispatched(now,false);
    b.completed(now,std::numeric_limits<double>::quiet_NaN(),8);
    assert(b.batchLimit()==1);
    assert(!b.maySubmit(now));
    // Real CPU admission must not be charged for a GPU visual-ring skip.
    ChunkLoadScanBudget cpu(48, 128);
    assert(cpu.take(1000)==48);
    cpu.consume(48,0);
    assert(cpu.remainingCpuSlots()==48);
    assert(cpu.take(100)==48);
    cpu.consume(30,5);
    assert(cpu.remainingCpuSlots()==43);
    assert(cpu.scanned()==78);
    assert(cpu.take(50)==43);
    cpu.consume(43,43);
    assert(!cpu.available());
    assert(cpu.remainingCpuSlots()==0);
    ChunkLoadScanBudget gpuOnly(48, 128);
    gpuOnly.consume(48,0);gpuOnly.consume(48,0);gpuOnly.consume(32,0);
    assert(!gpuOnly.available());
    assert(gpuOnly.remainingCpuSlots()==48);
    // The next pump owns a fresh scan budget and may admit CPU work.
    ChunkLoadScanBudget nextPump(gpuOnly.remainingCpuSlots(),128);
    nextPump.consume(48,48);
    assert(nextPump.remainingCpuSlots()==0);
    // Reprioritization must not reset all scan progress on every player move.
    // Exactly one in four bounded probes is reserved for the fair cursor.
    std::size_t fairCount=0, nearCount=0;
    for(std::uint64_t i=0;i<256;++i)
        (GpuVisualScanPolicy::fairProbe(i) ? fairCount : nearCount)++;
    assert(fairCount==64 && nearCount==192);
    assert(GpuVisualScanPolicy::clampCursor(10000,9400)==600);
    assert(GpuVisualScanPolicy::clampCursor(10000,0)==0);
    // Admission never exceeds the bounded asynchronous 8-slot prep queue.
    Gpu_World_Streaming::Budget admission;
    while(admission.available()) ++admission.admissions;
    assert(admission.admissions==Gpu_World_Streaming::Budget::max_admissions);
    assert(admission.admissions<=8);
    std::cout<<"[PASS] adaptive resumable GPU worldgen budget, forced progress, admission cap\n";
}
