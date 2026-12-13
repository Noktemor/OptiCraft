#pragma once
#include "rendering/vulkan/streaming/OwnedColumnProducer.h"
#include "rendering/vulkan/streaming/GpuOwnedAdmissionBridge.h"
#include "rendering/vulkan/streaming/OwnedChunkPersistence.h"
#include "rendering/vulkan/streaming/OwnedChunkPromotionScheduler.h"
#include "rendering/vulkan/lighting/ResidentSkylightScheduler.h"
#include "world/generation/OwnedWorldgenPreparationQueue.h"
#include <algorithm>
#include "rendering/vulkan/streaming/WorldResidencyBudget.h"
#include "rendering/vulkan/streaming/GpuOwnedReservePolicy.h"
#include "rendering/vulkan/streaming/AdaptiveWorldWorkBudget.h"
#include "rendering/vulkan/core/DeviceMemoryUsage.h"
#include "rendering/vulkan/lighting/PreviewLightInvalidation.h"
#include "world/generation/Gpu_Village_Streaming_Queue.h"
#include "world/generation/Gpu_Village_Preview_Target.h"
#include "world/generation/Gpu_Village_Change_Propagation.h"
#include "world/generation/Gpu_Village_Change_Plan.h"
#include "world/generation/Gpu_Village_Publication_Transaction.h"
#include "world/generation/Gpu_Village_Source_Validity.h"
#include "utils/logging/Logger.h"
#include <chrono>
#include <cstdlib>
#include <string_view>
#include <future>
#include <memory>
#include <optional>
#include <stdexcept>

namespace OptiCraft::Vulkan {
// One owner-thread coordinator per world. Bounded experimental admission;
// workers and GPU resources are quiesced before the manager is destroyed.
class OwnedWorldRuntime {
    struct Entry { ClaimedGpuChunk chunk; std::array<uint32_t,32> top;
        std::weak_ptr<OverlaySnapshot> villageWitness;
        bool previewed=false,blockPreviewed=false; unsigned queuedFrames=0; };
public:
    // Reserve a bounded fraction of the shared table; no slot migration.
    static constexpr uint32_t reservedCapacity(uint32_t total) noexcept {
        // Compatibility estimate for callers without ordinary-radius settings.
        return total>=64?std::clamp(total/4u,32u,1024u):0u;
    }
    static constexpr uint32_t reservedCapacity(uint32_t total,int cpuRadius) noexcept {
        return GpuOwnedReservePolicy::choose(total,cpuRadius);
    }
    static constexpr uint64_t denseBytesPerChunk=131072;
    static WorldResidencyBudget::Limits limits(uint32_t reserve,uint64_t bytes) noexcept {
        return {reserve, reserve, std::min(8u,reserve/4u),bytes};
    }
    OwnedWorldRuntime(Chunk_Manager& manager,VulkanChunkStreamGpu& stream,VulkanFrameRuntime& runtime,
                      uint32_t reserve=32,uint64_t voxelBudget=256ull<<20)
      :manager_(manager),stream_(stream),runtime_(runtime),world_(requireWorld(manager.world_generator_snapshot())),dimension_(int32_t(world_->get_dimension_id())),
       hasSky_(world_->get_dimension().has_sky_light),backend_(runtime),
       prep_(std::make_shared<OwnedWorldgenPreparationQueue>(manager,world_,true)),producer_(manager,stream,backend_),promotion_(manager,stream),
       persistence_(std::make_unique<OwnedChunkPersistence>(manager,stream)),
       capacity_(reserve),cpuRadiusAtAttach_(manager.gpu_generation_cpu_radius()),
       residency_(limits(reserve,voxelBudget)) {
        entries_.reserve(capacity_); candidates_.reserve(capacity_);outside_.reserve(capacity_);previewSeeds_.reserve(capacity_);
        admission_ = AdmissionBridge::bind(prep_);
        // GPU memory/residency admission is computed by the Vulkan owner. The
        // Chunk_Manager callback cannot touch stream_, runtime_, entries_, or
        // a dangling OwnedWorldRuntime pointer even during detach.
        refreshAdmissionBudget();
        producerSession_=manager_.request_gpu_generation_producer(AdmissionBridge::callback(admission_));
        if(!producerSession_) throw std::runtime_error("GPU producer inbox unavailable");
    }
    ~OwnedWorldRuntime(){ if(!closed_)closeIdle(); }
    size_t preparationCount()const {
        const auto s=prep_->stats();return s.queued+s.running+s.ready+s.failed+s.draining;
    }
    size_t generationPending()const {return preparationCount()+producer_.pendingCount();}
    uint32_t capacity()const noexcept{return capacity_;}
    uint32_t requiredReservation()const noexcept {
        if(!accepting_)return uint32_t(entries_.size());
        return uint32_t(std::min<uint64_t>(capacity_,Gpu_World_Streaming::requestedGpuSlots(manager_.gpu_world_window())));
    }
    int cpuRadiusAtAttach()const noexcept{return cpuRadiusAtAttach_;}
    bool pressure()const noexcept{return pressure_;}
    bool needsTransfers()const {
        const auto w=manager_.gpu_world_window();
        return std::any_of(entries_.begin(),entries_.end(),[&](const Entry& e){
            const auto k=e.chunk.owner().key;
            return !accepting_ || !Gpu_World_Streaming::candidate(w,k.x,k.y,k.z);
        });
    }
    void setFrameGpuMs(double ms) noexcept {backend_.setFrameGpuMs(ms);}
    void pumpPreparation(bool allowStart=true){
        refreshAdmissionBudget(allowStart);
        // The producer always polls in-flight fences, even when frame pressure
        // suspends NEW Base/Overlay dispatches. Nothing is discarded on pause.
        backend_.setBaseWorkGrant(allowStart);
        prep_->prune_stale();
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
        // Stage 193: a parity-certified preview is real GPU memory, not just
        // a boolean certificate. Keep its private buffer alive while the
        // matching source owns the exact claim. A promoted/evicted or replaced
        // source immediately invalidates the intent and releases the preview.
        // A private parity result has a short lease, not permanent VRAM
        // residency. World replacement, changed seed/dimension, a different
        // target buffer, or a long-idle candidate all discard its receipts.
        const auto* liveWorld=world_.get();
        const bool certifiedWorldCurrent=liveWorld && liveWorld==villageCertifiedWorld_ &&
            liveWorld->get_seed()==villageCertifiedSeed_ &&
            liveWorld->get_dimension_id()==Dimension_Id(dimension_);
        const bool certifiedLeaseCurrent=villageCertifiedSource_ &&
            villageCertifiedSource_->ready && !villageCertifiedSource_->villagePreviewOnly &&
            villageCertifiedSource_->ticket==villagePublication_.identity().sourceTicket &&
            villageCertifiedSource_->device==runtime_.device() &&
            villageCertifiedSource_->villageChunk==villagePublication_.identity().chunk &&
            villageCertifiedSource_->villageWorldEpoch==villagePublication_.identity().worldEpoch &&
            villageCertifiedPreview_ &&
            villageCertifiedPreview_->ready && villageCertifiedPreview_->villagePreviewOnly &&
            villageCertifiedPreview_->ticket==villagePublication_.identity().targetTicket &&
            villageCertifiedPreview_->device==runtime_.device() &&
            villageCertifiedPreview_->villageChunk==villagePublication_.identity().chunk &&
            villageCertifiedPreview_->villageWorldEpoch==villagePublication_.identity().worldEpoch &&
            villageCertifiedPreview_->buffer.size()==OverlaySnapshot::blockBytes+OverlaySnapshot::metaBytes &&
            villageCertifiedPreview_->villageReadbackProof &&
            villageCertifiedPreview_->villageReadbackProof->validFor(
                villagePublication_.identity().chunk,
                villagePublication_.identity().sourceTicket,
                villagePublication_.identity().targetTicket,
                villagePublication_.identity().worldEpoch);
        if(villageCertifiedOwner_ && (!claimedChunkCurrent(manager_,*villageCertifiedOwner_) ||
            ([&]{ const auto state=stream_.ownershipState(villageCertifiedOwner_->owner());
                return !state || (*state!=VulkanChunkStreamGpu::OwnershipState::Resident &&
                                  *state!=VulkanChunkStreamGpu::OwnershipState::Promoting); }()) ||
            !certifiedWorldCurrent || !certifiedLeaseCurrent ||
            (previewSerial_<villageCertifiedSerial_ ||
             previewSerial_-villageCertifiedSerial_>maxVillageCertifiedAgeFrames) ||
            !villagePublication_.current(villagePublication_.identity(),true))){
            villageRevokedOwner_=villageCertifiedOwner_;
            villagePublication_.abort();
            villageCertifiedPreview_.reset();villageCertifiedSource_.reset();villageCertifiedOwner_.reset();
            villageCertifiedWorld_=nullptr;
        }
        // The village probe shares the *same* Vulkan command buffer/fence as
        // owned world generation. Always retire its exact fence first: normal
        // base/overlay submission must never race an outstanding reader lease.
        // A preview is a completely independent private buffer. It never
        // publishes blocks to gameplay. Complete its own exact fence first.
        if(backend_.village_overlay_preview_busy()){
            std::shared_ptr<OverlaySnapshot> identical;
            VulkanVillageOverlayRuntime::Certificate cert{};
            const auto status=backend_.poll_village_overlay_preview(identical,cert);
            if(status!=VulkanMaterialWorldgen::SnapshotPoll::Pending){
                ++villagePreviewChecked_;
                // Fence certification alone cannot prove the *owner* is still
                // current: promotion/retirement may have happened during the
                // asynchronous CPU reference and GPU comparison.
                const bool currentOwner=villagePreviewOwner_ &&
                    claimedChunkCurrent(manager_,*villagePreviewOwner_) &&
                    stream_.ownershipState(villagePreviewOwner_->owner())==
                        VulkanChunkStreamGpu::OwnershipState::Resident;
                // Build a bounded dependency plan before declaring parity
                // usable. The plan is diagnostic until CPU/GPU authority,
                // light, neighbour meshes and saves can commit atomically.
                std::optional<Gpu_Village_Change_Plan::Plan> changePlan;
                if(status==VulkanMaterialWorldgen::SnapshotPoll::Ready && cert.valid && currentOwner){
                    const Gpu_Village_Change_Propagation::Footprint footprint{
                        cert.changed_words,cert.block_words,cert.metadata_words,
                        cert.changed_block_ids,cert.changed_meta_bytes,
                        cert.dirty_faces,cert.light_halo_faces,cert.changed_y_layers};
                    changePlan=Gpu_Village_Change_Plan::make(
                        {villagePreviewX_,villagePreviewY_,villagePreviewZ_},footprint,
                        Config::world_min_chunk_y,Config::world_max_chunk_y);
                }
                // The GPU preview has a NEW ticket, distinct from the
                // original claimed source. Validate the original receipt
                // captured BEFORE the asynchronous Vulkan submission; never
                // mistake the preview ticket for the source ticket.
                const bool originCurrent=villagePreviewOrigin_ && villagePreviewOwner_ &&
                    villagePreviewOrigin_->chunk==
                        Gpu_Village_Parity_Reference::ChunkKey{villagePreviewX_,villagePreviewY_,villagePreviewZ_} &&
                    villagePreviewOrigin_->claim==villagePreviewOwner_->claim() &&
                    villagePreviewOrigin_->overlayEpoch==cert.epoch &&
                    villagePreviewOrigin_->sourceValid();
                const bool match=!villageProbeStale_ && status==VulkanMaterialWorldgen::SnapshotPoll::Ready &&
                   identical && identical->ready && identical->villagePreviewOnly &&
                   identical->villageReadbackProof &&
                   villagePreviewOrigin_ && identical->villageReadbackProof->validFor(
                       villagePreviewOrigin_->chunk,villagePreviewOrigin_->sourceTicket,
                       identical->ticket,villagePreviewOrigin_->worldEpoch) &&
                   cert.valid && cert.matches_cpu && cert.has_cpu_reference &&
                   currentOwner && originCurrent &&
                   world_.get()==villageOracleWorld_ &&
                   villageOracleWorld_ && villageOracleWorld_->get_seed()==villageOracleSeed_ &&
                   villageOracleWorld_->get_dimension_id()==Dimension_Id(dimension_) &&
                   changePlan.has_value();
                villageRevokedOwner_=villageCertifiedOwner_;
                villagePublication_.reset();
                villageCertifiedPreview_.reset();villageCertifiedSource_.reset();villageCertifiedOwner_.reset();
                villageCertifiedWorld_=nullptr;
                if(match && cert.changed_words){
                    const Gpu_Village_Change_Propagation::Footprint footprint{
                        cert.changed_words,cert.block_words,cert.metadata_words,
                        cert.changed_block_ids,cert.changed_meta_bytes,
                        cert.dirty_faces,cert.light_halo_faces,cert.changed_y_layers};
                    // This is only a staged candidate. No lighting/neighbor/
                    // persistence receipts are issued by preview code.
                    auto candidate=*villagePreviewOrigin_;
                    candidate.targetTicket=identical->ticket;
                    if(identical->device==runtime_.device() &&
                       identical->villageChunk==candidate.chunk &&
                       identical->villageWorldEpoch==candidate.worldEpoch &&
                       villagePublication_.stage(candidate,footprint,true,true,true,
                           Config::world_min_chunk_y,Config::world_max_chunk_y)){
                        // Do NOT clear villagePreviewOnly or hand the private
                        // buffer to a stream. The entire authority/light/save
                        // transaction must succeed before such an operation.
                        villageCertifiedPreview_=identical;
                        villageCertifiedSource_=villagePreviewSource_;
                        villageCertifiedOwner_=*villagePreviewOwner_;
                        villageRevokedOwner_.reset();
                        villageCertifiedWorld_=villageOracleWorld_;
                        villageCertifiedSeed_=villageOracleSeed_;
                        villagePromotionFailures_=0;
                        villageCertifiedSerial_=previewSerial_;
                        ++villagePreviewMatching_;
                    }
                }
                if(match && !cert.changed_words)++villagePreviewNoops_;
                const auto blocker=villagePublication_.state()==
                    Gpu_Village_Publication_Transaction::State::AwaitingDependencies
                    ?villagePublication_.blocker()
                    :Gpu_Village_Change_Propagation::PublishBlocker::UncertifiedParity;
                // Report only the first few samples; never log from the frame hot path repeatedly.
                if(villagePreviewChecked_<=3){
                    LOG_INFO("Vulkan village non-authoritative parity: "+
                        std::string(match?(cert.changed_words?"CPU-parity-match":"CPU-parity-noop"):
                                          "CPU-parity-rejected")+
                        ", modified words="+std::to_string(cert.changed_words)+
                        ", CPU mismatched words="+std::to_string(cert.mismatch_words)+
                        ", dirty faces="+std::to_string(cert.dirty_faces)+
                        ", halo="+std::to_string(cert.light_halo_faces)+
                        ", changed IDs="+std::to_string(cert.changed_block_ids)+
                        ", remesh targets="+std::to_string(changePlan?changePlan->remesh_count:0)+
                        ", relight targets="+std::to_string(changePlan?changePlan->blocklight_count:0)+
                        ", skylight rescan="+std::to_string(changePlan&&changePlan->rescan_skylight_below)+
                        ", publish blocker="+std::to_string(int(blocker))+
                        ", checked="+std::to_string(villagePreviewChecked_));
                }
                villagePreviewWitness_.reset();
                villagePreviewSource_.reset();
                villagePreviewOwner_.reset();
                villagePreviewOrigin_.reset();
            }
            return;
        }
        if(backend_.village_batch_busy()){
            VulkanVillageExecutionRuntime::Certificate result{};
            const auto status=backend_.poll_village_batch(result);
            if(status!=VulkanMaterialWorldgen::SnapshotPoll::Pending){
                const bool verified=!villageProbeStale_ && status==VulkanMaterialWorldgen::SnapshotPoll::Ready&&result.valid;
                villageProbe_.completed(verified,result.accepted_villages);
                // Keep the independent CPU oracle in flight if it was started
                // before GPU submission; a positive GPU command certificate
                // alone is NOT a parity proof.
                villageAwaitingOracle_=verified && result.accepted_villages &&
                    villagePreviewWitness_ && villageCpuOracle_.valid() &&
                    villageOracleTicket_==villagePreviewWitness_->ticket;
                if(!villageAwaitingOracle_){
                    villagePreviewWitness_.reset();villagePreviewOwner_.reset();
                }
            }
            return;
        }
        if(villageAwaitingOracle_){
            if(villageProbeStale_){
                villageAwaitingOracle_=false;
                villagePreviewWitness_.reset();villagePreviewOwner_.reset();
                villagePreviewOrigin_.reset();
                return;
            }
            // Never delay pending chunk work for diagnostic parity. The CPU
            // oracle runs only once per probe, on a background worker.
            if(producer_.busy() || preparationCount()!=0 ||
               std::chrono::steady_clock::now()-villageOracleStarted_>std::chrono::milliseconds(250)){
                villageAwaitingOracle_=false;
                villagePreviewWitness_.reset();villagePreviewOwner_.reset();
            }else if(villageCpuOracle_.valid() &&
                    villageCpuOracle_.wait_for(std::chrono::seconds(0))==std::future_status::ready){
                const auto reference=villageCpuOracle_.get();
                villageAwaitingOracle_=false;
                if(reference && villagePreviewWitness_ && villagePreviewOwner_ &&
                   claimedChunkCurrent(manager_,*villagePreviewOwner_) &&
                   stream_.ownershipState(villagePreviewOwner_->owner())==
                       VulkanChunkStreamGpu::OwnershipState::Resident &&
                   world_.get()==villageOracleWorld_ &&
                   villageOracleWorld_->get_seed()==villageOracleSeed_ &&
                   villageOracleWorld_->get_dimension_id()==Dimension_Id(dimension_) &&
                   backend_.start_village_overlay_preview(villagePreviewWitness_,
                       villagePreviewX_,villagePreviewY_,villagePreviewZ_,&*reference)){
                    // Capture source provenance before releasing its strong
                    // witness. poll_village_overlay_preview returns a private
                    // TARGET with a different ticket, not the source itself.
                    villagePreviewOrigin_=Gpu_Village_Publication_Transaction::Identity{
                        {villagePreviewX_,villagePreviewY_,villagePreviewZ_},
                        villagePreviewOwner_->claim(),villagePreviewWitness_->ticket,
                        villagePreviewWitness_->villageWorldEpoch,
                        backend_.village_batch_output().epoch};
                    villagePreviewSource_=villagePreviewWitness_;
                    villagePreviewWitness_.reset();return;
                }
                villagePreviewWitness_.reset();villagePreviewSource_.reset();villagePreviewOwner_.reset();
            }else return; // do not block the owner thread while CPU runs
        }
#endif
        if(producer_.busy()){
            std::optional<ClaimedGpuChunk> result;std::array<uint32_t,32> top{};
            std::weak_ptr<OverlaySnapshot> witness;
            // Continue an already owned column under spare GPU headroom even
            // when the rotating allocator does not admit a *new* column.
            const auto status=producer_.poll(result,&top,&witness,
                accepting_ && (allowStart || backend_.continuationHasHeadroom()));
            if(result){
                if(!hasSky_)top.fill(0);
                entries_.push_back({*result,top,std::move(witness)});
                const auto key=result->owner().key;
                villageProbe_.note_column(key.x,key.z);
            }
            if(status==OwnedColumnProducer::Poll::Failed)stopAdmission();
        }else if(accepting_ && allowStart){
            std::vector<OwnedWorldgenPreparationQueue::Prepared> work;
            const auto poll=prep_->poll_column(work);
            if(poll==OwnedWorldgenPreparationQueue::Poll::Ready){
                const bool restored=work.size()==1 && bool(work.front().restored);
                const bool started=restored
                    ? producer_.start_restored(work.front().request,*work.front().restored)
                    : producer_.start_prepared(work);
                if(!started && !backend_.enabled())stopAdmission();
                if(started && !restored && (++preparedColumnLogCount_%32u)==1u){
                    const auto stats=prep_->stats();
                    const double average=stats.completedColumns
                        ?double(stats.preparationMicroseconds)/double(stats.completedColumns)/1000.0:0.0;
                    LOG_INFO("Vulkan worldgen preparation: columns="+std::to_string(stats.completedColumns)+
                        " levels="+std::to_string(stats.preparedLevels)+
                        " cumulative_cpu_ms/column="+std::to_string(average)+
                        " mode=hybrid");
                }
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
            }else if(preparationCount()==0 && backend_.enabled()){
                // Only use spare capacity, never delay actual chunk creation.
                // No authoritative blocks are modified by this probe.
                if(const auto* world=world_.get()){
                    villageProbe_.pump(true,true,true,uint32_t(backend_.village_tiles()),
                                       world->get_seed(),World_Generator::sea_level(),
                                       [&](Gpu_Village_Sites::Cell cell){
                        // No strong retention for every chunk: snapshot leases
                        // are upgraded opportunistically for one pending cell.
                        std::shared_ptr<OverlaySnapshot> witness;
                        std::optional<ClaimedGpuChunk> witnessOwner;
                        int32_t px=0,py=0,pz=0;
                        for(const auto& e:entries_){
                            const auto key=e.chunk.owner().key;
                            if(!claimedChunkCurrent(manager_,e.chunk) ||
                               !Gpu_Village_Preview_Target::matches(key.x,key.z,cell.cell_x,cell.cell_z))
                                continue;
                            auto candidate=e.villageWitness.lock();
                            if(candidate && candidate->device==runtime_.device() &&
                               Gpu_Village_Preview_Target::witness_eligible(
                                   {key.x,key.y,key.z},candidate->villageChunk,
                                   candidate->ready,candidate->ticket,candidate->villageWorldEpoch,
                                   stream_.ownershipState(e.chunk.owner())==
                                       VulkanChunkStreamGpu::OwnershipState::Resident)){
                                witness=std::move(candidate);
                                witnessOwner=e.chunk;
                                px=key.x;py=key.y;pz=key.z;break;
                            }
                        }
                        // Stage188: there is no point running a GPU village
                        // batch when its result has no resident, provenance-
                        // validated source to compare against. Previously this
                        // consumed shared Worldgen time for a discarded result.
                        if(!witness || !witnessOwner)
                            return Gpu_Village_Streaming_Queue::SubmitResult::MissingWitness;
                        if(!backend_.start_village_batch(std::span<const Gpu_Village_Sites::Cell>(&cell,1)))
                            return Gpu_Village_Streaming_Queue::SubmitResult::Busy;
                        villageProbeStale_=false;
                        villagePreviewWitness_=std::move(witness);
                        villagePreviewOwner_=std::move(witnessOwner);
                        villagePreviewX_=px;villagePreviewY_=py;villagePreviewZ_=pz;
                        villageOracleWorld_=world;
                        villageOracleTicket_=0;villageOracleSeed_=world->get_seed();
                        // A private CPU chunk executes the real generation and
                        // finalization code (including village placement).
                        // It is never inserted into Chunk_Manager or saved.
                        if(villagePreviewWitness_ && villagePreviewWitness_->villageWorldEpoch &&
                           villagePreviewWitness_->villageChunk==Gpu_Village_Parity_Reference::ChunkKey{px,py,pz} &&
                           (!villageCpuOracle_.valid() ||
                            villageCpuOracle_.wait_for(std::chrono::seconds(0))==std::future_status::ready)){
                            if(villageCpuOracle_.valid())villageCpuOracle_.get();
                            auto key=villagePreviewWitness_->villageChunk;
                            const uint64_t ticket=villagePreviewWitness_->ticket;
                            villageOracleTicket_=ticket;
                            const uint64_t epoch=villagePreviewWitness_->villageWorldEpoch;
                            villageOracleStarted_=std::chrono::steady_clock::now();
                            try{
                            villageCpuOracle_=std::async(std::launch::async,[world=world_,key,ticket,epoch]()
                                ->std::optional<Gpu_Village_Parity_Reference::Reference>{
                                try{
                                    Chunk privateCpu(key.x,key.y,key.z,*world);
                                    privateCpu.generate_blocks();
                                    std::vector<Block_ID> ids(Gpu_Village_Parity_Reference::voxels);
                                    std::vector<uint8_t> meta(Gpu_Village_Parity_Reference::voxels);
                                    privateCpu.get_blocks().unpack(ids.data());
                                    privateCpu.get_blocks().unpack_meta(meta.data());
                                    Gpu_Village_Parity_Reference::Reference ref;
                                    ref.chunk=key;ref.sourceTicket=ticket;ref.worldEpoch=epoch;
                                    if(!Gpu_Village_Parity_Reference::pack(ids,meta,ref))return std::nullopt;
                                    ref.cpuFinalized=true;
                                    return ref;
                                }catch(...){return std::nullopt;}
                            });
                            }catch(const std::exception&){
                                // CPU reference is optional diagnostic work;
                                // never abort the already submitted GPU batch.
                                villageOracleTicket_=0;
                            }
                        }
                        return Gpu_Village_Streaming_Queue::SubmitResult::Submitted;
                    });
                }
#endif
            }
        }
    }
    template<class BlockScheduler>
    void recordBlockPreview(VkCommandBuffer cmd,uint32_t slot,StreamBatch& batch,VulkanResidentLight& light,
            const BlockScheduler& block,std::span<const uint32_t> bits,std::span<const uint8_t> emission){
        if(light.busy())return;
        for(size_t i=0,n=entries_.size();i<n;++i){
            auto& e=entries_[blockCursor_++%n];
            const auto key=e.chunk.owner().key;
            if(e.blockPreviewed || stream_.ownershipState(e.chunk.owner())!=VulkanChunkStreamGpu::OwnershipState::Resident)continue;
            if(block.recordedCurrent(stream_,batch,key)){e.blockPreviewed=true;continue;}
            auto r=stream_.plan().lookup(key);if(!r)continue;
            if(light.recordStreamPreviewBlock(cmd,slot,stream_,{r->slot,r->generation},bits,emission,true) &&
               light.publishStreamCore(cmd,slot,stream_,batch))e.blockPreviewed=true;
            if(light.busy())break;
        }
    }
    void observe(const StreamBatch& batch){
        if(batch.streamOwner!=&stream_ || !stream_.currentStreamBatch(batch)){
            // Never advance our source revision based on an unowned or
            // uncommitted batch; invalidate optional parity work instead.
            villageProbeStale_=true;
            villageRevokedOwner_=villageCertifiedOwner_;
            villagePublication_.abort();
            villageCertifiedPreview_.reset();villageCertifiedSource_.reset();villageCertifiedOwner_.reset();
            villageCertifiedWorld_=nullptr;
            return;
        }
        sky_.observe(stream_,batch);sky_.setBoundary(dimension_,{hasSky_,Config::world_max_chunk_y});
        // Exact and provisional tracking are independent. Recompute previews
        // when a neighbour arrives/leaves or changes geometry, not when light
        // itself is published. A missed committed batch invalidates all.
        if(previewSerial_ && batch.streamRecordSerial==previewSerial_)return;
        const uint64_t previousSerial=previewSerial_;
        const bool missed=previewSerial_ && batch.streamRecordSerial!=previewSerial_+1;
        for(auto& e:entries_){
            const auto core=e.chunk.owner().key;
            const auto affected=[&](auto predicate){
                return missed || std::any_of(batch.releases.begin(),batch.releases.end(),[&](const auto& r){
                    return predicate(core,r.key);}) ||
                    std::any_of(batch.uploads.begin(),batch.uploads.end(),[&](const auto& u){
                    return u.uploadVoxels && !u.packet.lightOnly && predicate(core,u.packet.position);});
            };
            if(affected(previewLightAffected<decltype(e.chunk.owner().key)>))e.blockPreviewed=false;
            if(hasSky_?affected(previewSkyAffected<decltype(e.chunk.owner().key)>):affected(previewLightAffected<decltype(e.chunk.owner().key)>))e.previewed=false;
        }
        // A background village probe may span several stream frames. Exact
        // source tickets only guard the source buffer; neighbouring voxel
        // revisions can invalidate both the CPU oracle and the GPU overlay.
        const auto invalidate=[&](Gpu_Village_Parity_Reference::ChunkKey key){
            return Gpu_Village_Source_Validity::observe(batch,previousSerial,key,dimension_,hasSky_) !=
                Gpu_Village_Source_Validity::Impact::None;
        };
        const bool activeChanged=villagePreviewOwner_ && invalidate({
                villagePreviewOwner_->owner().key.x,
                villagePreviewOwner_->owner().key.y,
                villagePreviewOwner_->owner().key.z});
        const bool certifiedChanged=villageCertifiedOwner_ && invalidate({
                villageCertifiedOwner_->owner().key.x,
                villageCertifiedOwner_->owner().key.y,
                villageCertifiedOwner_->owner().key.z});
        if(activeChanged){
            villageProbeStale_=true;
            villageAwaitingOracle_=false;
            // Do not destroy an in-flight source while Vulkan owns the fence.
            // The backend keeps its own strong source lease until completion.
        }
        if(certifiedChanged){
            // A promotion can already be waiting for its source readback.
            // Reject that capture once rather than accidentally committing
            // its old unmodified source when the certified result vanishes.
            villageRevokedOwner_=villageCertifiedOwner_;
            // Invalidate the previous retained receipt without rejecting an
            // unrelated new GPU batch that is still executing.
            villagePublication_.abort();
            villageCertifiedPreview_.reset();villageCertifiedSource_.reset();villageCertifiedOwner_.reset();
            villageCertifiedWorld_=nullptr;
        }
        previewSerial_=batch.streamRecordSerial;
    }
    void recordSky(VkCommandBuffer cmd,uint32_t slot,StreamBatch& batch,VulkanResidentLight& light,
                   std::span<const uint32_t> transparency){
        auto selection=sky_.select(stream_,light.capacity(),ResidentSkylightScheduler::defaultProbeBudget,transparency);
        if(!selection.keys.empty()&&sky_.record(cmd,slot,stream_,batch,light,selection,transparency))return;
        if(light.busy() || !hasSky_)return;
        // No-sky dimensions use the exact core-only scheduler exclusively.
        // Render-only provisional sky. Never acknowledge the exact scheduler.
        // Snapshot the known procedural masks of currently resident owners.
        previewSeeds_.clear();
        for(const auto& e:entries_){
            if(stream_.ownershipState(e.chunk.owner())!=VulkanChunkStreamGpu::OwnershipState::Resident)continue;
            if(auto r=stream_.plan().lookup(e.chunk.owner().key))previewSeeds_.push_back({{r->slot,r->generation},e.top});
        }
        for(size_t i=0,n=entries_.size();i<n;++i){
            auto& e=entries_[skyCursor_++%n];
            auto key=e.chunk.owner().key;
            if(e.previewed || stream_.ownershipState(e.chunk.owner())!=VulkanChunkStreamGpu::OwnershipState::Resident)continue;
            if(sky_.recordedCurrent(stream_,batch,key)){e.previewed=true;continue;}
            auto r=stream_.plan().lookup(key);if(!r)continue;
            if(light.recordStreamPreviewSky(cmd,slot,stream_,{r->slot,r->generation},transparency,e.top,previewSeeds_,true,
                    hasSky_?std::optional<int32_t>{Config::world_max_chunk_y}:std::nullopt) &&
               light.publishStreamCore(cmd,slot,stream_,batch))e.previewed=true;
            if(light.busy())break;
        }
    }
    template<class BlockScheduler>
    bool pumpOwnership(VkCommandBuffer cmd,uint32_t slot,const StreamBatch& batch,const BlockScheduler& block,bool allowNew=true){
        const auto window=manager_.gpu_world_window();
        candidates_.clear();outside_.clear();
        for(auto& e:entries_){
            const auto state=stream_.ownershipState(e.chunk.owner());
            if(!state)continue;
            const auto key=e.chunk.owner().key;
            const bool near=OwnedChunkPromotionScheduler::wanted(window,dimension_,key);
            const bool far=Gpu_World_Streaming::candidate(window,key.x,key.y,key.z);
            if(!near && *state==VulkanChunkStreamGpu::OwnershipState::Retiring)
                stream_.abandonPromotionReplacement(e.chunk.owner());
            if(*state==VulkanChunkStreamGpu::OwnershipState::Queued){
                // No slot was published; avoid pinning a never-admitted lease forever.
                if(!accepting_ || !far || ++e.queuedFrames>120)discardClaimedGpuChunk(manager_,stream_,e.chunk);
            }
            if(near)candidates_.push_back(e.chunk);
            else if(!far || !accepting_)outside_.push_back(e.chunk); // persist far residents before CPU reload
        }
        // Stage 202: the normal near-zone promotion transaction can consume
        // a CPU/GPU verified village instead of the source voxels. This is
        // distinct from far-zone publication: Chunk_Manager registers CPU
        // lighting, mesh invalidation and eventual save after this commit.
        using VillageResult=OwnedChunkPromotionScheduler::CertifiedResult;
        const OwnedChunkPromotionScheduler::CertifiedCommit certified=
            [this](const ClaimedGpuChunk& chunk,VulkanChunkStreamGpu::PromotionToken token,
                   const VulkanChunkStreamGpu::ResidentReadback& snapshot,PromotionCommitInbox::Handle& commit)->VillageResult {
            if(villageRevokedOwner_ && chunk.owner()==villageRevokedOwner_->owner() &&
               chunk.claim()==villageRevokedOwner_->claim()){
                villageRevokedOwner_.reset();
                return VillageResult::Rejected;
            }
            if(!villageCertifiedOwner_ || chunk.owner()!=villageCertifiedOwner_->owner() ||
               chunk.claim()!=villageCertifiedOwner_->claim())return VillageResult::NotApplicable;
            const auto* world=world_.get();
            const auto id=villagePublication_.identity();
            const bool valid=world && world==villageCertifiedWorld_ &&
                world->get_seed()==villageCertifiedSeed_ &&
                world->get_dimension_id()==Dimension_Id(dimension_) &&
                villageCertifiedSource_ && villageCertifiedPreview_ &&
                villageCertifiedSource_->ready && !villageCertifiedSource_->villagePreviewOnly &&
                villageCertifiedSource_->ticket==id.sourceTicket &&
                villageCertifiedPreview_->ready && villageCertifiedPreview_->villagePreviewOnly &&
                villageCertifiedPreview_->ticket==id.targetTicket &&
                villageCertifiedSource_->device==runtime_.device() &&
                villageCertifiedPreview_->device==runtime_.device() &&
                villageCertifiedSource_->villageChunk==id.chunk &&
                villageCertifiedPreview_->villageChunk==id.chunk &&
                villageCertifiedSource_->villageWorldEpoch==id.worldEpoch &&
                villageCertifiedPreview_->villageWorldEpoch==id.worldEpoch &&
                id.claim==chunk.claim() &&
                id.chunk==Gpu_Village_Parity_Reference::ChunkKey{
                    chunk.owner().key.x,chunk.owner().key.y,chunk.owner().key.z} &&
                villagePublication_.current(id,true) &&
                claimedChunkCurrent(manager_,chunk) &&
                stream_.residentReadbackQuiescent(snapshot) &&
                villageCertifiedPreview_->villageReadbackProof &&
                villageCertifiedPreview_->villageReadbackProof->validFor(
                    id.chunk,id.sourceTicket,id.targetTicket,id.worldEpoch);
            if(!valid){
                // Reject the current capture, then let the *next* normal
                // promotion attempt use the still-authoritative source.
                // Never silently downgrade inside the same fenced handoff.
                villagePublication_.abort();
                villageCertifiedPreview_.reset();villageCertifiedSource_.reset();
                villageCertifiedOwner_.reset();villageCertifiedWorld_=nullptr;
                villagePromotionFailures_=0;
                return VillageResult::Rejected;
            }
            commit=submitCertifiedVillagePromotion(manager_,stream_,chunk,token,snapshot,
                                                *villageCertifiedSource_,*villageCertifiedPreview_);
            if(!commit){
                // A transient CPU slot/pool refusal must not pin the GPU
                // source in Promoting forever. Re-capture at most three times.
                if(++villagePromotionFailures_>=3){
                    villagePublication_.abort();
                    villageCertifiedPreview_.reset();villageCertifiedSource_.reset();
                    villageCertifiedOwner_.reset();villageCertifiedWorld_=nullptr;
                    villagePromotionFailures_=0;
                }
                return VillageResult::Rejected;
            }
            return VillageResult::Submitted;
        };
        const OwnedChunkPromotionScheduler::CertifiedCompletion completed=[this](const ClaimedGpuChunk& chunk,bool ok){
            if(!villageCertifiedOwner_ || chunk.owner()!=villageCertifiedOwner_->owner() ||
               chunk.claim()!=villageCertifiedOwner_->claim())return;
            if(!ok && ++villagePromotionFailures_<3)return;
            if(ok)villagePublication_.reset();else villagePublication_.abort();
            villageCertifiedPreview_.reset();villageCertifiedSource_.reset();
            villageCertifiedOwner_.reset();villageCertifiedWorld_=nullptr;
            villagePromotionFailures_=0;
            if(ok && villagePromoted_++<3)
                LOG_INFO("Vulkan village CPU-promotion completed with certified GPU blocks at ("+
                    std::to_string(chunk.owner().key.x)+","+
                    std::to_string(chunk.owner().key.y)+","+
                    std::to_string(chunk.owner().key.z)+")");
        };
        auto p=promotion_.pump(cmd,slot,batch,window,dimension_,candidates_,block,sky_,allowNew,true,certified,completed);
        const auto saved=persistence_->pump(cmd,slot,batch,outside_,allowNew&&!p.recorded);
        // The schedulers acknowledge committed retirement themselves. Also
        // acknowledge explicit discards of never-admitted or durably saved sources.
        std::erase_if(entries_,[&](const Entry& e){
            if(!claimedChunkCurrent(manager_,e.chunk))return true;
            return !stream_.ownershipState(e.chunk.owner()) && releaseRetiredGpuChunk(manager_,stream_,e.chunk);
        });
        return p.recorded || saved.recorded;
    }
    bool flushAcceptedWrites(){
        const bool recovery=producer_.flushRecoveryWrite();
        const bool persistence=!persistence_ || persistence_->flushAcceptedWrites();
        return recovery && persistence;
    }
    void closeIdle(bool destroyingStream=false){
        if(closed_)return;
        stopAdmission();prep_->shutdown();producer_.cancelAndWait();promotion_.cancelIdle();
        // Join accepted disk writes before removing any world/storage references.
        // Join the private CPU oracle BEFORE world generator destruction.
        // Never detach a task that is reading world generation structures.
        if(villageCpuOracle_.valid())villageCpuOracle_.wait();
        villageAwaitingOracle_=false;
        villagePreviewOrigin_.reset();villagePreviewSource_.reset();villagePublication_.abort();
        villageCertifiedPreview_.reset();villageCertifiedSource_.reset();villageCertifiedOwner_.reset();
        villageRevokedOwner_.reset();villageCertifiedWorld_=nullptr;
        if(!flushAcceptedWrites()) LOG_ERROR("Vulkan detach: GPU persistence writes failed; uncommitted snapshots discarded");
        persistence_.reset();
        if(!destroyingStream){
            stream_.retireOwnedIdle();
            for(auto& e:entries_)releaseRetiredGpuChunk(manager_,stream_,e.chunk);
        }
        // Full renderer destruction discards the planner itself, so do not
        // allocate retirement commands for a stream that can never record again.
        // The world owner revokes every residual claim after device destruction.
        entries_.clear();villagePreviewWitness_.reset();villagePreviewOwner_.reset();
        sky_.reset();closed_=true;
    }
    // Runtime light allocation failure must not admit additional GPU-only
    // chunks. Existing tokens continue through promotion/persistence.
    void disableNewGeneration(){stopAdmission();}
    size_t count()const noexcept{return entries_.size();}
private:
    void refreshAdmissionBudget(bool allowStart=true){
        // Revoke the previous grant before any potentially slow driver query.
        if(!allowStart && admission_)admission_->close();
        if(!accepting_ || closed_){
            if(admission_)admission_->close();
            return;
        }
        // Only the graphics/world owner accesses the Vulkan stream and device.
        // Admission is an approximate, conservative gate; the preparation
        // queue supplies the strict eight-request bound even if a burst
        // arrives before the next budget refresh.
        const auto pending=preparationCount()+producer_.pendingCount();
        const WorldResidencyBudget::Usage usage{uint32_t(entries_.size()),uint32_t(pending),
            uint64_t(entries_.size())*denseBytesPerChunk,uint64_t(pending)*denseBytesPerChunk};
        const auto decision=residency_.update(usage,manager_.gpu_world_window(),1,denseBytesPerChunk);
        const bool memoryAllowed=memoryAdmission_.allow(runtime_.deviceMemoryUsage(),
                                                         uint64_t(pending)*denseBytesPerChunk,denseBytesPerChunk);
        pressure_=decision.pressure||!memoryAllowed;
        if(admission_)admission_->publish(allowStart && memoryAllowed?decision.admissions:0u);
    }
    void stopAdmission(){
        if(!accepting_)return;
        accepting_=false;
        // Revoke first; a concurrently executing callback either refuses or
        // reaches try_enqueue, which is serialized against queue shutdown.
        if(admission_)admission_->close();
        if(producerSession_)producerSession_->stop();
        prep_->request_stop(); // cancel pending claims now; join only at detach
        producer_.cancel(); // retain resident tokens and drain submitted fences
    }
    static std::shared_ptr<const World_Generator> requireWorld(std::shared_ptr<const World_Generator> world) {
        if(!world)throw std::invalid_argument("Missing world generator for Vulkan runtime");
        return world;
    }
    Chunk_Manager& manager_;VulkanChunkStreamGpu& stream_;VulkanFrameRuntime& runtime_;const std::shared_ptr<const World_Generator> world_;int32_t dimension_;bool hasSky_;
    uint64_t preparedColumnLogCount_=0;
    using AdmissionBridge=GpuOwnedAdmissionBridge<Chunk_Manager::Gpu_Generation_Request,OwnedWorldgenPreparationQueue>;
    VulkanMaterialWorldgen backend_;
    std::shared_ptr<OwnedWorldgenPreparationQueue> prep_;
    std::shared_ptr<AdmissionBridge::State> admission_;
    Chunk_Manager::Gpu_Producer_Session producerSession_;
    OwnedColumnProducer producer_;
    OwnedChunkPromotionScheduler promotion_;std::unique_ptr<OwnedChunkPersistence> persistence_;
    ResidentSkylightScheduler sky_;std::vector<Entry> entries_;std::vector<ClaimedGpuChunk> candidates_,outside_;
    Gpu_Village_Streaming_Queue villageProbe_;
    std::shared_ptr<OverlaySnapshot> villagePreviewWitness_;
    // A ticket alone identifies GPU buffer bytes, not current gameplay
    // authority. Keep the exact claim until the last parity fence retires.
    std::optional<ClaimedGpuChunk> villagePreviewOwner_;
    std::optional<Gpu_Village_Publication_Transaction::Identity> villagePreviewOrigin_;
    Gpu_Village_Publication_Transaction::Transaction villagePublication_;
    std::shared_ptr<OverlaySnapshot> villageCertifiedPreview_;
    // Both exact, immutable buffers remain leased until normal CPU promotion
    // has consumed the certified target or the provenance becomes stale.
    std::shared_ptr<OverlaySnapshot> villageCertifiedSource_,villagePreviewSource_;
    std::optional<ClaimedGpuChunk> villageCertifiedOwner_,villageRevokedOwner_;
    static constexpr uint64_t maxVillageCertifiedAgeFrames=600;
    const World_Generator* villageCertifiedWorld_=nullptr;
    uint32_t villageCertifiedSeed_=0;
    uint64_t villageCertifiedSerial_=0;
    int32_t villagePreviewX_=0,villagePreviewY_=0,villagePreviewZ_=0;
    uint32_t villagePreviewChecked_=0,villagePreviewMatching_=0,villagePreviewNoops_=0;
    uint32_t villagePromotionFailures_=0,villagePromoted_=0;
    std::future<std::optional<Gpu_Village_Parity_Reference::Reference>> villageCpuOracle_;
    const World_Generator* villageOracleWorld_=nullptr;
    uint64_t villageOracleTicket_=0;
    uint32_t villageOracleSeed_=0;
    std::chrono::steady_clock::time_point villageOracleStarted_{};
    bool villageAwaitingOracle_=false;
    bool villageProbeStale_=false;
    uint32_t capacity_;int cpuRadiusAtAttach_;WorldResidencyBudget residency_;DeviceMemoryAdmission memoryAdmission_;
    std::vector<VulkanResidentLight::PreviewSkySeed> previewSeeds_;
    uint64_t previewSerial_=0;
    size_t blockCursor_=0,skyCursor_=0;
    bool pressure_=false,accepting_=true,closed_=false;
};
}
