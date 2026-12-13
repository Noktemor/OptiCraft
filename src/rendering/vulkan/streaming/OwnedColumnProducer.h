#pragma once
#include "rendering/vulkan/streaming/OwnedChunkPromotion.h"
#include "rendering/vulkan/worldgen/VulkanMaterialWorldgen.h"
#include "rendering/vulkan/rendering/SurfaceLod.h"
#include "world/generation/Gpu_Owned_Column_Batch.h"
#include "rendering/vulkan/streaming/OwnedRecoveryJob.h"
#include "rendering/vulkan/streaming/BoundedPersistenceWorker.h"
#include <optional>
#include <memory>
#include <algorithm>
#include <utility>
#include <cmath>

namespace OptiCraft::Vulkan {
// Dedicated owner-thread backend, one generator lifetime. No new Base can be
// submitted until all dependent Overlay fences have drained. Only provisional
// GPU lighting mode: caller must run both light schedulers and gate promotion.
// Poll at most once per budgeted step; caller retains published tokens and
// drives the streamer to recycle snapshot leases. No automatic registration.
class OwnedColumnProducer {
public:
    using Request=Chunk_Manager::Gpu_Generation_Request;
    enum class Poll {Idle,Pending,Backpressure,Published,Rejected,Failed,Finished};
    OwnedColumnProducer(Chunk_Manager& manager,VulkanChunkStreamGpu& stream,VulkanMaterialWorldgen& backend)
        :manager_(manager),claimView_(manager.gpu_claim_read_view()),world_(manager.world_generator_snapshot()),stream_(stream),backend_(backend){}
    OwnedColumnProducer(const OwnedColumnProducer&)=delete;
    OwnedColumnProducer& operator=(const OwnedColumnProducer&)=delete;
    ~OwnedColumnProducer(){cancelAndWait();if(phase_==Phase::Base || phase_==Phase::Overlay)backend_.abandon();}
    bool busy()const noexcept{return phase_!=Phase::Idle || restored_.has_value();}
    size_t pendingCount()const noexcept{return std::count(pending_.begin(),pending_.end(),true)+size_t(restored_.has_value());}

    // Busy: consumes nothing. Otherwise consumes responsibility for every
    // supplied pending claim, including on rejection. Requests must correspond
    // exactly to the batch levels in dispatch order (no foreign ownership).
    bool start(Gpu_Owned_Column_Batch&& batch,std::span<const Request> requests,uint64_t priority=0){
        if(busy())return false;
        const auto& lease=world_;
        const auto* world=lease.get();
        auto reject=[&]{for(const auto& r:requests)manager_.defer_gpu_chunk_claim_cancel(r.position,r.claim,r.generation);return false;};
        if(!backend_.enabled() || !batch.cpuPreparedRegion || !world || !world->owned_gpu_identity_current(batch.identity) ||
           requests.empty() || requests.size()>Gpu_Base_Region::levels_reserved || requests.size()!=batch.ys.size() ||
           requests.size()!=batch.overlays.size() || batch.region.data.size()!=Gpu_Base_Region::words(requests.size()))return reject();
        for(size_t i=0;i<requests.size();++i){
            const auto& r=requests[i];
            if(r.dimension!=world->get_dimension_id() || !r.claim || r.generation!=requests[0].generation ||
               r.position.x!=batch.x || r.position.y!=batch.ys[i] || r.position.z!=batch.z ||
               !claimView_->current(r.position.x,r.position.y,r.position.z,r.claim,r.generation) || batch.overlays[i].level!=i ||
               !batch.overlays[i].valid_certified_snapshot_input())return reject();
            for(size_t j=0;j<i;++j)if(requests[j].claim==r.claim || requests[j].position==r.position)return reject();
        }
        for(const auto& c:batch.columns)if(!std::isfinite(c.surface_height) || !(c.padding&Gpu_Base_Region::enabled))return reject();
        batch_.emplace(std::move(batch));count_=requests.size();priority_=priority;cursor_=0;
        for(size_t i=0;i<count_;++i){requests_[i]=requests[i];pending_[i]=true;}
        try {
            if(backend_.start_base_certificate_async(lease,batch_->x,batch_->z,batch_->columns,batch_->ys,batch_->region,batch_->cave.get(),batch_->cpuPreparedRegion)){
                phase_=Phase::Base;return true;
            }
        }catch(...){cancelAndWait();reset();backend_.abandon();throw;}
        cancel();reset();return false;
    }
    // Adapter for Stage86 Prepared results (or compatible owner-thread records).
    // No claims are transferred on busy; otherwise clears input on success or
    // failure. Copies the regional inputs once into the retained dispatch ABI.
    template<class Prepared>
    bool start_prepared(std::vector<Prepared>& entries,uint64_t priority=0){
        if(busy() || entries.empty())return false;
        auto reject=[&]{for(const auto& e:entries)manager_.defer_gpu_chunk_claim_cancel(e.request.position,e.request.claim,e.request.generation);entries.clear();return false;};
        if(entries.size()>Gpu_Base_Region::levels_reserved)return reject();
        try {
            std::vector<Gpu_Owned_Worldgen_Input> inputs;inputs.reserve(entries.size());
            std::array<Request,Gpu_Base_Region::levels_reserved> requests{};
            for(size_t i=0;i<entries.size();++i){if(!entries[i].input)return reject();inputs.push_back(std::move(*entries[i].input));requests[i]=entries[i].request;}
            auto batch=Gpu_Owned_Column_Batch::build(inputs);if(!batch)return reject();
            const bool result=start(std::move(*batch),std::span<const Request>(requests.data(),entries.size()),priority);
            entries.clear();return result;
        }catch(...){reject();throw;}
    }
    // Disk restore skips generation, readback and recovery write.
    bool start_restored(const Request& r,const GpuRecoveryWords& words){
        if(busy())return false;
        auto reject=[&]{manager_.defer_gpu_chunk_claim_cancel(r.position,r.claim,r.generation);return false;};
        try {
            if(!r.recovery_region || !r.recovery_region->recovery_snapshot_cached({r.position.x,r.position.y,r.position.z}) ||
               !claimView_->current(r.position.x,r.position.y,r.position.z,r.claim,r.generation))return reject();
            LiveChunkPacket packet;
            packet.position={static_cast<int32_t>(r.dimension),r.position.x,r.position.y,r.position.z};
            packet.chunkInstance=r.claim;packet.blocksVersion=1;packet.meshVersion=1;
            const auto w=manager_.gpu_world_window();
            const int64_t dx=int64_t(r.position.x)-w.x,dy=int64_t(r.position.y)-w.y,dz=int64_t(r.position.z)-w.z;
            packet.meshKinds=3u|((dx*dx+dy*dy+dz*dz)>=100?kSurfaceLodFlag:0u);
            packet.blockWords.assign(words.blocks.begin(),words.blocks.end());
            packet.metaWords.assign(words.metadata.begin(),words.metadata.end());
            if(std::all_of(packet.blockWords.begin(),packet.blockWords.end(),[&](auto v){return v==packet.blockWords.front();}))packet.blockWords.resize(1);
            if(std::all_of(packet.metaWords.begin(),packet.metaWords.end(),[&](auto v){return v==packet.metaWords.front();}))packet.metaWords.resize(1);
            packet.lightWords={0xf0f0f0f0u};packet.gpuBlockLightOwned=true;packet.lightOwnershipRevision=1;
            auto ticket=manager_.request_gpu_claim_publication(r.position,r.dimension,r.claim,r.generation);
            if(!ticket)return reject();
            restored_.emplace(Restored{r,std::move(ticket),std::move(packet)});
            return true;
        }catch(...){return reject();}
    }
    // Cancel only unpublished claims. Published tokens remain with caller.
    // Submitted work must still be polled; no new jobs during drain.
    void cancel(){cancelRestored();for(size_t i=0;i<count_;++i)release(i);}
    // Explicit detach/error barrier only. Keep the bound claim until the writer
    // has stopped touching the region; the normal frame cancellation never waits.
    void cancelAndWait(){
        cancel();
        if(batchWriting_)finishRecovery(recoveryWorker_.wait(0));
    }
    bool flushRecoveryWrite(){
        if(!batchWriting_)return true;
        return finishRecovery(recoveryWorker_.wait(0));
    }
    bool cancel(uint64_t claim){if(restored_ && restored_->request.claim==claim){cancelRestored();return true;}for(size_t i=0;i<count_;++i)if(pending_[i]&&requests_[i].claim==claim){release(i);return true;}return false;}
    Poll poll(std::optional<ClaimedGpuChunk>& output,std::array<uint32_t,32>* preview=nullptr,
              std::weak_ptr<OverlaySnapshot>* villageWitness=nullptr,bool allowNewWork=true){
        if(!busy())return Poll::Idle;
        if(output)return Poll::Backpressure;
        if(restored_){
            auto& job=*restored_;const auto& r=job.request;
            using S=OptiCraft::Gpu_Claim_Publication_Inbox::Status;
            if(!claimView_->current(r.position.x,r.position.y,r.position.z,r.claim,r.generation) ||
               !r.recovery_region->recovery_snapshot_cached({r.position.x,r.position.y,r.position.z})){
                cancelRestored();return Poll::Rejected;
            }
            if(job.ticket.status()==S::Pending)return Poll::Pending;
            if(job.ticket.status()!=S::Granted || !job.ticket.begin_submission()){
                cancelRestored();return Poll::Rejected;
            }
            try {
                auto owner=stream_.submitOwnedDiskSnapshot(std::move(job.packet));
                if(!owner){cancelRestored();return Poll::Rejected;}
                job.ticket.commit();
                output=ClaimedGpuChunk{&manager_,*owner,r.claim,true};
                if(preview)preview->fill(0);
                if(villageWitness)villageWitness->reset();
                restored_.reset();return Poll::Published;
            }catch(...){cancelRestored();throw;}
        }
        using Status=VulkanMaterialWorldgen::SnapshotPoll;
        try {
            if(phase_==Phase::Base){
                std::vector<Gpu_Certified_Base> certs;
                const auto status=backend_.poll_base_certificate(certs,batch_->fp32References);
                if(status==Status::Pending)return Poll::Pending;
                if(status!=Status::Ready)return fail();
                auto routed=Gpu_Owned_Column_Certificates::route(*batch_,certs);
                if(!routed){cancel();reset();return Poll::Rejected;}
                certificates_=std::move(*routed);phase_=Phase::Select;
            }
            if(phase_==Phase::Overlay){
                std::shared_ptr<OverlaySnapshot> snapshot;
                if(!recovery_)recovery_=std::make_shared<OwnedRecoveryJob>();
                const auto status=backend_.poll_overlay_snapshot(snapshot,&recovery_->words);
                if(status==Status::Pending)return Poll::Pending;
                const auto i=cursor_++;phase_=Phase::Select;
                if(status!=Status::Ready)return fail();
                if(!snapshot || !snapshot->ready){release(i);return Poll::Failed;}
                if(!current(i)){release(i);return Poll::Rejected;}
                const auto& req=requests_[i];
                snapshot->villageChunk={req.position.x,req.position.y,req.position.z};
                snapshot->villageWorldEpoch=Gpu_Village_Parity_Reference::world_token(
                    batch_->identity.seed,batch_->identity.epoch,uint32_t(req.dimension));
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
                backend_.audit_generated_chunk(*world_,req.position.x,req.position.y,req.position.z);
#endif
                LiveChunkPacket packet;
                packet.position={static_cast<int32_t>(req.dimension),req.position.x,req.position.y,req.position.z};
                packet.chunkInstance=req.claim;packet.blocksVersion=1;packet.meshVersion=1;packet.priority=priority_;
                // Renderer-only provisional daylight: newly published GPU geometry must
                // not appear pitch black while the asynchronous sky scheduler
                // waits for missing vertical/side neighbours. Exact skylight
                // replaces this byte grid; CPU/promoted lighting is unchanged.
                // Keep block emission at zero until its independent GPU pass.
                // Apply safe surface LOD to GPU-owned terrain beyond ten chunks:
                // opaque faces can merge while the fragment shader resolves
                // exact block IDs, metadata, atlas UVs and front-cell lighting.
                // Never request coarse geometry without a verified palette.
                const auto window=manager_.gpu_world_window();
                const int64_t dx=int64_t(req.position.x)-window.x;
                const int64_t dy=int64_t(req.position.y)-window.y;
                const int64_t dz=int64_t(req.position.z)-window.z;
                const bool distant=(dx*dx+dy*dy+dz*dz)>=100;
                packet.meshKinds=3u|(distant?kSurfaceLodFlag:0u);
                packet.lightWords={0xf0f0f0f0u};packet.gpuBlockLightOwned=true;packet.lightOwnershipRevision=1;
                packet.overlayReference={snapshot,snapshot->ticket};
                auto ticket=manager_.request_gpu_claim_publication(req.position,req.dimension,req.claim,req.generation);
                if(!ticket){release(i);return Poll::Rejected;}
                publication_.emplace(Publication{i,std::move(ticket),std::move(packet),std::move(snapshot),std::move(recovery_)});
                phase_=Phase::Publish;
                return Poll::Pending; // no waiting on the world owner
            }
            if(batchWriting_){
                const auto written=recoveryWorker_.poll(0);
                if(written==RecoveryWorker::State::Queued || written==RecoveryWorker::State::Running)return Poll::Pending;
                const bool cancelled=std::any_of(staged_.begin(),staged_.end(),[](const auto& p){return p && p->cancelled;});
                if(!finishRecovery(written))return Poll::Failed;
                if(cancelled)return Poll::Rejected;
            }
            // Drain durable publications before starting any additional GPU work.
            if(phase_==Phase::Select){
                for(auto& staged:staged_)if(staged && staged->durable){
                    publication_.emplace(std::move(*staged));staged.reset();phase_=Phase::Publish;break;
                }
            }
            if(phase_==Phase::Publish){
                const auto i=publication_->index;
                const auto& req=requests_[i];
                using Status=OptiCraft::Gpu_Claim_Publication_Inbox::Status;
                auto& pub=*publication_;
                if(pub.cancelled || !current(i)){release(i);return Poll::Rejected;}
                const auto status=publication_->ticket.status();
                if(status==Status::Pending)return Poll::Pending;
                if(status!=Status::Granted){release(i);return Poll::Rejected;}
                if(!pub.durable){
                    if(!pub.regionRequest){
                        pub.regionRequest=manager_.request_gpu_chunk_persistence_region(req.position,req.dimension,req.claim);
                        if(!pub.regionRequest)return Poll::Backpressure;
                        return Poll::Pending;
                    }
                    using RegionStatus=Chunk_Manager::Gpu_Persistence_Region_Request::Status;
                    if(pub.regionRequest.status()==RegionStatus::Pending)return Poll::Pending;
                    auto region=pub.regionRequest.region();
                    if(!region){release(i);return Poll::Failed;}
                    pub.recovery->region=std::move(region);
                    pub.recovery->key={req.position.x,req.position.y,req.position.z};
                    // Retain the grant and snapshot while gathering one more level.
                    for(auto& staged:staged_)if(!staged){
                        staged.emplace(std::move(pub));publication_.reset();phase_=Phase::Select;
                        return Poll::Pending;
                    }
                    return Poll::Backpressure;
                }
                if(!publication_->ticket.begin_submission()){release(i);return Poll::Rejected;}
                // The world owner has reserved CPU exclusion. Only this
                // graphics owner can abandon/commit the grant. The world
                // lifecycle barrier prevents generation changes in this call.
                auto owner=stream_.submitOwnedGpuSnapshot(std::move(publication_->packet));
                if(!owner){release(i);return Poll::Rejected;}
                // Only this move-only ticket can transition Submitting.
                publication_->ticket.commit();
                pending_[i]=false;
                output=ClaimedGpuChunk{&manager_,*owner,req.claim,pub.durable};
                if(preview){
                    preview->fill(0);
                    const double top=double(req.position.y)*32.0+32.0;
                    for(size_t j=0;j<batch_->columns.size();++j)
                        if(batch_->columns[j].surface_height<top)(*preview)[j/32]|=1u<<(j%32);
                }
                if(villageWitness)*villageWitness=publication_->snapshot;
                publication_.reset();phase_=Phase::Select;
                // Logging cannot lose an already admitted ownership token.
                try {if(worldgenParityAuditEnabled())LOG_INFO("Worldgen GPU publication chunk="+std::to_string(req.position.x)+","+std::to_string(req.position.y)+","+std::to_string(req.position.z));}catch(...){}
                return Poll::Published;
            }
            // A completed overlay may be published while paused, but do not
            // start the next level until the frame scheduler grants a slice.
            const auto stagedCount=std::count_if(staged_.begin(),staged_.end(),[](const auto& p){return p.has_value();});
            if(stagedCount && (stagedCount==OwnedRecoveryBatch::capacity || cursor_==count_ ||
                              !allowNewWork || !backend_.overlaySnapshotAvailable()))return submitRecovery();
            if(pendingCount()==0){reset();return Poll::Finished;}
            if(cursor_<count_ && !allowNewWork)return Poll::Pending;
            while(cursor_<count_){
                const auto i=cursor_;
                if(!current(i) || !certificates_.levels[i]){release(i);++cursor_;continue;}
                if(!backend_.enabled())return fail();
                if(!backend_.overlaySnapshotAvailable())return stagedCount?submitRecovery():Poll::Backpressure;
                if(backend_.start_overlay_certified(batch_->overlays[i],*certificates_.levels[i])){
                    phase_=Phase::Overlay;return Poll::Pending;
                }
                release(i);++cursor_;return Poll::Rejected;
            }
            if(stagedCount)return submitRecovery();
            reset();return Poll::Finished;
        }catch(...){cancelAndWait();reset();backend_.abandon();throw;}
    }
private:
    struct Restored {
        Request request;
        OptiCraft::Gpu_Claim_Publication_Inbox::Ticket ticket;
        LiveChunkPacket packet;
    };
    std::optional<Restored> restored_;
    void cancelRestored(){
        if(!restored_)return;
        const auto r=restored_->request;
        restored_.reset();
        manager_.defer_gpu_chunk_claim_cancel(r.position,r.claim,r.generation);
    }
    enum class Phase{Idle,Base,Select,Overlay,Publish};
    using RecoveryWorker=BoundedPersistenceWorker<OwnedRecoveryBatch,1>;
    struct Publication {
        size_t index;
        OptiCraft::Gpu_Claim_Publication_Inbox::Ticket ticket;
        LiveChunkPacket packet;
        std::shared_ptr<OverlaySnapshot> snapshot;
        std::shared_ptr<OwnedRecoveryJob> recovery;
        Chunk_Manager::Gpu_Persistence_Region_Request::Handle regionRequest{};
        bool durable=false,cancelled=false;
    };
    bool current(size_t i)const{
        const auto& r=requests_[i];
        return pending_[i] && world_ && world_->owned_gpu_identity_current(batch_->identity) &&
            claimView_->current(r.position.x,r.position.y,r.position.z,r.claim,r.generation);
    }
    Poll submitRecovery(){
        auto job=std::make_shared<OwnedRecoveryBatch>();
        for(auto& staged:staged_)if(staged){
            if(!current(staged->index) || staged->ticket.status()!=OptiCraft::Gpu_Claim_Publication_Inbox::Status::Granted){
                release(staged->index);continue;
            }
            job->jobs[job->count++]=staged->recovery;
        }
        if(!job->count)return Poll::Rejected;
        if(!recoveryWorker_.submit(0,std::move(job)))return Poll::Backpressure;
        batchWriting_=true;return Poll::Pending;
    }
    bool finishRecovery(RecoveryWorker::State written){
        batchWriting_=false;
        const bool ok=written==RecoveryWorker::State::Success;
        for(auto& staged:staged_)if(staged){
            if(!ok || staged->cancelled){release(staged->index);continue;}
            staged->durable=true;staged->recovery.reset();
        }
        return ok;
    }
    void release(size_t i){
        if(publication_ && publication_->index==i){
            publication_.reset(); // abandon unsubmitted grant; owner rolls back
            phase_=Phase::Select;
        }
        for(auto& staged:staged_)if(staged && staged->index==i){
            // A submitted batch holds every claim until the common commit settles.
            if(batchWriting_){staged->cancelled=true;return;}
            staged.reset();break;
        }
        if(pending_[i]){const auto& r=requests_[i];manager_.defer_gpu_chunk_claim_cancel(r.position,r.claim,r.generation);pending_[i]=false;}
    }
    void reset(){publication_.reset();for(auto& staged:staged_)staged.reset();recovery_.reset();batch_.reset();certificates_={};count_=cursor_=0;phase_=Phase::Idle;}
    Poll fail(){cancelAndWait();reset();backend_.abandon();return Poll::Failed;}
    Chunk_Manager& manager_;
    std::shared_ptr<const OptiCraft::Gpu_Claim_Read_View> claimView_;
    const std::shared_ptr<const World_Generator> world_;
    VulkanChunkStreamGpu& stream_;VulkanMaterialWorldgen& backend_;
    std::optional<Gpu_Owned_Column_Batch> batch_;
    std::optional<Publication> publication_;
    std::shared_ptr<OwnedRecoveryJob> recovery_;
    std::array<std::optional<Publication>,OwnedRecoveryBatch::capacity> staged_{};
    bool batchWriting_=false;
    RecoveryWorker recoveryWorker_{&OwnedRecoveryBatch::write};
    std::array<Request,Gpu_Base_Region::levels_reserved> requests_{};
    std::array<bool,Gpu_Base_Region::levels_reserved> pending_{};
    Gpu_Owned_Column_Certificates certificates_{};
    size_t count_=0,cursor_=0;uint64_t priority_=0;Phase phase_=Phase::Idle;
};
} // namespace OptiCraft::Vulkan
