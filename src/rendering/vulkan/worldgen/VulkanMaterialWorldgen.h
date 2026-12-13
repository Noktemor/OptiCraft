#pragma once
#include "rendering/vulkan/streaming/GpuRecoveryWords.h"
#include "rendering/vulkan/worldgen/VulkanRegionalWorldgen.h"
#include "rendering/vulkan/worldgen/ResumableWorldgenBudget.h"
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include "rendering/vulkan/core/VulkanSubmissionFence.h"
#include "rendering/vulkan/worldgen/VulkanColumnMaterialRuntime.h"
#include "world/generation/Gpu_Worldgen_Data.h"
#include "world/generation/Gpu_Overlay_Work.h"
#include "rendering/vulkan/streaming/OverlaySnapshot.h"
#include "rendering/vulkan/worldgen/villages/VulkanVillageOverlayRuntime.h"
#include "world/generation/Gpu_Village_Parity_Reference.h"
#include <array>
#include <vector>
#include <chrono>
#include <future>
#include <atomic>
class World_Generator;
namespace OptiCraft::Vulkan {
class VulkanFrameRuntime;
// Graphics-owner API, except the private async Base recorder. Until the owner
// consumes its future, all other accesses to recorder-owned state are refused.
// Borrowed device/queue must outlive this object.
class VulkanMaterialWorldgen final {
public:
    explicit VulkanMaterialWorldgen(VulkanFrameRuntime& runtime):runtime_(runtime){}
    ~VulkanMaterialWorldgen();
    VulkanMaterialWorldgen(const VulkanMaterialWorldgen&)=delete;
    VulkanMaterialWorldgen& operator=(const VulkanMaterialWorldgen&)=delete;
    bool start(const World_Generator&,int,int,const std::array<Gpu_Material_Column,1024>&,const std::vector<int>&, const Gpu_Base_Region&);
    // Two consecutive 16-bit IDs per word. Base mode uses 0xffff as CPU fallback;
    // legacy material mode uses zero. Mode is tracked by the owning batch.
    bool start_overlay(const Gpu_Overlay_Work& work);
    bool poll(std::vector<uint32_t>&,double&);
    // Independent Overlay producer for an exact, resolved base and ordered
    // structure commands. No CPU readback/replay; caller supplies authoritative
    // light and guarantees input identity/semantic validity before admission.
    enum class SnapshotPoll { Idle, Pending, Ready, Failed };
    bool start_overlay_snapshot(const Gpu_Overlay_Work& work);
    // Opt-in prepared regional base. Only positive certificates are returned;
    // rejected levels must use normal CPU generation. No full base readback.
    bool start_base_certificate(const World_Generator&,int,int,const std::array<Gpu_Material_Column,1024>&,
                                const std::vector<int>&,const Gpu_Base_Region&,const Gpu_Cave_Dispatch::Packet* =nullptr,bool cpuPreparedRegion=false);
    SnapshotPoll poll_base_certificate(std::vector<Gpu_Certified_Base>&,
        std::span<const std::vector<uint32_t>> fp32References={});
    bool start_base_certificate_async(std::shared_ptr<const World_Generator>,int,int,const std::array<Gpu_Material_Column,1024>&,
                                const std::vector<int>&,const Gpu_Base_Region&,const Gpu_Cave_Dispatch::Packet* =nullptr,bool cpuPreparedRegion=false);
    // Stage170: bounded GPU-only village execution on the SAME queue and
    // command/fence ownership as material worldgen; submit only when idle.
    // This is a certified producer, not automatic mutation of saved chunks.
    bool start_village_batch(std::span<const Gpu_Village_Sites::Cell> cells);
    // Stage172: conservative cell around the chunk (one cell by default); GPU decides all site/layout content.
    // Explicit opt-in; not an automatic gameplay replacement of the CPU world generator.
    bool start_village_near(const World_Generator& generator,int32_t chunkX,int32_t chunkZ);
    SnapshotPoll poll_village_batch(VulkanVillageExecutionRuntime::Certificate& certificate);
    bool village_batch_busy()const noexcept{return !recordingPending() && villageBatchSubmitted_;}
    // Stage181: compare against independently finalized CPU reference (when
    // supplied). Without one this is ONLY a delta diagnostic, never parity.
    // The reference ticket/epoch/key must match this source exactly.
    bool start_village_overlay_preview(const std::shared_ptr<OverlaySnapshot>& authoritative,
                                      int32_t chunkX,int32_t chunkY,int32_t chunkZ,
                                      const Gpu_Village_Parity_Reference::Reference* cpuExpected=nullptr);
    SnapshotPoll poll_village_overlay_preview(std::shared_ptr<OverlaySnapshot>& unchanged,
                                   VulkanVillageOverlayRuntime::Certificate& certificate);
    bool village_overlay_preview_busy()const noexcept{return !recordingPending() && villagePreviewSubmitted_;}
    size_t village_tiles()const noexcept{return recordingPending() || disabled_ ? 0 : nativeColumn_.villageTileCount();}
    bool village_execution_ready()const noexcept{return !recordingPending() && !disabled_ && nativeColumn_.villageExecutionReady();}
    VulkanVillageExecutionRuntime::Output village_batch_output()const noexcept {
        return recordingPending() || disabled_ ? VulkanVillageExecutionRuntime::Output{} : nativeColumn_.villageBatchOutput();
    }

    bool start_overlay_certified(const Gpu_Overlay_Work&,const Gpu_Certified_Base&);
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
    void audit_generated_chunk(const World_Generator&,int x,int y,int z);
#endif
    SnapshotPoll poll_overlay_snapshot(std::shared_ptr<OverlaySnapshot>& result, GpuRecoveryWords* recovery=nullptr);

    // Owner-thread lease query. No allocation or fence wait. A false result
    // is temporary backpressure, not a failed certificate.
    bool overlaySnapshotAvailable() const noexcept {
        if(recordingPending() || disabled_)return false;
        for(const auto& entry:overlaySnapshots_)if(!entry || entry.use_count()==1)return true;
        return false;
    }
    void abandon() noexcept; // invalidate result; retain in-flight resources until destruction
    uint64_t base_ticket() const noexcept {return recordingPending() || disabled_ ? 0 : baseTicket_;}
    OverlayReference overlay_reference() const noexcept {return recordingPending() || disabled_ ? OverlayReference{} : lastOverlayReference_;}
    bool enabled()const noexcept{return !disabled_;}
    void setFrameGpuMs(double ms) noexcept {frameGpuMs_=ms;}
    // Called every worldgen pump: this only gates NEW GPU slices, never
    // completion of an in-flight fence or publication of an existing result.
    void setBaseWorkGrant(bool granted) noexcept {baseWorkGrant_=granted;}
    bool continuationHasHeadroom() const noexcept {
        return frameGpuMs_ > 0.0 && frameGpuMs_ < ResumableWorldgenBudget::frameTargetMs * 0.70;
    }
private:
    void check(VkResult result, const char* operation) const;
    VkResult pollFence() const noexcept;
    VkResult resetFenceForSubmit() noexcept;
    void retireSubmission() noexcept;
    void initialize(const World_Generator&);
    void initialize_commands();
    void initialize_overlay();
    bool start_impl(const World_Generator&,int,int,const std::array<Gpu_Material_Column,1024>&,
                    const std::vector<int>&,const Gpu_Base_Region&,bool certify,const Gpu_Cave_Dispatch::Packet* =nullptr,bool cpuPreparedRegion=false);
    bool start_overlay_impl(const Gpu_Overlay_Work&,bool snapshotOnly,const Gpu_Certified_Base* certified=nullptr);
    bool recordPreparedBase(const World_Generator&,int x,int z,std::span<const int32_t> levels,
                            std::span<const uint32_t,10> ids,const Gpu_Cave_Dispatch::Packet*);
    VulkanColumnMaterialRuntime nativeColumn_;
    VulkanRegionalWorldgen regional_;
    bool regionalInitialized_=false,autonomousBase_=false,specializedBase_=false;
    uint64_t regionCacheLogCounter_=0;
    uint64_t baseRecordedLogCounter_=0,baseCompletedLogCounter_=0;
    std::vector<VkCommandBuffer> regionalSegments_;
    std::vector<VulkanRegionalWorldgen::SegmentPolicy> segmentPolicies_;
    std::array<uint32_t,81> probePlan_{};
    std::array<bool,9> floodFinished_{};
    bool probePlanReady_=false;
    size_t skippedSegments_=0;
    size_t baseSubmitCount_=0, baseMeasuredBatches_=0;
    double baseMeasuredGpuMs_=0.0;
    std::future<bool> baseRecording_;
    // Owner-only: valid even when ready, until get() transfers ownership back.
    bool recordingPending() const noexcept { return baseRecording_.valid(); }
    bool basePending_=false,baseInFlight_=false;
    size_t baseNext_=0,baseInFlightSegments_=0;
    bool baseWorkGrant_=true, baseBudgetInitialized_=false;
    ResumableWorldgenBudget baseSliceBudget_;
    std::chrono::steady_clock::time_point baseBatchStarted_{},nextProgressLog_{};
    double frameGpuMs_=-1.0;
    VkResult pumpBaseSubmission();
    VkResult submitWork(VkQueue queue,uint32_t count,const VkCommandBuffer* commands);
    VkCommandBuffer submitRegionalSegment(VkCommandBuffer);
    VkCommandBuffer submitMaterialSlice(VkCommandBuffer);
    bool recordAutonomousBase(const World_Generator&,int,int,std::span<const int32_t>,std::span<const uint32_t,10>);
    bool nativeInitialized_=false,nativeUnavailable_=false,nativeBase_=false;
    bool climateInitialized_=false,climateUnavailable_=false,climateReported_=false;
    bool riverInitialized_=false,riverUnavailable_=false,riverReported_=false;
    bool villageTileInitialized_=false,villageTileUnavailable_=false;
    bool caveInitialized_=false,caveUnavailable_=false,caveReported_=false;
    bool certifying_=false;
    bool fixedVersionCertified_=false;
    bool villageBatchSubmitted_=false;
    bool villagePreviewSubmitted_=false;
    uint64_t villagePreviewEpoch_=0;
    uint64_t villagePreviewOriginalTicket_=0;
    std::unique_ptr<VulkanVillageOverlayRuntime> villageOverlay_;
    std::shared_ptr<OverlaySnapshot> villagePreviewSource_,villagePreviewTarget_;
    VulkanDeviceBuffer villageCpuExpected_;
    VulkanDeviceBuffer villageOutputReadback_;
    uint64_t villageCpuWorldEpoch_=0;
    std::array<Gpu_Certified_Base,9> certifiedLevels_{};
    bool reserveOverlaySnapshot(bool required);
    bool snapshotOnly_=false;
    void initialize_propagation();
    void recordOverlaySnapshot();
    std::array<std::shared_ptr<OverlaySnapshot>,3> overlaySnapshots_;
    std::shared_ptr<OverlaySnapshot> pendingOverlaySnapshot_;
    OverlayReference lastOverlayReference_;
    std::array<VulkanDeviceBuffer,5> overlayBuffers_;
    VkDescriptorSetLayout overlayLayout_=VK_NULL_HANDLE;
    VkDescriptorPool overlayPool_=VK_NULL_HANDLE;
    VkDescriptorSet overlaySet_=VK_NULL_HANDLE;
    VkPipelineLayout overlayPipelineLayout_=VK_NULL_HANDLE;
    VkPipeline overlayPipeline_=VK_NULL_HANDLE;
    VkPipeline propagationPipeline_=VK_NULL_HANDLE;
    bool overlayPropagated_=false;
    uint32_t nativeFloraOffset_=0,nativeVillageOffset_=0;
    size_t overlayCount_=0;
    bool overlaySky_=false;
    bool overlaySeeds_=false;
    bool overlayDisabled_=false;
    bool treeCatalogReady_=false,treeSelectionReported_=false;
    uint32_t treeReportOffset_=0,treeReportCount_=0;
    VulkanFrameRuntime& runtime_;
    std::array<VulkanDeviceBuffer,7> buffers_;
    VkDescriptorSetLayout layout_=VK_NULL_HANDLE;
    VkDescriptorPool descriptors_=VK_NULL_HANDLE;
    VkDescriptorSet set_=VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_=VK_NULL_HANDLE;
    VkPipeline pipeline_=VK_NULL_HANDLE;
    VkCommandPool pool_=VK_NULL_HANDLE;
    VkCommandBuffer cmd_=VK_NULL_HANDLE;
    VkFence fence_=VK_NULL_HANDLE;
    mutable VulkanSubmissionFence submissionFence_;
    VkSemaphore workTimeline_=VK_NULL_HANDLE;
    uint64_t workTimelineValue_=0;
    VkQueryPool timestamps_=VK_NULL_HANDLE;
    VkQueryPool batchTimestamps_=VK_NULL_HANDLE;
    std::array<VkCommandBuffer,2> batchTimingCommands_{};
    uint32_t timestampBits_=0;
    double timestampNs_=0;
    size_t count_=0;
    uint64_t baseTicket_=0;
    bool baseMode_=false;
    bool submitted_=false;
    std::atomic<bool> disabled_{false};
    std::chrono::steady_clock::time_point started_{};
};
}
