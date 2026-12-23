#include "utils/profiling/Mesh_Trace.h"
#include "rendering/vulkan/meshing/VulkanChunkMeshing.h"
#include "rendering/vulkan/rendering/SurfaceLod.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "rendering/vulkan/meshing/MeshDispatchRuns.h"
#include <cstring>
#include <limits>
#include <stdexcept>
#include <new>

namespace OptiCraft::Vulkan {
namespace {
constexpr VkBufferUsageFlags kDeviceStorage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|
    VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
VkDeviceSize multiplesOf16(VkDeviceSize n){return (n+15u)&~VkDeviceSize(15u);}
void appendPreviewCopy(std::vector<VkBufferCopy>& out,VkDeviceSize src,VkDeviceSize dst){
    constexpr VkDeviceSize bytes=sizeof(VkDrawIndirectCommand);
    if(!out.empty()&&out.back().srcOffset+out.back().size==src&&out.back().dstOffset+out.back().size==dst)
        out.back().size+=bytes;
    else out.push_back({src,dst,bytes});
}
}
void VulkanChunkMeshing::initialize(VkPhysicalDevice physical,VkDevice device,
     VulkanChunkStreamGpu& stream,const VulkanMaterialTables& materials,
     Config config,const Shaders& shaders,VkPipelineCache cache) {
    if (device_ || !physical || !device || !config.batchLimit ||
        config.batchLimit>1024 || !config.activeBatches || config.activeBatches>kBatchCount || !config.opaqueArenaBytes || !config.miscArenaBytes ||
        config.opaqueArenaBytes%16u || config.miscArenaBytes%32u)
        throw std::invalid_argument("VulkanChunkMeshing invalid device or budgets");
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(physical,&props);
    const auto maxSSBO=VkDeviceSize(props.limits.maxStorageBufferRange);
    if (config.opaqueArenaBytes>maxSSBO || config.miscArenaBytes>maxSSBO ||
        config.opaqueArenaBytes/8>UINT32_MAX || config.miscArenaBytes/32>UINT32_MAX)
        throw std::invalid_argument("VulkanChunkMeshing geometry exceeds device SSBO range");
    physical_=physical;device_=device;stream_=&stream;
    static std::atomic<uint64_t> nextTraceEpoch{1};
    traceEpoch_=nextTraceEpoch.fetch_add(1,std::memory_order_relaxed);
    batchLimit_=config.batchLimit;activeBatches_=config.activeBatches;fastOpaque_=config.fastOpaque;fastMiscQuads_=config.fastMiscQuads;
    // Keep the bounded cache within the device storage range. A zero capacity
    // uses the original two-pass mesher (including on constrained devices).
    const uint64_t cacheLimit=maxSSBO/config.batchLimit;
    // Preserve the configured rectangle cache; disable only the coarse scratch
    // if the device cannot fit both within its storage descriptor range.
    opaqueCacheRects_=cacheLimit>20?uint32_t(std::min<uint64_t>(config.opaqueCacheRects,(cacheLimit-20)/8)):0u;
    const uint64_t rectBytes=4ull+8ull*opaqueCacheRects_;
    const bool coarseCache=config.coarseCache && cacheLimit>=rectBytes+4ull*kCoarseWordsPerJob+16u;
    const bool planeCompaction=config.planeCompaction && coarseCache &&
        cacheLimit>=rectBytes+4ull*(kCoarseWordsPerJob+kPlaneWordsPerJob)+16u;
    const auto cacheBytes=(opaqueCacheRects_||coarseCache)?
        multiplesOf16(VkDeviceSize(config.batchLimit)*(rectBytes+(coarseCache?4ull*kCoarseWordsPerJob:0ull)+
            (planeCompaction?4ull*kPlaneWordsPerJob:0ull))):16u;
    try {
        const uint32_t maxSlots=stream.plan().capacity();
        if (maxSlots>65536u) throw std::invalid_argument("GPU row faces encode at most 65536 stable slots");
        jobs_=std::make_unique<GpuMeshTransactions>(maxSlots,config.opaqueArenaBytes,
                                                    config.miscArenaBytes,config.batchLimit,config.workBudget,activeBatches_);

        opaqueFaces_.create(physical,device,config.opaqueArenaBytes,kDeviceStorage,
                            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        miscQuads_.create(physical,device,config.miscArenaBytes,kDeviceStorage,
                          VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        miscDraws_.create(physical,device,VkDeviceSize(maxSlots)*sizeof(VkDrawIndirectCommand),
                          kDeviceStorage|VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                          VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        const char* shareFlag=std::getenv("OPTICRAFT_VULKAN_SHARE_MESH_PROGRAMS");
        const bool sharePrograms=!shareFlag||shareFlag[0]!='0';
        for(uint32_t i=0;i<activeBatches_;++i){
            auto& batch=batches_[i];
            batch.readOpaque.reserve(batchLimit_);batch.readMisc.reserve(batchLimit_);
            batch.readFastDraws.reserve(batchLimit_);
            batch.firstMiscCopies.reserve(batchLimit_);
            batch.firstPreviewCopies.reserve(2*batchLimit_);batch.firstSelection.reserve(batchLimit_);
            batch.opaqueScratch.create(physical,device,multiplesOf16(config.batchLimit*4ull),kDeviceStorage,
                                  VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            batch.miscScratch.create(physical,device,multiplesOf16(config.batchLimit*4ull),kDeviceStorage,
                                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            batch.jobSlots.create(physical,device,multiplesOf16(config.batchLimit*4ull),kDeviceStorage,
                             VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            batch.opaqueCandidates.create(physical,device,multiplesOf16(config.batchLimit*16ull),kDeviceStorage,
                                     VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            batch.firstDrawCommands.create(physical,device,multiplesOf16(config.batchLimit*(shaders.firstMixed.empty()?16ull:32ull)+16),
                VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            batch.readback.create(physical,device,2*multiplesOf16(config.batchLimit*4ull)+config.batchLimit*16ull,
                             VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                             VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            batch.opaqueCache.create(physical,device,cacheBytes,
                kDeviceStorage|(planeCompaction?VkBufferUsageFlags(VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT):0u),VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            GpuMesherBuffers opaqueB{};
            opaqueB.cacheRectsPerJob=opaqueCacheRects_;
            opaqueB.coarseCache=coarseCache;
            opaqueB.bitRows=config.bitRows&&coarseCache;
            opaqueB.planeCompaction=planeCompaction;
            opaqueB.buffers={stream.blocks(),stream.opaqueSlots(),batch.opaqueScratch.buffer(),
                opaqueFaces_.buffer(),materials.opaqueFlags(),stream.publishedDraws(),
                batch.jobSlots.buffer(),batch.opaqueCandidates.buffer(),stream.metadata(),stream.lights(),batch.opaqueCache.buffer()};
            opaqueB.byteSizes={stream.voxelSizes()[0],
                VkDeviceSize(maxSlots)*sizeof(GpuChunkSlot),batch.opaqueScratch.size(),
                opaqueFaces_.size(),VkDeviceSize(65536)*4,
                VkDeviceSize(maxSlots)*sizeof(VkDrawIndirectCommand),batch.jobSlots.size(),
                batch.opaqueCandidates.size(),stream.voxelSizes()[1],
                stream.voxelSizes()[2],batch.opaqueCache.size()};
            batch.opaque.initialize(physical,device,opaqueB,shaders.opaqueCount,shaders.opaqueEmit,
                               shaders.opaqueFinalize,shaders.opaquePublish,cache,
                               sharePrograms&&i?&batches_[0].opaque:nullptr);
            GpuMiscBuffers miscB{};
            miscB.buffers={stream.blocks(),stream.metadata(),stream.miscSlots(),
                materials.blockDescriptors(),materials.shapeIndex(),materials.shapeBoxes(),
                batch.miscScratch.buffer(),miscQuads_.buffer(),batch.jobSlots.buffer(),materials.faceUv(),
                stream.lights()};
            // These sizes are the actual buffer sizes from the catalogue, not
            // approximate material counts (shape boxes may be variable).
            miscB.byteSizes={stream.voxelSizes()[0],
                stream.voxelSizes()[1],multiplesOf16(VkDeviceSize(maxSlots)*sizeof(GpuMiscSlot)),
                materials.blockDescriptorBytes(),materials.shapeIndexBytes(),
                materials.shapeBoxBytes(),batch.miscScratch.size(),miscQuads_.size(),
                batch.jobSlots.size(),materials.faceUvBytes(),stream.voxelSizes()[2]};
            batch.misc.initialize(physical,device,miscB,shaders.miscCount,shaders.miscEmit,cache,
                                  sharePrograms&&i?&batches_[0].misc:nullptr);
        }
        if(!shaders.firstMixed.empty()){
            try{initializeFirstMixed(shaders.firstMixed,cache);}
            catch(const VulkanBufferError& e){
                if(e.result==VK_ERROR_DEVICE_LOST)throw;
                shutdownFirstMixed();std::cerr<<"[Vulkan] mixed first preview disabled: "<<e.what()<<'\n';
            }catch(const std::exception& e){
                shutdownFirstMixed();std::cerr<<"[Vulkan] mixed first preview disabled: "<<e.what()<<'\n';
            }
        }
        std::cout<<"[Vulkan] mesh program objects "<<(sharePrograms?6:6*activeBatches_)
                 <<" across "<<activeBatches_<<" batches\n";
    }catch(...){shutdown();throw;}
}
void VulkanChunkMeshing::selectVoxelFrame(uint32_t frameSlot){
    for(uint32_t i=0;i<activeBatches_;++i){
        auto& b=batches_[i];
        b.opaque.selectVoxelFrame(frameSlot,stream_->voxelEpoch(),stream_->voxelBuffers(),stream_->voxelSizes());
        b.misc.selectVoxelFrame(frameSlot,stream_->voxelEpoch(),stream_->voxelBuffers(),stream_->voxelSizes());
    }
}
uint32_t VulkanChunkMeshing::waitingFrameSlots()const noexcept {
    uint32_t mask=0;
    for(uint32_t i=0;i<activeBatches_;++i){
        const auto& b=batches_[i];
        if(b.waiting!=Wait::None&&b.waitingSlot<VulkanChunkStreamGpu::kFrameSlots)
            mask|=uint32_t(1)<<b.waitingSlot;
    }
    return mask;
}
void VulkanChunkMeshing::beginFrame(uint32_t frameSlot,uint32_t completedMask) {
    if (!device_ || frameSlot>=VulkanChunkStreamGpu::kFrameSlots)
        throw std::invalid_argument("VulkanChunkMeshing::beginFrame invalid slot");
    // Retirement accounting remains exactly one per reused slot, even if
    // an additional completed readback can now be consumed earlier.
    jobs_->completedFrame();
    completedMask|=uint32_t(1)<<frameSlot;
    for(uint32_t i=0;i<activeBatches_;++i){
        auto& batch=batches_[i];
        if(batch.waiting==Wait::None||batch.waitingSlot>=VulkanChunkStreamGpu::kFrameSlots||
           !(completedMask&(uint32_t(1)<<batch.waitingSlot)))continue;
        if(batch.waitingSlot!=frameSlot&&Mesh_Trace::on())
            Mesh_Trace::event("vk_mesh_early_fence",frameSlot,batch.waitingSlot,i,uint32_t(batch.waiting));
        jobs_->selectBatch(i);
        const size_t count=jobs_->jobs().size();
        batch.readOpaque.resize(count);batch.readMisc.resize(count);
        if(count){
            batch.readback.read(0,batch.readOpaque.data(),count*4);
            if(batch.waiting==Wait::FastOpaque){
                if(batch.fastMixed)batch.readback.read(multiplesOf16(batchLimit_*4ull),batch.readMisc.data(),count*4);
                else std::fill(batch.readMisc.begin(),batch.readMisc.end(),0u);
                batch.readFastDraws.resize(count);
                batch.readback.read(2*multiplesOf16(batchLimit_*4ull),batch.readFastDraws.data(),count*16);
            }else batch.readback.read(multiplesOf16(batchLimit_*4ull),batch.readMisc.data(),count*4);
        }
        if(batch.waiting==Wait::Count){
            batch.emitReady=jobs_->finishCount(batch.readOpaque,batch.readMisc);
            if(batch.emitReady)for(const auto& j:jobs_->jobs()){
                if(!j.eligible || !matching(j))continue;
                stream_->setOpaqueFaceRange(j.slot,j.generation,uint32_t(j.opaqueCandidate.offset/8),j.opaqueCount);
                stream_->setMiscQuadRange(j.slot,j.generation,uint32_t(j.miscCandidate.offset/32),j.miscCount);
            }
            batch.waiting=Wait::None;
        }else if(batch.waiting==Wait::FastOpaque){
            jobs_->finishFastOpaque(batch.readOpaque,batch.readFastDraws,
                batch.fastMixed?std::span<const uint32_t>(batch.readMisc):std::span<const uint32_t>{});
            batch.fastMixed=false;
            batch.waiting=Wait::PublishReady;
        }else if(batch.waiting==Wait::Emit)batch.waiting=Wait::PublishReady;
        batch.waitingSlot=UINT32_MAX;
    }
}
bool VulkanChunkMeshing::acceptsUploads() const noexcept {
    if(!jobs_ || jobs_->pendingCount()>=size_t(batchLimit_)*2u)return false;
    // Give an allocated batch a stable source snapshot for its imminent Emit.
    // Uploads can proceed during Count/Emit fence latency, not on Emit frames.
    for(const auto& batch:batches_)if(batch.emitReady)return false;
    return true;
}
bool VulkanChunkMeshing::mayDispatch(const StreamBatch& changed) const noexcept {
    if(jobs_->hasPending() || !changed.remeshSlots.empty())return true;
    for(const auto& batch:batches_)if(batch.emitReady||(Mesh_Trace::on()&&batch.waiting==Wait::PublishReady))return true;
    return false;
}
bool VulkanChunkMeshing::matching(const GpuMeshTransactions::Entry& j)const {
    auto cur=stream_->plan().slotInfo(j.slot);
    return cur && cur->generation==j.generation && jobs_->isCurrent(j);
}
void VulkanChunkMeshing::barrier(VkCommandBuffer cmd,VkPipelineStageFlags src,
        VkAccessFlags sa,VkPipelineStageFlags dst,VkAccessFlags da)const {
    VkMemoryBarrier memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    memory.srcAccessMask=sa;memory.dstAccessMask=da;
    vkCmdPipelineBarrier(cmd,src,dst,0,1,&memory,0,nullptr,0,nullptr);
}
std::vector<uint32_t> VulkanChunkMeshing::batchIndices(bool eligibleOnly)const {
    std::vector<uint32_t> ids;ids.reserve(jobs_->jobs().size());
    for(const auto& j:jobs_->jobs())
        ids.push_back((eligibleOnly && (!j.eligible || !matching(j)))?UINT32_MAX:j.slot);
    return ids;
}
std::vector<uint8_t> VulkanChunkMeshing::batchKinds(std::span<const uint32_t> ids)const{
    std::vector<uint8_t> kinds; kinds.reserve(ids.size());
    for(const auto id:ids){
        const auto slot=stream_->plan().slotInfo(id);
        const uint32_t flags=slot?slot->meshKinds:0u;
        const bool coarse=(flags&(kLod2Flags|1u))==(kLod2Flags|1u) && !(flags&6u);
        kinds.push_back(uint8_t(flags&31u)|(coarse?kCoarseOpaqueMesh:0u));
    }
    return kinds;
}
void VulkanChunkMeshing::uploadJobs(Batch& batch,VkCommandBuffer cmd,std::span<const uint32_t> ids) {
    if(ids.empty())return;
    if(ids.size()>batchLimit_ || ids.size()*4>65536)
        throw std::out_of_range("GPU jobs too large for vkCmdUpdateBuffer");
    barrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);
    vkCmdUpdateBuffer(cmd,batch.jobSlots.buffer(),0,VkDeviceSize(ids.size())*4,ids.data());
    barrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT);
}
void VulkanChunkMeshing::recordReadback(Batch& batch,VkCommandBuffer cmd){
    // GPU count SSBOs have already issued shader -> transfer barriers.
    const VkBufferCopy opaqueCopy{0,0,VkDeviceSize(jobs_->jobs().size())*4};
    const VkBufferCopy miscCopy{0,multiplesOf16(batchLimit_*4ull),opaqueCopy.size};
    vkCmdCopyBuffer(cmd,batch.opaqueScratch.buffer(),batch.readback.buffer(),1,&opaqueCopy);
    vkCmdCopyBuffer(cmd,batch.miscScratch.buffer(),batch.readback.buffer(),1,&miscCopy);
    barrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,
        VK_PIPELINE_STAGE_HOST_BIT,VK_ACCESS_HOST_READ_BIT);
}
uint32_t VulkanChunkMeshing::record(VkCommandBuffer cmd,uint32_t frameSlot,
                                const StreamBatch& changed,float sceneTime,bool allowFirstDraw,
                                std::span<const FirstPreviewExclusion> proxyExclusions,const GpuFrustum* firstFrustum){
    if (!device_ || !cmd || frameSlot>=VulkanChunkStreamGpu::kFrameSlots)
        throw std::invalid_argument("VulkanChunkMeshing::record invalid command buffer");
    lastDispatchWasCount_=false;firstDrawCount_=0;firstPreviewKeys_.clear();
    // Published draws are shared across frame slots. A previous frame may
    // still read them in culling; order reads before clear/publish writes.
    if(!changed.remeshSlots.empty() || !changed.releases.empty() ||
       std::any_of(batches_.begin(),batches_.end(),[](const Batch& b){return b.waiting==Wait::PublishReady;}))
        barrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT|
                    VK_PIPELINE_STAGE_VERTEX_SHADER_BIT|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_INDIRECT_COMMAND_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_SHADER_WRITE_BIT);
    // Changes/revisions must be captured before any publish validation.
    for(const auto& dead:changed.releases)jobs_->evict(dead.slot,dead.generation);
    // On a recycled slot, the old misc indirect command is just as invalid
    // as the opaque command which the Stage5 stream already resets.
    std::vector<uint32_t> miscResets;
    miscResets.reserve(changed.releases.size()+changed.uploads.size());
    for(const auto& dead:changed.releases)miscResets.push_back(dead.slot);
    for(const auto& upload:changed.uploads)if(upload.resetDraw)miscResets.push_back(upload.slot);
    std::sort(miscResets.begin(),miscResets.end());
    miscResets.erase(std::unique(miscResets.begin(),miscResets.end()),miscResets.end());
    // Adjacent resident slots are common on streaming bursts. One contiguous
    // fill is cheaper than a long sequence of tiny driver commands.
    for(size_t first=0;first<miscResets.size();){
        size_t end=first+1;
        while(end<miscResets.size() && miscResets[end]==miscResets[end-1]+1u)++end;
        vkCmdFillBuffer(cmd,miscDraws_.buffer(),VkDeviceSize(miscResets[first])*16,VkDeviceSize(end-first)*16,0);
        first=end;
    }
    if(!miscResets.empty())
        barrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_INDIRECT_COMMAND_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT);
    for(uint32_t slot:changed.remeshSlots){
        auto current=stream_->plan().slotInfo(slot);
        if(!current)continue;
        const auto kinds=current->meshKinds;
        if((kinds&3u)==0u || ((kinds&7u)==5u && stream_->plan().fullyOccluded(slot))){
            // Exact empty or sealed opaque draw: no GPU Count/Emit or readback needed.
            jobs_->clearEmpty(slot,current->generation);
            // A released/recycled slot was already zeroed by stream.record and above.
            if(!std::binary_search(miscResets.begin(),miscResets.end(),slot)){
                vkCmdFillBuffer(cmd,stream_->publishedDraws(),VkDeviceSize(slot)*16,16,0);
                vkCmdFillBuffer(cmd,miscDraws_.buffer(),VkDeviceSize(slot)*16,16,0);
            }
        }else{
            const uint32_t cost=(kinds&4u)?1u:((kinds&1u)?((kinds&kFarGeometryLodFlag)?24u:((kinds&kGeometryLodFlag)?16u:8u)):0u)+((kinds&2u)?4u:0u);
            jobs_->dirty(slot,current->generation,cost,
                std::binary_search(changed.interactiveRemeshSlots.begin(),changed.interactiveRemeshSlots.end(),slot));
        }
    }
    if(!changed.remeshSlots.empty())barrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,
                VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_INDIRECT_COMMAND_READ_BIT);
    // Publish all completed lanes before scheduling one new compute phase.
    // Reusing a lane in the same command buffer is safe after its fence and
    // uploadJobs' compute-read -> transfer-write dependency.
    for(uint32_t i=0;i<activeBatches_;++i){
        auto& batch=batches_[i];
        if(batch.waiting!=Wait::PublishReady)continue;
        jobs_->selectBatch(i);
        std::vector<GpuMeshTransactions::DrawChange> changes;
        try { changes=jobs_->verifyEmit(batch.readOpaque,batch.readMisc); }
        catch(const std::bad_alloc&) {
            // Verification allocates before touching candidates. Keep this lane
            // fence-complete and retry publication on a subsequent frame.
            continue;
        }
        if(std::none_of(changes.begin(),changes.end(),[](const auto& c){return c.valid;})){
            // Stale edits and evictions can invalidate a complete batch.
            // Retire its allocations without uploading IDs or dispatching a no-op publish.
            jobs_->acceptPublish(changes);batch.waiting=Wait::None;continue;
        }
        std::array<uint32_t,1024> idStorage; // initialize() bounds batchLimit_
        auto ids=std::span<uint32_t>(idStorage).first(changes.size());
        for(size_t j=0;j<changes.size();++j)ids[j]=changes[j].valid?changes[j].slot:UINT32_MAX;
        uploadJobs(batch,cmd,ids);
        batch.opaque.recordPublish(cmd,uint32_t(ids.size()));
        for(const auto& change:changes){
            if(!change.valid)continue;
            if(Mesh_Trace::on()){
                const size_t job=size_t(&change-changes.data());
                const auto& entry=jobs_->jobs()[job];
                Mesh_Trace::event("vk_mesh_ticket_publish",traceEpoch_,entry.slot,entry.generation,entry.revision,
                                  change.opaqueCount,change.miscCount);
            }
            if(Mesh_Trace::on())if(const auto resident=stream_->plan().slotInfo(change.slot)){
                Mesh_Trace::point("org_vk_mesh",resident->key,resident->key.dimension,
                                  change.opaqueCount,change.miscCount);
                if(change.opaqueCount || change.miscCount)
                    Mesh_Trace::point("vk_gpu_publish",resident->key,change.opaqueCount,change.miscCount);
            }
            if(change.opaqueCount || change.miscCount){
                stream_->recordFirstAppearance(cmd,change.slot,change.generation,sceneTime);
            }
            VkDrawIndirectCommand indirect{6,change.miscCount,0,change.miscBase};
            vkCmdUpdateBuffer(cmd,miscDraws_.buffer(),VkDeviceSize(change.slot)*16,16,&indirect);
        }
        barrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_SHADER_WRITE_BIT,
            VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|
                VK_PIPELINE_STAGE_VERTEX_SHADER_BIT|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            VK_ACCESS_INDIRECT_COMMAND_READ_BIT|VK_ACCESS_SHADER_READ_BIT);
        jobs_->acceptPublish(changes);
        batch.waiting=Wait::None;
    }
    // Complete interactive Emit first. If an idle scratch lane exists, let
    // a new edit overtake background Emit once, then drain that Emit to avoid
    // starving allocations on continuous edits. Never overwrite active scratch.
    bool readyInteractiveEmit=false,readyBackgroundEmit=false,idleLane=false;
    for(uint32_t i=0;i<activeBatches_;++i){
        const auto& b=batches_[i];
        if(b.emitReady){if(jobs_->batchInteractive(i))readyInteractiveEmit=true;else readyBackgroundEmit=true;}
        else if(b.waiting==Wait::None)idleLane=true;
    }
    const bool bypassBackgroundEmit=!readyInteractiveEmit && readyBackgroundEmit && idleLane &&
        !deferredBackgroundEmit_ && jobs_->hasReadyInteractive();
    for(uint32_t offset=0;offset<activeBatches_;++offset){
        const uint32_t i=(nextBatch_+offset)%activeBatches_;
        auto& batch=batches_[i];
        if(!batch.emitReady || (readyInteractiveEmit && !jobs_->batchInteractive(i)) || bypassBackgroundEmit)continue;
        jobs_->selectBatch(i);
        const auto indices=batchIndices(true);
        if(Mesh_Trace::on())for(auto id:indices)if(id!=UINT32_MAX)
            if(const auto resident=stream_->plan().slotInfo(id))Mesh_Trace::point("vk_gpu_emit",resident->key);
        uploadJobs(batch,cmd,indices);
        auto kinds=batchKinds(indices);
        if(opaqueCacheRects_)for(size_t job=0;job<kinds.size();++job){
            if(!(kinds[job]&1u))continue;
            const bool cached=jobs_->jobs()[job].opaqueCount<=opaqueCacheRects_;
            jobs_->recordOpaqueCacheDispatch(cached);
            if(cached)kinds[job]|=kCachedOpaqueMesh;
        }
        batch.opaque.recordEmit(cmd,uint32_t(indices.size()),kinds);
        batch.misc.recordEmit(cmd,uint32_t(indices.size()),kinds);
        recordReadback(batch,cmd);
        batch.emitReady=false;batch.waiting=Wait::Emit;batch.waitingSlot=frameSlot;
        if(!jobs_->batchInteractive(i))deferredBackgroundEmit_=false;
        nextBatch_=(i+1)%activeBatches_;
        return jobs_->batchWork(true);
    }
    // Spend the remaining Count budget on a second idle lane only.
    // Do not mix Count and Emit in the same timestamp estimator sample.
    static const bool multiCount=[]{const char* v=std::getenv("OPTICRAFT_VULKAN_MULTI_COUNT");return !v||v[0]!='0';}();
    const uint32_t firstLane=nextBatch_,frameBudget=jobs_->workBudget();
    uint32_t dispatchedWork=0;
    for(uint32_t offset=0;offset<activeBatches_;++offset){
        if(dispatchedWork>=frameBudget)break;
        const uint32_t i=(firstLane+offset)%activeBatches_;
        auto& batch=batches_[i];
        if(batch.waiting!=Wait::None || batch.emitReady)continue;
        jobs_->selectBatch(i);
        if(!jobs_->startCount(frameBudget-dispatchedWork,dispatchedWork==0))continue;
        if(bypassBackgroundEmit)deferredBackgroundEmit_=true;
        const auto indices=batchIndices(false);
        if(Mesh_Trace::on())for(const auto& entry:jobs_->jobs())
            Mesh_Trace::event("vk_mesh_ticket_start",traceEpoch_,entry.slot,entry.generation,entry.revision,frameSlot,entry.workCost);
        if(Mesh_Trace::on())for(auto id:indices)if(id!=UINT32_MAX)
            if(const auto resident=stream_->plan().slotInfo(id)){
                Mesh_Trace::point("vk_gpu_start",resident->key);
                Mesh_Trace::point("vk_mesh_program_lane",resident->key,i);
            }
        uploadJobs(batch,cmd,indices);
        const auto kinds=batchKinds(indices);
        const bool pureOpaque=std::all_of(kinds.begin(),kinds.end(),[](uint8_t k){return (k&3u)==1u;});
        const auto slab=fastOpaque_ && (pureOpaque || fastMiscQuads_)?
            jobs_->reserveFastOpaque(opaqueCacheRects_,pureOpaque?0u:fastMiscQuads_):BufferRange{};
        batch.opaque.recordCount(cmd,uint32_t(indices.size()),kinds);
        if(slab){
            // No slot range update or CPU Count readback between these dispatches.
            // Only the final counts/indirect candidates are returned after the fence.
            // Misc Emit uses a private bounded range, and counts even overflow.
            batch.opaque.recordFastOpaque(cmd,uint32_t(indices.size()),slab);
            const auto miscSlab=jobs_->fastMiscSlab();
            batch.fastMixed=bool(miscSlab);
            if(miscSlab)batch.misc.recordFastEmit(cmd,uint32_t(indices.size()),kinds,miscSlab,fastMiscQuads_);
            const VkBufferCopy countCopy{0,0,VkDeviceSize(indices.size())*4};
            const VkBufferCopy drawCopy{0,2*multiplesOf16(batchLimit_*4ull),VkDeviceSize(indices.size())*16};
            vkCmdCopyBuffer(cmd,batch.opaqueScratch.buffer(),batch.readback.buffer(),1,&countCopy);
            vkCmdCopyBuffer(cmd,batch.opaqueCandidates.buffer(),batch.readback.buffer(),1,&drawCopy);
            if(batch.fastMixed){
                const VkBufferCopy miscCopy{0,multiplesOf16(batchLimit_*4ull),countCopy.size};
                vkCmdCopyBuffer(cmd,batch.miscScratch.buffer(),batch.readback.buffer(),1,&miscCopy);
            }
            barrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_HOST_BIT,VK_ACCESS_HOST_READ_BIT);
            // A previously published revision must never be drawn twice.
            // Select only new, still-current jobs, rather than blocking a
            // whole GPU batch because it also contains a background remesh.
            static const bool firstDraw=[]{const char* v=std::getenv("OPTICRAFT_VULKAN_FIRST_DRAW");return !v||v[0]!='0';}();
            static const bool selective=[]{const char* v=std::getenv("OPTICRAFT_VULKAN_FIRST_DRAW_SELECTIVE");return !v||v[0]!='0';}();
            static const bool filterFirst=[]{const char* v=std::getenv("OPTICRAFT_VULKAN_FIRST_FRUSTUM");return !v||v[0]!='0';}();
            if(allowFirstDraw&&firstDraw&&(pureOpaque||(firstMixedPipeline_&&batch.fastMixed))){
                auto& selected=batch.firstSelection;selected.clear();
                const auto& entries=jobs_->jobs();
                for(uint32_t j=0;j<entries.size();++j){
                    const auto& entry=entries[j];
                    if(!matching(entry)||!jobs_->canPreviewFirst(entry))continue;
                    const auto slot=stream_->plan().slotInfo(entry.slot);
                    if(firstFrustum&&filterFirst&&selective&&slot&&
                        !firstFrustum->maybeContainsFirstSection(slot->key.x,slot->key.y,slot->key.z)){
                        if(Mesh_Trace::on())Mesh_Trace::event("vk_mesh_first_frustum_excluded",traceEpoch_,entry.slot,entry.generation,entry.revision,frameSlot);
                        continue;
                    }
                    if(!proxyExclusions.empty()){
                        if(!slot||std::any_of(proxyExclusions.begin(),proxyExclusions.end(),
                            [&](const auto& tile){return tile.contains(slot->key);})){
                            if(Mesh_Trace::on())Mesh_Trace::event("vk_mesh_first_proxy_excluded",traceEpoch_,entry.slot,entry.generation,entry.revision,frameSlot);
                            continue;
                        }
                    }
                    selected.push_back(j);
                }
                if(!selected.empty()&&(selective||selected.size()==entries.size())){
                    const uint32_t drawCount=uint32_t(selected.size());
                    if(pureOpaque){
                        auto& copies=batch.firstPreviewCopies;copies.clear();
                        for(uint32_t k=0;k<drawCount;++k)
                            appendPreviewCopy(copies,VkDeviceSize(selected[k])*16,16+VkDeviceSize(k)*16);
                        vkCmdCopyBuffer(cmd,batch.opaqueCandidates.buffer(),batch.firstDrawCommands.buffer(),uint32_t(copies.size()),copies.data());
                        vkCmdUpdateBuffer(cmd,batch.firstDrawCommands.buffer(),0,sizeof(drawCount),&drawCount);
                        barrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,
                            VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,VK_ACCESS_INDIRECT_COMMAND_READ_BIT);
                        firstDraws_[firstDrawCount_++]={batch.firstDrawCommands.buffer(),drawCount,0,i};
                    }else{
                        buildFirstMixed(cmd,i,uint32_t(indices.size()),slab,miscSlab,selected);
                        const VkDeviceSize miscOffset=16+VkDeviceSize(batchLimit_)*16;
                        batch.firstMiscCopies.clear();
                        for(uint32_t k=0;k<drawCount;++k)
                            batch.firstMiscCopies.push_back({miscOffset+VkDeviceSize(k)*16,VkDeviceSize(indices[selected[k]])*16,16});
                        firstDraws_[firstDrawCount_++]={batch.firstDrawCommands.buffer(),drawCount,miscOffset,i};
                    }
                    for(uint32_t j:selected)if(auto r=stream_->plan().slotInfo(entries[j].slot))
                        firstPreviewKeys_.push_back(r->key);
                    if(Mesh_Trace::on()){
                        if(drawCount<entries.size())Mesh_Trace::event("vk_mesh_first_selective",traceEpoch_,i,frameSlot,drawCount,entries.size());
                        for(uint32_t j:selected){const auto& entry=entries[j];
                            Mesh_Trace::event("vk_mesh_first_preview",traceEpoch_,entry.slot,entry.generation,entry.revision,frameSlot,entry.workCost);}
                    }
                }
            }
            batch.waiting=Wait::FastOpaque;
        }else{
            batch.misc.recordCount(cmd,uint32_t(indices.size()),kinds);
            recordReadback(batch,cmd);
            batch.waiting=Wait::Count;
        }
        batch.waitingSlot=frameSlot;
        nextBatch_=(i+1)%activeBatches_;
        lastDispatchWasCount_=true;
        const auto work=jobs_->batchWork(false);
        dispatchedWork+=work;
        if(Mesh_Trace::on())Mesh_Trace::event("vk_count_lane_budget",frameSlot,i,work,dispatchedWork,frameBudget);
        // Interactive Count retains the original short submission: a
        // distant second batch must not delay this edit's completion fence.
        if(!multiCount || bypassBackgroundEmit || jobs_->batchInteractive(i))break;
    }
    return dispatchedWork;
}
bool VulkanChunkMeshing::recordFirstMiscShadow(VkCommandBuffer cmd,VkBuffer target,VkDeviceSize bytes)const{
    if(!cmd||!target||bytes!=miscDraws_.size()||target==miscDraws_.buffer())return false;
    bool hasMixed=false;
    for(const auto& preview:firstDraws())hasMixed|=preview.miscOffset!=0;
    if(!hasMixed)return false;
    barrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT);
    const VkBufferCopy table{0,0,bytes};
    vkCmdCopyBuffer(cmd,miscDraws_.buffer(),target,1,&table);
    barrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT);
    for(const auto& preview:firstDraws())if(preview.miscOffset){
        const auto& b=batches_[preview.lane];
        vkCmdCopyBuffer(cmd,preview.commands,target,uint32_t(b.firstMiscCopies.size()),b.firstMiscCopies.data());
    }
    barrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT);
    return true;
}
void VulkanChunkMeshing::initializeFirstMixed(std::span<const uint32_t> shader,VkPipelineCache cache){
    const auto check=[](VkResult result,const char* action){if(result!=VK_SUCCESS)throw VulkanBufferError(result,action);};
    if(shader.empty()||shader.front()!=0x07230203u)throw std::invalid_argument("mixed first preview shader");
    std::array<VkDescriptorSetLayoutBinding,3> bindings{};
    for(uint32_t i=0;i<bindings.size();++i)bindings[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
    VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};dl.bindingCount=3;dl.pBindings=bindings.data();
    check(vkCreateDescriptorSetLayout(device_,&dl,nullptr,&firstMixedDescriptors_),"first mixed descriptors");
    VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,3*activeBatches_};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};dp.maxSets=activeBatches_;dp.poolSizeCount=1;dp.pPoolSizes=&size;
    check(vkCreateDescriptorPool(device_,&dp,nullptr,&firstMixedPool_),"first mixed pool");
    for(uint32_t i=0;i<activeBatches_;++i){
        auto& batch=batches_[i];
        batch.firstDrawScratch.create(physical_,device_,batch.firstDrawCommands.size(),kDeviceStorage,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};da.descriptorPool=firstMixedPool_;da.descriptorSetCount=1;da.pSetLayouts=&firstMixedDescriptors_;
        check(vkAllocateDescriptorSets(device_,&da,&firstMixedSets_[i]),"first mixed set");
        std::array<VkDescriptorBufferInfo,3> infos{{
            {batch.opaqueCandidates.buffer(),0,batch.opaqueCandidates.size()},
            {batch.miscScratch.buffer(),0,batch.miscScratch.size()},
            {batch.firstDrawScratch.buffer(),0,batch.firstDrawScratch.size()}}};
        std::array<VkWriteDescriptorSet,3> writes{};
        for(uint32_t j=0;j<3;++j){auto& w=writes[j];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;w.dstSet=firstMixedSets_[i];w.dstBinding=j;w.descriptorCount=1;w.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w.pBufferInfo=&infos[j];}
        vkUpdateDescriptorSets(device_,3,writes.data(),0,nullptr);
    }
    VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,28};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&firstMixedDescriptors_;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&range;
    check(vkCreatePipelineLayout(device_,&pl,nullptr,&firstMixedLayout_),"first mixed layout");
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=shader.size_bytes();sm.pCode=shader.data();VkShaderModule module=VK_NULL_HANDLE;
    check(vkCreateShaderModule(device_,&sm,nullptr,&module),"first mixed shader");
    VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};cp.layout=firstMixedLayout_;
    cp.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};cp.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;cp.stage.module=module;cp.stage.pName="main";
    const auto result=vkCreateComputePipelines(device_,cache,1,&cp,nullptr,&firstMixedPipeline_);vkDestroyShaderModule(device_,module,nullptr);
    check(result,"first mixed pipeline");
}
void VulkanChunkMeshing::shutdownFirstMixed()noexcept{
    if(device_){
        if(firstMixedPipeline_)vkDestroyPipeline(device_,firstMixedPipeline_,nullptr);
        if(firstMixedLayout_)vkDestroyPipelineLayout(device_,firstMixedLayout_,nullptr);
        if(firstMixedPool_)vkDestroyDescriptorPool(device_,firstMixedPool_,nullptr);
        if(firstMixedDescriptors_)vkDestroyDescriptorSetLayout(device_,firstMixedDescriptors_,nullptr);
    }
    for(auto& b:batches_)b.firstDrawScratch.destroy();
    firstMixedPipeline_=VK_NULL_HANDLE;firstMixedLayout_=VK_NULL_HANDLE;firstMixedPool_=VK_NULL_HANDLE;firstMixedDescriptors_=VK_NULL_HANDLE;
    firstMixedSets_={};
}
void VulkanChunkMeshing::buildFirstMixed(VkCommandBuffer cmd,uint32_t lane,uint32_t count,BufferRange opaque,BufferRange misc,std::span<const uint32_t> selected){
    auto& batch=batches_[lane];
    const std::array<uint32_t,7> push{count,batchLimit_,uint32_t(opaque.offset/8),uint32_t((opaque.offset+opaque.size)/8),
        uint32_t(misc.offset/32),fastMiscQuads_,opaqueCacheRects_};
    barrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT,
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,firstMixedPipeline_);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,firstMixedLayout_,0,1,&firstMixedSets_[lane],0,nullptr);
    vkCmdPushConstants(cmd,firstMixedLayout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(push),push.data());
    vkCmdDispatch(cmd,(count+63)/64,1,1);
    barrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_READ_BIT);
    const VkDeviceSize miscOffset=16+VkDeviceSize(batchLimit_)*16;
    auto& copies=batch.firstPreviewCopies;copies.clear();
    const uint32_t drawCount=uint32_t(selected.size());
    // Compact the guard's per-job commands into the visual-only list.
    // Persistent misc slots are overlaid later using the same selection.
    for(uint32_t k=0;k<drawCount;++k)
        appendPreviewCopy(copies,16+VkDeviceSize(selected[k])*16,16+VkDeviceSize(k)*16);
    for(uint32_t k=0;k<drawCount;++k)
        appendPreviewCopy(copies,miscOffset+VkDeviceSize(selected[k])*16,miscOffset+VkDeviceSize(k)*16);
    vkCmdCopyBuffer(cmd,batch.firstDrawScratch.buffer(),batch.firstDrawCommands.buffer(),uint32_t(copies.size()),copies.data());
    vkCmdUpdateBuffer(cmd,batch.firstDrawCommands.buffer(),0,sizeof(drawCount),&drawCount);
    barrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,VK_ACCESS_INDIRECT_COMMAND_READ_BIT);
}
void VulkanChunkMeshing::shutdown()noexcept{
    shutdownFirstMixed();
    // Only legal after all submissions have finished (renderer shutdown).
    for(auto& batch:batches_){
        batch.misc.shutdown();batch.opaque.shutdown();
        batch.readback.destroy();batch.opaqueCandidates.destroy();batch.opaqueCache.destroy();batch.firstDrawCommands.destroy();
        batch.jobSlots.destroy();batch.miscScratch.destroy();batch.opaqueScratch.destroy();
        batch.waiting=Wait::None;batch.waitingSlot=UINT32_MAX;batch.emitReady=false;batch.fastMixed=false;
        batch.readOpaque.clear();batch.readMisc.clear();batch.readFastDraws.clear();
    }
    miscDraws_.destroy();miscQuads_.destroy();opaqueFaces_.destroy();
    jobs_.reset();device_=VK_NULL_HANDLE;physical_=VK_NULL_HANDLE;stream_=nullptr;
    lastDispatchWasCount_=false;deferredBackgroundEmit_=false;firstDrawCount_=0;
    batchLimit_=0;nextBatch_=0;activeBatches_=0;opaqueCacheRects_=0;fastMiscQuads_=0;
}
} // namespace OptiCraft::Vulkan
