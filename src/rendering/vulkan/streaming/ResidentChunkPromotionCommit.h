#pragma once
#include "world/generation/World_Generator.h"
#include "rendering/vulkan/streaming/ResidentChunkPromotion.h"
#include "rendering/vulkan/worldgen/WorldgenParityAudit.h"
#include "world/chunks/Chunk_Manager.h"

namespace OptiCraft::Vulkan {
using PromotionCommitInbox=OptiCraft::Gpu_Promotion_Commit_Inbox;
// Only packed blocks/meta cross the ownership boundary. The stream's exclusive
// promotion token prevents producer replacements until the owner acknowledges.
inline PromotionCommitInbox::Handle submitResidentChunkPromotion(
    Chunk_Manager& manager,VulkanChunkStreamGpu& stream,
    VulkanChunkStreamGpu::PromotionToken token,uint64_t claim,
    VulkanChunkStreamGpu::ResidentReadback& snapshot) {
    const auto key=snapshot.source.key;
    if(!token || !claim || key.dimension<0 || key.dimension>UINT16_MAX ||
       !manager.gpu_promotion_ticket_active(token.cpuTicket) ||
       !stream.ownedPromotionCurrent(token,snapshot))return {};
    return manager.submit_gpu_promotion_commit({token.cpuTicket,claim,key.x,key.y,key.z,
        static_cast<uint16_t>(key.dimension),std::move(snapshot.words[0]),std::move(snapshot.words[1])});
}
} // namespace OptiCraft::Vulkan
