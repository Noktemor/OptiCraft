#pragma once
#include <algorithm>

#include "rendering/vulkan/meshing/GpuMeshTransactions.h"
#include "rendering/vulkan/streaming/VulkanChunkStreamGpu.h"
#include "rendering/vulkan/meshing/VulkanGpuMesher.h"
#include "rendering/vulkan/meshing/VulkanMiscMesher.h"
#include "rendering/vulkan/resources/VulkanMaterialTables.h"
#include "rendering/vulkan/visibility/GpuFrustum.h"
#include <array>
#include <span>

namespace OptiCraft::Vulkan {

// Connects the Stage 5 real GPU block store to BOTH mesh compute passes.
// Fast batches: GPU opaque count/cache copy + bounded direct misc emit
// -> fence/readback -> validated publish of both geometry classes. Fallback
// batches use exact host allocation between Count and Emit. No CPU geometry.
// Two independent scratch batches share persistent geometry arenas. At most
// one budgeted mesh phase (including combined fast mesh) per graphics frame.
class VulkanChunkMeshing {
public:
    struct Config {
        uint64_t opaqueArenaBytes=32ull*1024*1024;
        uint64_t miscArenaBytes=64ull*1024*1024;
        uint32_t batchLimit=8;
        uint32_t workBudget=0; // estimated shader work units, 0 = legacy batch limit
        uint32_t opaqueCacheRects=8192; // per-job packed rectangles, 0 disables
        bool bitRows=true; // exact SoA bitplanes; reuses coarse scratch
        bool coarseCache=true; // per-job LOD2 classification scratch
        bool planeCompaction=true; // exact visibility rows + indirect plane list
        bool fastOpaque=true; // bounded GPU suballocation
        uint32_t fastMiscQuads=4096; // per-job reservation, 0 disables mixed fast path
        uint32_t activeBatches=2; // diagnostic override: 1
    };
    struct Shaders {
        std::span<const uint32_t> opaqueCount, opaqueEmit, opaqueFinalize, opaquePublish;
        std::span<const uint32_t> miscCount, miscEmit, firstMixed;
    };
    VulkanChunkMeshing() = default;
    ~VulkanChunkMeshing() { shutdown(); }
    VulkanChunkMeshing(const VulkanChunkMeshing&)=delete;
    VulkanChunkMeshing& operator=(const VulkanChunkMeshing&)=delete;

    void initialize(VkPhysicalDevice physical, VkDevice device, VulkanChunkStreamGpu& stream,
                    const VulkanMaterialTables& materials, Config config, const Shaders& programs,
                    VkPipelineCache cache=VK_NULL_HANDLE);
    // Called AFTER VulkanFrameRuntime::beginFrame (frame-slot fence waited)
    // and BEFORE stream.record(). Candidate geometry ranges will be uploaded
    // by stream.record() into the same primary command buffer this frame.
    uint32_t waitingFrameSlots()const noexcept;
    void beginFrame(uint32_t frameSlot,uint32_t completedMask=0);
    bool acceptsUploads() const noexcept;
    // After stream.record(), before any bind/dispatch of the current frame.
    void selectVoxelFrame(uint32_t frameSlot);
    // Called AFTER stream.record(primary,frameSlot); includes changed neighbors.
    // Count/Emit/Publish are all recorded before GPU culling/drawing.
    // A proxy tile can draw vertical walls on its edges. Conservatively
    // exclude its columns and one neighboring column from early exact draws;
    // only actual publication may retire a proxy, never a guarded preview.
    struct FirstPreviewExclusion {
        int32_t dimension=0,x=0,z=0;uint8_t span=1;uint64_t columns=~uint64_t{0};
        bool contains(const ChunkKey& key)const noexcept {
            if(key.dimension!=dimension||int64_t(key.x)<int64_t(x)-1||
                int64_t(key.x)>=int64_t(x)+span+1||int64_t(key.z)<int64_t(z)-1||
                int64_t(key.z)>=int64_t(z)+span+1)return false;
            const uint64_t full=span==8?~uint64_t{0}:span==4?0xffffu:span==2?0x0fu:1u;
            if((columns&full)==full)return true;
            // Each still-covered column can have a one-column wall halo;
            // a removed interior column need not exclude unrelated draws.
            const int dx=key.x-x,dz=key.z-z;
            for(int j=std::max(0,dz-1);j<=std::min(int(span)-1,dz+1);++j)
                for(int i=std::max(0,dx-1);i<=std::min(int(span)-1,dx+1);++i)
                    if(columns&(uint64_t{1}<<(j*span+i)))return true;
            return false;
        }
    };
    uint32_t record(VkCommandBuffer primary, uint32_t frameSlot, const StreamBatch& changed,float sceneTime=0.f,
                    bool allowFirstDraw=false,std::span<const FirstPreviewExclusion> proxyExclusions={},const GpuFrustum* firstFrustum=nullptr);
    // Copy published misc draws into an idle frame-local table and overlay
    // only first-appearance mixed candidate slots. Never mutate published.
    bool recordFirstMiscShadow(VkCommandBuffer,VkBuffer,VkDeviceSize)const;
    bool mayDispatch(const StreamBatch& changed) const noexcept;
    bool lastDispatchWasCount() const noexcept {return lastDispatchWasCount_;}
    struct FirstDraw {VkBuffer commands=VK_NULL_HANDLE;uint32_t count=0;VkDeviceSize miscOffset=0;uint32_t lane=0;};
    // Read-only current-command-buffer candidates, not published slot state.
    std::span<const FirstDraw> firstDraws()const noexcept{return std::span(firstDraws_).first(firstDrawCount_);}

    void setPreferFirstAppearance(bool on)noexcept{jobs_->setPreferFirstAppearance(on);}
    void setWorkBudget(uint32_t budget) noexcept {jobs_->setWorkBudget(budget);}
    size_t pendingCount() const noexcept {return jobs_->pendingCount();}
    size_t inFlightCount() const noexcept {return jobs_->inFlightCount();}
    void shutdown() noexcept; // owner waits all GPU submissions first
    VkBuffer opaqueFaces()const noexcept {return opaqueFaces_.buffer();}
    VkDeviceSize opaqueFaceBytes()const noexcept{return opaqueFaces_.size();}
    VkBuffer miscQuads()const noexcept {return miscQuads_.buffer();}
    VkDeviceSize miscQuadBytes()const noexcept {return miscQuads_.size();}
    VkBuffer miscPublishedDraws()const noexcept {return miscDraws_.buffer();}
    VkDescriptorSet opaqueSet()const noexcept {return batches_[0].opaque.descriptorSet();}
    VkDescriptorSetLayout opaqueLayout()const noexcept {return batches_[0].opaque.descriptorSetLayout();}
    VkDescriptorSet miscSet()const noexcept {return batches_[0].misc.descriptorSet();}
    VkDescriptorSetLayout miscLayout()const noexcept {return batches_[0].misc.descriptorSetLayout();}
    bool currentPublished(uint32_t slot,uint32_t generation)const noexcept{return jobs_&&jobs_->currentPublished(slot,generation);}
    bool hasPublishedDraw(uint32_t slot,uint32_t generation)const noexcept{return jobs_&&jobs_->hasPublishedDraw(slot,generation);}
    std::span<const ChunkKey> firstPreviewKeys()const noexcept{return firstPreviewKeys_;}
    uint64_t publicationCount() const noexcept {return jobs_?jobs_->publicationCount():0u;}
    const GpuMeshTransactions::Stats& stats()const {return jobs_->stats();}

private:
    enum class Wait : uint8_t {None,Count,Emit,FastOpaque,PublishReady};
    static constexpr uint32_t kBatchCount=2;
    struct Batch {
        VulkanDeviceBuffer opaqueScratch,miscScratch,jobSlots,opaqueCandidates,readback,opaqueCache,firstDrawCommands,firstDrawScratch;
        VulkanGpuMesher opaque;
        VulkanMiscMesher misc;
        uint32_t waitingSlot=UINT32_MAX;
        Wait waiting=Wait::None;
        bool emitReady=false, fastMixed=false;
        std::vector<uint32_t> readOpaque,readMisc;
        std::vector<GpuMeshTransactions::FastDraw> readFastDraws;
        std::vector<VkBufferCopy> firstMiscCopies,firstPreviewCopies;
        std::vector<uint32_t> firstSelection;
    };
    void initializeFirstMixed(std::span<const uint32_t>,VkPipelineCache);
    void shutdownFirstMixed()noexcept;
    void buildFirstMixed(VkCommandBuffer,uint32_t lane,uint32_t count,BufferRange opaque,BufferRange misc,std::span<const uint32_t> selected);
    void uploadJobs(Batch& batch,VkCommandBuffer command, std::span<const uint32_t> indices);
    void recordReadback(Batch& batch,VkCommandBuffer command);
    std::vector<uint32_t> batchIndices(bool eligibleOnly) const;
    std::vector<uint8_t> batchKinds(std::span<const uint32_t> ids) const;
    bool matching(const GpuMeshTransactions::Entry& entry)const;
    void barrier(VkCommandBuffer cmd, VkPipelineStageFlags from, VkAccessFlags read,
                 VkPipelineStageFlags to, VkAccessFlags write)const;
    VkPhysicalDevice physical_=VK_NULL_HANDLE;
    VkDevice device_=VK_NULL_HANDLE;
    VulkanChunkStreamGpu* stream_=nullptr;
    VulkanDeviceBuffer opaqueFaces_, miscQuads_, miscDraws_;
    std::array<Batch,kBatchCount> batches_;
    std::array<FirstDraw,kBatchCount> firstDraws_{};size_t firstDrawCount_=0;
    std::vector<ChunkKey> firstPreviewKeys_;
    VkDescriptorSetLayout firstMixedDescriptors_=VK_NULL_HANDLE;
    VkDescriptorPool firstMixedPool_=VK_NULL_HANDLE;
    VkPipelineLayout firstMixedLayout_=VK_NULL_HANDLE;
    VkPipeline firstMixedPipeline_=VK_NULL_HANDLE;
    std::array<VkDescriptorSet,kBatchCount> firstMixedSets_{};

    std::unique_ptr<GpuMeshTransactions> jobs_;
    bool lastDispatchWasCount_=false, fastOpaque_=true;
    bool deferredBackgroundEmit_=false;
    uint64_t traceEpoch_=0;
    uint32_t batchLimit_=0, nextBatch_=0, activeBatches_=0, opaqueCacheRects_=0, fastMiscQuads_=0;
};

} // namespace OptiCraft::Vulkan
