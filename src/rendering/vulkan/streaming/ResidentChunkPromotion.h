#pragma once
#include "rendering/vulkan/streaming/VulkanChunkStreamGpu.h"
#include "world/chunks/Chunk.h"

namespace OptiCraft::Vulkan {
// Owner-thread preparation only; this is deliberately NOT a world insertion.
// The caller must reserve the absent CPU slot, prove authoritative GPU ownership
// (not merely gpuBlockLightOwned), and exclude concurrent producers until commit.
// A fresh CPU instance must be registered with the normal lighting/save pipeline.
inline std::unique_ptr<Chunk> prepareResidentChunkPromotion(
    const VulkanChunkStreamGpu& stream,const VulkanChunkStreamGpu::ResidentReadback& snapshot,
    ChunkKey expected,const World_Generator& generator,bool rebuildLight=false) {
    if (snapshot.source.key!=expected || expected.dimension<0 || expected.dimension>UINT16_MAX ||
        !stream.residentReadbackQuiescent(snapshot)) return {};
    const uint32_t zero=0;
    const auto light=rebuildLight?std::span<const uint32_t>(&zero,1):std::span<const uint32_t>(snapshot.words[2]);
    auto result=Chunk::from_resident_words(expected.x,expected.y,expected.z,
        static_cast<Dimension_Id>(expected.dimension),generator,
        snapshot.words[0],snapshot.words[1],light);
    if (!stream.residentReadbackQuiescent(snapshot)) return {};
    return result;
}
// Build a CPU-owned chunk from the INDEPENDENTLY VERIFIED GPU village result,
// not from the original pre-village resident source.  This is preparation only:
// the real owner must still reserve promotion and commit through Chunk_Manager.
// Light is deliberately reset: initial skylight and arrival propagation are
// rebuilt by the normal CPU promotion/registration path.
template<class Source,class Target>
inline std::unique_ptr<Chunk> prepareCertifiedVillageChunk(
    const Source& source,const Target& target,
    ChunkKey expected,const World_Generator& generator) {
    const auto proof=target.villageReadbackProof;
    if(!source.ready || source.villagePreviewOnly || !source.ticket ||
       !target.ready || !target.villagePreviewOnly || !target.ticket ||
       source.device!=target.device || !source.device ||
       !source.villageWorldEpoch || source.villageWorldEpoch!=target.villageWorldEpoch ||
       source.villageChunk!=Gpu_Village_Parity_Reference::ChunkKey{expected.x,expected.y,expected.z} ||
       target.villageChunk!=source.villageChunk || !proof ||
       !proof->validFor(source.villageChunk,source.ticket,target.ticket,source.villageWorldEpoch) ||
       expected.dimension<0 || expected.dimension>UINT16_MAX ||
       generator.get_dimension_id()!=static_cast<Dimension_Id>(expected.dimension))return {};
    static constexpr uint32_t dark=0;
    return Chunk::from_resident_words(expected.x,expected.y,expected.z,
        static_cast<Dimension_Id>(expected.dimension),generator,
        std::span<const uint32_t>(proof->packed.data(),Gpu_Village_Parity_Reference::blockWords),
        std::span<const uint32_t>(proof->packed.data()+Gpu_Village_Parity_Reference::blockWords,
                                  Gpu_Village_Parity_Reference::metaWords),
        std::span<const uint32_t>(&dark,1));
}
} // namespace OptiCraft::Vulkan
