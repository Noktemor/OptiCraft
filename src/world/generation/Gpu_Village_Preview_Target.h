#pragma once
#include "world/generation/Gpu_Village_Batch_Plan.h"
#include "world/generation/Gpu_Village_Parity_Reference.h"
#include <cstdint>

// A probe batch and a candidate chunk MUST refer to the same 320x320 region.
// No promotion/publication may use a snapshot selected across a cell edge.
namespace Gpu_Village_Preview_Target {
constexpr bool matches(int32_t chunkX,int32_t chunkZ,int32_t cellX,int32_t cellZ)noexcept {
    return Gpu_Village_Batch_Plan::floor_div(int64_t(chunkX),10)==cellX &&
           Gpu_Village_Batch_Plan::floor_div(int64_t(chunkZ),10)==cellZ;
}
// Stage188: a cell match is not proof of a *current* chunk. Validate the
// preview's immutable source provenance before consuming any GPU queue time.
constexpr bool witness_eligible(Gpu_Village_Parity_Reference::ChunkKey requested,
                                Gpu_Village_Parity_Reference::ChunkKey stamped,
                                bool ready,uint64_t ticket,uint64_t epoch,
                                bool ownedResident)noexcept {
    return ready && ticket!=0 && epoch!=0 && ownedResident && stamped==requested;
}
}
