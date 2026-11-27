#pragma once
#include "world/chunks/Gpu_World_Streaming_Policy.h"

// A previously loaded CPU chunk may be replaced by procedural GPU-owned data
// only if it is reproducible and has no saved or unsaved player edits. Saved
// source chunks stay on the CPU path until GPU import of persisted data exists.
namespace Gpu_Visual_Cpu_Retirement {
constexpr bool eligible(const Gpu_World_Streaming::Window& window,
                        int x,int y,int z,bool gpuProducerAvailable,
                        bool modified,bool saved) noexcept {
    return gpuProducerAvailable && !modified && !saved &&
        Gpu_World_Streaming::candidate(window,x,y,z);
}
}
