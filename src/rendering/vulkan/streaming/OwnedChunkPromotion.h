#pragma once
#include "rendering/vulkan/streaming/ResidentChunkPromotionCommit.h"

namespace OptiCraft::Vulkan {
// Owner-thread transaction spanning the CPU scheduler and GPU streamer.
// Keep this token until retirement is acknowledged; canceling a readback
// never releases CPU generation exclusion. No implicit discard on destruction.
class ClaimedGpuChunk {
    Chunk_Manager* manager_;
    VulkanChunkStreamGpu::OwnershipToken owner_;
    uint64_t claim_;
    // Only the column producer issues this proof after the recovery writer succeeds.
    // Owned block/meta pages cannot be replaced before the CPU handoff.
    bool recoveryDurable_;
    ClaimedGpuChunk(Chunk_Manager* manager,VulkanChunkStreamGpu::OwnershipToken owner,uint64_t claim,bool recoveryDurable=false)
        :manager_(manager),owner_(owner),claim_(claim),recoveryDurable_(recoveryDurable){}
    friend class OwnedColumnProducer; // constructs only after world-owner grant and GPU admission
    friend std::optional<ClaimedGpuChunk> submitClaimedGpuChunk(Chunk_Manager&,VulkanChunkStreamGpu&,uint64_t,LiveChunkPacket&&);
public:
    Chunk_Manager* manager() const {return manager_;}
    VulkanChunkStreamGpu::OwnershipToken owner() const {return owner_;}
    uint64_t claim() const {return claim_;}
    bool recoverySnapshotDurable() const noexcept {return recoveryDurable_;}
};
inline glm::ivec3 claimedPosition(const ClaimedGpuChunk& chunk) {
    return {chunk.owner().key.x,chunk.owner().key.y,chunk.owner().key.z};
}
inline bool claimedChunkCurrent(Chunk_Manager& manager,const ClaimedGpuChunk& chunk) {
    const auto p=claimedPosition(chunk);
    return chunk.manager()==&manager && manager.gpu_claim_read_view()->current_serial(p.x,p.y,p.z,chunk.claim());
}
// Reserve before scheduling procedural GPU work. Caller retains the ticket
// while generating; cancellation of unsubmitted work uses cancel_gpu_chunk_claim.
// Failed source admission rolls back a bound claim; failed bind leaves the
// pending claim available for explicit cancellation. No CPU fallback races.
inline std::optional<ClaimedGpuChunk> submitClaimedGpuChunk(Chunk_Manager& manager,
    VulkanChunkStreamGpu& stream,uint64_t claim,LiveChunkPacket&& packet) {
    const auto key=packet.position;
    if(key.dimension<0 || key.dimension>UINT16_MAX)return std::nullopt;
    const glm::ivec3 position{key.x,key.y,key.z};
    if(!manager.bind_gpu_chunk_claim(position,static_cast<Dimension_Id>(key.dimension),claim))return std::nullopt;
    try {
        auto owner=stream.submitOwnedGpuSnapshot(std::move(packet));
        if(owner)return ClaimedGpuChunk{&manager,*owner,claim};
    } catch(...) {
        manager.release_gpu_chunk_claim(position,claim);
        throw;
    }
    manager.release_gpu_chunk_claim(position,claim);
    return std::nullopt;
}
// Convenience path for an already available source; two-phase producers
// should call claim_gpu_chunk before generation instead.
inline std::optional<ClaimedGpuChunk> admitOwnedChunk(Chunk_Manager& manager,
    VulkanChunkStreamGpu& stream,LiveChunkPacket&& packet) {
    const auto key=packet.position;
    if(key.dimension<0 || key.dimension>UINT16_MAX)return std::nullopt;
    const glm::ivec3 position{key.x,key.y,key.z};
    const auto claim=manager.claim_gpu_chunk(position,static_cast<Dimension_Id>(key.dimension));
    if(!claim)return std::nullopt;
    try {
        auto owned=submitClaimedGpuChunk(manager,stream,claim,std::move(packet));
        if(!owned)manager.cancel_gpu_chunk_claim(position,claim);
        return owned;
    } catch(...) {
        // A bind failure may throw before the claim became bound.
        manager.cancel_gpu_chunk_claim(position,claim);
        throw;
    }
}
inline std::optional<VulkanChunkStreamGpu::PromotionToken> beginOwnedChunkPromotion(
    Chunk_Manager& manager,VulkanChunkStreamGpu& stream,const ClaimedGpuChunk& chunk,uint64_t ticket) {
    // The graphics owner receives an already granted reservation. Every
    // failure after taking the ticket returns it through the cancel inbox.
    if(!ticket)return std::nullopt;
    try {
        if(!manager.gpu_promotion_ticket_active(ticket) || !claimedChunkCurrent(manager,chunk) ||
           stream.ownershipState(chunk.owner())!=VulkanChunkStreamGpu::OwnershipState::Resident){
            manager.defer_gpu_chunk_promotion_cancel(ticket);return std::nullopt;
        }
        auto token=stream.beginOwnedPromotion(chunk.owner(),ticket);
        if(!token)manager.defer_gpu_chunk_promotion_cancel(ticket);
        return token;
    }catch(...){manager.defer_gpu_chunk_promotion_cancel(ticket);throw;}
}
inline bool cancelOwnedChunkPromotion(Chunk_Manager& manager,VulkanChunkStreamGpu& stream,
    const ClaimedGpuChunk& chunk,VulkanChunkStreamGpu::PromotionToken token) {
    // Exact stream token is sufficient for cancellation even after world revocation.
    if(chunk.manager()!=&manager || token.source!=chunk.owner() ||
       !stream.cancelOwnedPromotion(token))return false;
    // Manager may already have canceled a reservation after camera movement.
    manager.defer_gpu_chunk_promotion_cancel(token.cpuTicket);
    return true;
}
inline PromotionCommitInbox::Handle submitOwnedChunkPromotion(Chunk_Manager& manager,VulkanChunkStreamGpu& stream,
    const ClaimedGpuChunk& chunk,VulkanChunkStreamGpu::PromotionToken token,
    VulkanChunkStreamGpu::ResidentReadback& snapshot) {
    if(!claimedChunkCurrent(manager,chunk) || token.source!=chunk.owner())return {};
    return submitResidentChunkPromotion(manager,stream,token,chunk.claim(),snapshot);
}
// Validate the certified village on the graphics owner and copy only its
// immutable proof words. The CPU owner never dereferences the GPU proof.
template<class Source,class Target>
inline PromotionCommitInbox::Handle submitCertifiedVillagePromotion(
    Chunk_Manager& manager,VulkanChunkStreamGpu& stream,
    const ClaimedGpuChunk& owner,VulkanChunkStreamGpu::PromotionToken token,
    const VulkanChunkStreamGpu::ResidentReadback& sourceReadback,
    const Source& sourceWitness,const Target& target) {
    const auto key=owner.owner().key;
    const auto proof=target.villageReadbackProof;
    if(!claimedChunkCurrent(manager,owner) || token.source!=owner.owner() ||
       key.dimension<0 || key.dimension>UINT16_MAX ||
       !manager.gpu_promotion_ticket_active(token.cpuTicket) ||
       !stream.ownedPromotionCurrent(token,sourceReadback) ||
       !sourceWitness.ready || sourceWitness.villagePreviewOnly || !sourceWitness.ticket ||
       !target.ready || !target.villagePreviewOnly || !target.ticket ||
       sourceWitness.device!=target.device || !sourceWitness.device ||
       !sourceWitness.villageWorldEpoch || sourceWitness.villageWorldEpoch!=target.villageWorldEpoch ||
       sourceWitness.villageChunk!=Gpu_Village_Parity_Reference::ChunkKey{key.x,key.y,key.z} ||
       target.villageChunk!=sourceWitness.villageChunk || !proof ||
       !proof->validFor(sourceWitness.villageChunk,sourceWitness.ticket,target.ticket,sourceWitness.villageWorldEpoch))return {};
    try {
        const auto* begin=proof->packed.data();
        const auto* meta=begin+Gpu_Village_Parity_Reference::blockWords;
        return manager.submit_gpu_promotion_commit({token.cpuTicket,owner.claim(),key.x,key.y,key.z,
            static_cast<uint16_t>(key.dimension),std::vector<uint32_t>(begin,meta),
            std::vector<uint32_t>(meta,meta+Gpu_Village_Parity_Reference::metaWords)});
    }catch(...){return {};}
}
// Call only for reproducible or durably saved data; the stream remains protected
// until record() acknowledges retirement. A promoted source uses the same ack.
inline bool discardClaimedGpuChunk(Chunk_Manager& manager,VulkanChunkStreamGpu& stream,
    const ClaimedGpuChunk& chunk) {
    return claimedChunkCurrent(manager,chunk) && stream.discardOwnedChunk(chunk.owner());
}
inline bool releaseRetiredGpuChunk(Chunk_Manager& manager,VulkanChunkStreamGpu& stream,
    const ClaimedGpuChunk& chunk) {
    // Call after a successful stream record/retirement (or authorized idle
    // teardown). A different stream is not proof of retirement.
    if(chunk.manager()!=&manager || chunk.owner().owner!=&stream ||
       stream.ownershipState(chunk.owner()))return false;
    // A previous request may already have been acknowledged. Do not retain
    // retired scheduler attempts forever when their exact serial disappears.
    if(!claimedChunkCurrent(manager,chunk))return true;
    manager.defer_retired_gpu_chunk_release(claimedPosition(chunk),chunk.claim());
    // The next poll observes authoritative revocation. Never grant CPU access
    // on the graphics thread, even if the GPU has already retired the source.
    return false;
}
} // namespace OptiCraft::Vulkan
