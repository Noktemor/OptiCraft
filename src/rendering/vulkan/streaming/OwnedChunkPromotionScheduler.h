#pragma once
#include "rendering/vulkan/streaming/OwnedChunkPromotion.h"
#include "world/chunks/Gpu_World_Streaming_Policy.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <utility>

namespace OptiCraft::Vulkan {
// Owner thread; one instance per world/stream. After stream.record and BOTH
// lighting schedulers' observe/publication, before the render pass. Only this
// client may transition its active tokens or consume their readbacks. Submit
// the frame normally; after an aborted frame use authorized idle teardown.
// Caller retains the long-lived registry, removes only acknowledged releases,
// and drains all attempts (disable admission) before replacing the world.
class OwnedChunkPromotionScheduler {
    using Stream=VulkanChunkStreamGpu;
    using State=Stream::OwnershipState;
    using Inbox=OptiCraft::Gpu_Promotion_Request_Inbox;
    struct Pending { ClaimedGpuChunk chunk; Inbox::Handle grant; };
    struct Attempt {
        ClaimedGpuChunk chunk;
        Stream::PromotionToken token;
        enum Phase {Reading,Draining,Retiring,CancelOnly,AwaitCommit} phase=Reading;
        PromotionCommitInbox::Handle commit;
        bool certified=false;
    };
public:
    // Optional, verified near-zone handoff. The owner may substitute a
    // *CPU-parity-proved* private village result for an ordinary promotion.
    // All outcomes use the exact owned readback and the existing CPU
    // reservation; no renderer-only GPU snapshot becomes world authority.
    // Rejected results are canceled, never silently replaced with unverified
    // voxels from the original source in the same transaction.
    enum class CertifiedResult : uint8_t {NotApplicable, Submitted, Rejected};
    using CertifiedCommit = std::function<CertifiedResult(const ClaimedGpuChunk&,
        Stream::PromotionToken,const Stream::ResidentReadback&,PromotionCommitInbox::Handle&)>;
    using CertifiedCompletion=std::function<void(const ClaimedGpuChunk&,bool)>;
    static constexpr size_t probeBudget=64, reservationBudget=8;
    struct Result {
        bool accepted=false,recorded=false,committed=false,blocked=false;
        size_t canceled=0;
        std::array<std::optional<ClaimedGpuChunk>,Stream::kFrameSlots> released{};
    };
    OwnedChunkPromotionScheduler(Chunk_Manager& manager,Stream& stream):manager_(manager),stream_(stream){}
    OwnedChunkPromotionScheduler(const OwnedChunkPromotionScheduler&)=delete;
    OwnedChunkPromotionScheduler& operator=(const OwnedChunkPromotionScheduler&)=delete;
    // GPU idle, no future polling; the stream teardown retires any readbacks.
    void cancelIdle(){
        pending_.reset();
        for(auto& a:attempts_)if(a){
            // The world owner has paused updates before the idle detach barrier.
            if(a->phase==Attempt::AwaitCommit){
                a->commit.cancel();
                // Idle detach removes the entire stream, not an individual
                // visible source. Accepted voxels already belong to CPU.
                const auto status=a->commit.status();
                if(status==PromotionCommitInbox::Status::Committed ||
                   status==PromotionCommitInbox::Status::Accepted){
                    stream_.finishOwnedPromotion(a->token);a.reset();continue;
                }
            }
            manager_.defer_gpu_chunk_promotion_cancel(a->token.cpuTicket);stream_.cancelOwnedPromotion(a->token);a.reset();
        }
    }
    size_t activeCount() const noexcept {
        return std::count_if(attempts_.begin(),attempts_.end(),[](const auto& a){return a.has_value();});
    }
    // Same near CPU+guard region as the generation policy. The outer window
    // also matters: a teleport out of the window must cancel, not promote.
    static bool wanted(const Gpu_World_Streaming::Window& w,int32_t dimension,ChunkKey k) noexcept {
        if(k.dimension!=dimension || w.render_radius<Config::render_distance_min ||
           w.render_radius>Config::render_distance_max || w.cpu_radius<Config::render_distance_min ||
           w.vertical_half<0 || w.vertical_half>Config::world_height_chunks ||
           k.y<Config::world_min_chunk_y || k.y>Config::world_max_chunk_y)return false;
        const auto dx=distance(k.x,w.x),dz=distance(k.z,w.z),dy=distance(k.y,w.y);
        if(dx>w.render_radius || dz>w.render_radius || dy>w.vertical_half ||
           std::max(dx,dz)>int64_t(w.cpu_radius)+1)return false;
        return Chunk_Stream_Window::wanted(w.render_radius,w.vertical_half,int(dx),int(dy),int(dz));
    }
    // Strict default: both recordedCurrent gates must be true before capture.
    // CPU reconstruction always rebuilds light, since GPU lighting may change
    // while the asynchronous commit waits. allowCpuRelight skips those gates.
    template<class BlockScheduler,class SkyScheduler>
    Result pump(VkCommandBuffer cmd,uint32_t slot,const StreamBatch& batch,
                const Gpu_World_Streaming::Window& window,int32_t dimension,
                std::span<const ClaimedGpuChunk> candidates,const BlockScheduler& block,
                const SkyScheduler& sky,bool admit=true,bool allowCpuRelight=false,
                const CertifiedCommit& certified={},const CertifiedCompletion& completion={}){
        Result out;
        if(slot>=attempts_.size() || !stream_.currentStreamFrame(cmd,slot,batch) ||
           batch.streamRecordSerial==lastSerial_)return out;
        lastSerial_=batch.streamRecordSerial;out.accepted=true;
        const auto exact=[&](ChunkKey key){return block.recordedCurrent(stream_,batch,key) && sky.recordedCurrent(stream_,batch,key);};
        const auto ready=[&](const ClaimedGpuChunk& c){
            const auto key=c.owner().key;
            return wanted(window,dimension,key) && claimedChunkCurrent(manager_,c) &&
                (allowCpuRelight || exact(key));
        };
        for(size_t i=0;i<attempts_.size();++i){
            auto& a=attempts_[i];if(!a)continue;
            if(a->phase==Attempt::AwaitCommit){
                using S=PromotionCommitInbox::Status;
                if(!ready(a->chunk))a->commit.cancel();
                const auto status=a->commit.status();
                if(status==S::Pending || status==S::Applying || status==S::Accepted){out.blocked=true;continue;}
                if(status==S::Committed){
                    // The CPU owner has already published. Never roll this
                    // transaction back, even if the camera moved meanwhile.
                    const auto replacement=wanted(window,dimension,a->chunk.owner().key)?a->commit.cpu_instance():0;
                    if(!stream_.finishOwnedPromotion(a->token,replacement)){out.blocked=true;continue;}
                    if(a->certified && completion)completion(a->chunk,true);
                    if(worldgenParityAuditEnabled()){const auto k=a->chunk.owner().key;LOG_INFO("Worldgen GPU->CPU committed chunk="+std::to_string(k.x)+","+std::to_string(k.y)+","+std::to_string(k.z));}
                    // The stream retains the visual slot. The runtime registry
                    // acknowledges release without pinning a readback lane.
                    if(replacement)a.reset();else a->phase=Attempt::Retiring;
                    out.committed=true;retryOffset_=0;continue;
                }
                if(a->certified && completion)completion(a->chunk,false);
                // The readback was already consumed; no fence remains to drain.
                a->phase=Attempt::CancelOnly;++retryOffset_;
                if(cancel(*a,out))a.reset();
                continue;
            }
            if(a->phase==Attempt::Retiring){
                if(!wanted(window,dimension,a->chunk.owner().key))stream_.abandonPromotionReplacement(a->chunk.owner());
                if(!stream_.ownershipState(a->chunk.owner())){
                    if(releaseRetiredGpuChunk(manager_,stream_,a->chunk)){out.released[i]=a->chunk;a.reset();}
                    else out.blocked=true;
                }
                continue;
            }
            if(a->phase==Attempt::CancelOnly){
                if(cancel(*a,out))a.reset();
                continue;
            }
            if(a->phase==Attempt::Reading && !ready(a->chunk)){
                if(!cancel(*a,out))continue;
            }
            if(i!=slot)continue; // only this slot's fence has been acknowledged
            auto snapshot=stream_.takeOwnedReadback(slot,a->token);
            if(!snapshot){out.blocked=true;continue;}
            if(a->phase==Attempt::Draining){a.reset();continue;}
            CertifiedResult village=CertifiedResult::NotApplicable;
            if(ready(a->chunk) && stream_.residentReadbackQuiescent(*snapshot) && certified)
                village=certified(a->chunk,a->token,*snapshot,a->commit);
            if(village==CertifiedResult::NotApplicable && ready(a->chunk) && stream_.residentReadbackQuiescent(*snapshot))
                a->commit=submitOwnedChunkPromotion(manager_,stream_,a->chunk,a->token,*snapshot);
            if(a->commit){
                a->certified=village==CertifiedResult::Submitted;
                a->phase=Attempt::AwaitCommit;out.blocked=true;continue;
            }
            // Failed CPU pool/storage/identity validation: return authority to
            // GPU, recapture on a later pass, never replay a stale snapshot.
            a->phase=Attempt::CancelOnly;++retryOffset_;
            if(cancel(*a,out))a.reset();
        }
        // The owner may take several frames to grant a reservation. Never
        // block Vulkan or carry an obsolete candidate across a camera move.
        if(pending_){
            auto& p=*pending_;
            const auto status=p.grant.status();
            if(!admit || !ready(p.chunk) || stream_.ownershipState(p.chunk.owner())!=State::Resident ||
               status==Inbox::Status::Rejected || status==Inbox::Status::Abandoned){
                pending_.reset();++retryOffset_;return out;
            }
            if(status!=Inbox::Status::Granted || attempts_[slot] || out.committed || out.canceled || out.blocked)return out;
            const auto c=p.chunk;
            const auto ticket=p.grant.take();pending_.reset();
            auto token=beginOwnedChunkPromotion(manager_,stream_,c,ticket);
            if(!token){++retryOffset_;return out;}
            attempts_[slot].emplace(Attempt{c,*token});
            if(stream_.recordOwnedReadback(cmd,slot,*token)){out.recorded=true;return out;}
            attempts_[slot]->phase=Attempt::CancelOnly;
            if(cancel(*attempts_[slot],out))attempts_[slot].reset();
            ++retryOffset_;return out;
        }
        // At most one submitted CPU handoff OR one new capture per invocation.
        // On failure/cancellation give the lighting and CPU queues a pass.
        if(!admit || attempts_[slot] || out.committed || out.canceled || out.blocked || candidates.empty())return out;
        struct Candidate {size_t index;int64_t horizontal,vertical;};
        std::array<Candidate,probeBudget> choices{};size_t count=0;
        const size_t probes=std::min(candidates.size(),probeBudget);
        cursor_%=candidates.size();
        for(size_t i=0;i<probes;++i){
            const size_t index=(cursor_+i)%candidates.size();const auto& c=candidates[index];
            if(c.owner().owner!=&stream_ || !ready(c) || stream_.ownershipState(c.owner())!=State::Resident)continue;
            if(std::any_of(attempts_.begin(),attempts_.end(),[&](const auto& a){return a && a->chunk.owner()==c.owner();}))continue;
            const auto k=c.owner().key;
            choices[count++]={index,std::max(distance(k.x,window.x),distance(k.z,window.z)),distance(k.y,window.y)};
        }
        cursor_=(cursor_+probes)%candidates.size();
        std::sort(choices.begin(),choices.begin()+count,[](const auto& a,const auto& b){
            if(a.horizontal!=b.horizontal)return a.horizontal<b.horizontal;
            if(a.vertical!=b.vertical)return a.vertical<b.vertical;
            return a.index<b.index;
        });
        if(!count)return out;
        // Rotate failed admissions/commits within the prioritized probe set,
        // so a permanently refused nearest coordinate cannot monopolize it.
        retryOffset_%=count;
        const size_t tries=std::min(count,reservationBudget);
        for(size_t i=0;i<tries;++i){
            const auto& c=candidates[choices[(retryOffset_+i)%count].index];
            auto grant=manager_.request_gpu_chunk_promotion(claimedPosition(c),
                static_cast<Dimension_Id>(c.owner().key.dimension),c.claim());
            if(!grant)continue;
            pending_.emplace(Pending{c,std::move(grant)});
            retryOffset_+=i;return out;
        }
        retryOffset_+=tries;return out;
    }
private:
    static constexpr int64_t distance(int32_t a,int32_t b) noexcept {
        const auto d=int64_t(a)-b;return d<0?-d:d;
    }
    bool cancel(Attempt& a,Result& out){
        if(!cancelOwnedChunkPromotion(manager_,stream_,a.chunk,a.token)){out.blocked=true;return false;}
        a.phase=Attempt::Draining;++out.canceled;return true;
    }
    Chunk_Manager& manager_;Stream& stream_;
    std::array<std::optional<Attempt>,Stream::kFrameSlots> attempts_{};
    std::optional<Pending> pending_;
    uint64_t lastSerial_=0;size_t cursor_=0,retryOffset_=0;
};
} // namespace OptiCraft::Vulkan
