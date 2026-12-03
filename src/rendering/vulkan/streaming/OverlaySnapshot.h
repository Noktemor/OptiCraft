#pragma once
#include "world/generation/Gpu_Overlay_Reference.h"
#include "rendering/vulkan/lighting/SkyRoofPalette.h"
#include "world/generation/Gpu_Village_Readback_Proof.h"
#include "world/generation/Gpu_Village_Parity_Reference.h"
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
namespace OptiCraft::Vulkan {
// Main graphics thread only. Strong references in queued source-only packets
// and frame slots protect bytes until their fence; weak references can expire
// or become stale at any time. A leased snapshot must not be modified.
struct OverlaySnapshot {
    static constexpr VkDeviceSize blockBytes=65536, metaBytes=32768;
    VulkanDeviceBuffer buffer;
    VkDevice device=VK_NULL_HANDLE;
    uint64_t ticket=0;
    bool ready=false;
    // Stage183: parity alone does not validate skylight, neighbour meshing,
    // gameplay revision or persistence. Private previews cannot enter streams.
    bool villagePreviewOnly=false;
    // Set only by a checked owner-thread source of procedural GPU chunks.
    // Non-provenanced legacy sources are never eligible for village promotion.
    Gpu_Village_Parity_Reference::ChunkKey villageChunk{};
    uint64_t villageWorldEpoch=0;
    // Optional 96 KiB post-fence host proof, for the private village result only.
    // Never attached to normal streamed chunks.
    std::shared_ptr<const Gpu_Village_Readback_Proof::Proof> villageReadbackProof;
    SkyRoofPalette skyRoof{};
};
inline std::shared_ptr<OverlaySnapshot> acquireOverlay(const OverlayReference& ref,VkDevice device) {
    auto p=ref.source.lock();
    if(!p || !ref.ticket || p->ticket!=ref.ticket || !p->ready || p->device!=device ||
        !p->buffer || p->villagePreviewOnly || p->buffer.size()!=OverlaySnapshot::blockBytes+OverlaySnapshot::metaBytes) return {};
    return p;
}
}
