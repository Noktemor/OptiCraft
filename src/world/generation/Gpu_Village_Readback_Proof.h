#pragma once

#include "world/generation/Gpu_Village_Parity_Reference.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

// Post-fence, CPU-side independent verification of the COMPLETE GPU output.
// Unlike the compute audit's 52-byte certificate, this proves the actual
// private output bytes can be reconstructed without trusting a shader verdict.
// Only the low-frequency village parity path performs this 96 KiB readback;
// far chunk generation/meshing must remain GPU-resident.
namespace Gpu_Village_Readback_Proof {
using Gpu_Village_Parity_Reference::Reference;
using Gpu_Village_Parity_Reference::ChunkKey;
using Gpu_Village_Parity_Reference::Packed;

struct Proof {
    ChunkKey chunk{};
    uint64_t sourceTicket=0,targetTicket=0,worldEpoch=0;
    Packed packed{};
    bool validFor(ChunkKey key,uint64_t source,uint64_t target,uint64_t epoch)const noexcept{
        return sourceTicket && targetTicket && sourceTicket!=targetTicket && worldEpoch &&
            chunk==key && sourceTicket==source && targetTicket==target && worldEpoch==epoch;
    }
};
// No truncation, hashes, probabilistic comparisons or implicit no-op acceptance.
inline std::shared_ptr<const Proof> verify(const Reference& reference,
    uint64_t targetTicket,std::span<const uint32_t> gpuWords) {
    if(!targetTicket || targetTicket==reference.sourceTicket || !reference.cpuFinalized ||
       !reference.sourceTicket || !reference.worldEpoch || gpuWords.size()!=reference.packed.size())return {};
    if(!std::equal(gpuWords.begin(),gpuWords.end(),reference.packed.begin()))return {};
    auto proof=std::make_shared<Proof>();
    proof->chunk=reference.chunk;
    proof->sourceTicket=reference.sourceTicket;
    proof->targetTicket=targetTicket;
    proof->worldEpoch=reference.worldEpoch;
    std::copy(gpuWords.begin(),gpuWords.end(),proof->packed.begin());
    return proof;
}
}
