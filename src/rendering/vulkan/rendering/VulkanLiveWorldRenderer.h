#pragma once

#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#include "rendering/vulkan/rendering/VulkanParallelPass.h"
#include "rendering/vulkan/meshing/VulkanChunkMeshing.h"
#include "rendering/vulkan/visibility/VulkanGpuCuller.h"
#include "rendering/vulkan/visibility/VulkanHiZ.h"
#include "rendering/vulkan/visibility/VulkanAlphaSort.h"
#include "rendering/vulkan/rendering/VulkanOpaqueMaterialPipeline.h"
#include "rendering/vulkan/rendering/VulkanMiscPipeline.h"
#include "rendering/vulkan/resources/VulkanBlockAtlas.h"
#include "rendering/vulkan/resources/VulkanMaterialTables.h"
#include "rendering/vulkan/ui/VulkanUiPipeline.h"
#include "rendering/vulkan/ui/VulkanMinimap.h"
#include "rendering/vulkan/ui/VulkanVignettePipeline.h"
#include "rendering/vulkan/ui/VulkanSkyPipeline.h"
#include "rendering/vulkan/ui/VulkanPostPipeline.h"
#include "rendering/vulkan/entities/VulkanItemPipeline.h"
#include "rendering/vulkan/entities/VulkanEntityPipeline.h"
#include "rendering/vulkan/meshing/MeshWorkBudget.h"
#include "rendering/vulkan/rendering/WorldViewParams.h"
#include "rendering/vulkan/lighting/VulkanSceneLights.h"
#include "rendering/vulkan/rendering/StaticDrawCache.h"
#include <array>
#include <filesystem>
#include <memory>
#include <chrono>

class Block_Registry;
class Chunk_Manager;
namespace OptiCraft::Vulkan {

// A real Vulkan world-frame consumer for Game::set_vulkan_chunk_sink().
// It owns the live SSBOs, compute/graphics pipelines, atlas and frame-local
// indirect buffers, but NOT the Game world or the GLFW window.
// The integration entrypoint needs VulkanFrameRuntime::beginFrame first and
// must call endFrame after recordFrame. All calls except packet submission/
// eviction take place on the render thread.
class VulkanLiveWorldRenderer {
public:
    struct Config {
        VulkanChunkStreamGpu::Config streaming{};
        VulkanChunkMeshing::Config meshing{};
    };
    VulkanLiveWorldRenderer()=default;
    ~VulkanLiveWorldRenderer(){shutdown();}
    VulkanLiveWorldRenderer(const VulkanLiveWorldRenderer&)=delete;
    VulkanLiveWorldRenderer& operator=(const VulkanLiveWorldRenderer&)=delete;

    void initialize(VulkanFrameRuntime& runtime,const Block_Registry& blocks,
                    const std::filesystem::path& shaderDirectory,
                    const std::filesystem::path& atlasPng, Config config);
    void recordFrame(VulkanFrameRuntime& runtime,const VulkanFrameRuntime::Frame& frame,
                     const WorldViewParams& view,const GpuFrustum& frustum,
                     bool drawWorld,float vignetteStrength,int fxaa,float grain,const SkyScreenBodies& skyBodies,const std::array<float,4>& clearColor,const UiBatch& ui,std::span<const ItemVertex> items,std::span<const EntityDraw> entities,std::span<const ScenePointLight> lights,uint32_t floraDistance,float chunkFade);
    VulkanGameChunkFeed::UploadSink uploadSink(){return stream_.uploadSink();}
    VulkanGameChunkFeed::EvictSink evictSink(){return stream_.evictSink();}
    VulkanGameChunkFeed::SnapshotLeaseSink snapshotLeaseSink(){return stream_.snapshotLeaseSink();}
    void pumpWorldgen();
    void attachWorld(Chunk_Manager& manager);
    bool flushOwnedWrites(){return true;}
    void detachWorldIdle(bool destroyingStream=false);
    bool minimapTile(int dim,int x,int z,std::array<uint32_t,64>& out){return minimap_.tile(stream_,dim,x,z,out);}
    bool minimapCaveTile(int dim,int x,int z,int y,std::array<uint32_t,64>& out){return minimap_.caveTile(stream_,dim,x,z,y,out);}
    uint32_t cpuMirrorCapacity() const {return residentCapacity();}
    void shutdown()noexcept; // AFTER Game callbacks detached and GPU idle
    const auto& entityStats() const noexcept {return entityPipeline_.stats();}
    const auto& itemStats() const noexcept {return itemPipeline_.stats();}
    bool compactDraws() const {return compactDraws_;}
    uint32_t residentCapacity() const { return stream_.plan().capacity(); }
    size_t pendingUploads() const { return stream_.plan().pendingCount(); }
    const auto& uploadStats() const {return stream_.uploadStats();}
    uint64_t denseVoxelBytes() const {return stream_.denseVoxelBytes();}
    uint64_t voxelAllocatedBytes() const {return stream_.voxelAllocatedBytes();}
    size_t boundaryPayloadBytes() const {return stream_.plan().boundaryPayloadBytes();}
    uint64_t meshArenaBytes() const {return meshing_.opaqueFaceBytes()+meshing_.miscQuadBytes();}
    double streamRecordCpuMs() const noexcept {return streamRecordCpuMs_;}
    uint32_t streamUploadLimit() const noexcept {return streamUploadLimit_;}
    uint64_t voxelGrowthCount() const {return stream_.voxelGrowthCount();}
    uint64_t voxelShrinkCount() const {return stream_.voxelShrinkCount();}
    uint64_t voxelAdmissionMisses() const {return stream_.voxelAdmissionMisses();}
    size_t pendingMeshes() const {return meshing_.pendingCount();}
    size_t inFlightMeshes() const {return meshing_.inFlightCount();}
    uint32_t residentCount() const {return stream_.liveSlotCount();}
    uint32_t workBudget() const {return workBudget_.budget();}
    double lastMeshGpuMs() const {return workBudget_.lastMs();}
    // Completed frame: total, cull, alpha, Hi-Z; -1 if timestamps unsupported.
    const std::array<double,4>& gpuTimes() const {return gpuTimes_;}
    bool reusedMiscCommands() const {return reusedMisc_;}
    bool reusedOpaqueCommands() const {return reusedMisc_ && opaqueCacheEnabled_;}
    const std::array<uint8_t,65536>& meshKinds() const { return meshKinds_; }
    const GpuMeshTransactions::Stats& stats()const{return meshing_.stats();}

private:
    struct FrameIndirect {
        VulkanDeviceBuffer opaque, misc, opaqueCount, miscCount;
        VulkanGpuCuller opaqueCuller, miscCuller;
    };
    void createGraphics(VkRenderPass renderPass);
    void createHiZ();
    void recordIndirect(VkCommandBuffer cmd,VkBuffer buffer,uint32_t count,VkBuffer countBuffer=VK_NULL_HANDLE)const;
    std::vector<uint32_t> shader(const char* name)const;
    VulkanFrameRuntime* runtime_=nullptr;
    std::filesystem::path shaderDirectory_;
    VkDevice device_=VK_NULL_HANDLE;
    VulkanParallelPass parallelPass_;
    bool parallelDrawLogged_=false;
    VulkanChunkStreamGpu stream_;
    VulkanMinimap minimap_;
    VulkanMaterialTables materials_;
    VulkanBlockAtlas atlas_;
    VulkanUiPipeline uiPipeline_;
    VulkanVignettePipeline vignettePipeline_;
    VulkanSkyPipeline skyPipeline_;
    VulkanPostPipeline postPipeline_;
    bool postUnavailable_=false,postLogged_=false;
    VulkanItemPipeline itemPipeline_;
    VulkanEntityPipeline entityPipeline_;
    VulkanChunkMeshing meshing_;
    VulkanMiscPipeline miscPipeline_;
    VulkanOpaqueMaterialPipeline opaquePipeline_;
    VulkanSceneLights sceneLights_;
    std::array<FrameIndirect,VulkanFrameRuntime::kFramesInFlight> indirect_{};
    VulkanHiZ hiz_;
    VulkanAlphaSort alphaSort_;
    std::array<VulkanCullerBuffers,VulkanFrameRuntime::kFramesInFlight> hizBuffers_{};
    VkDescriptorSet atlasSet_=VK_NULL_HANDLE;
    uint64_t pipelineSwapchainGeneration_=0;
    std::array<uint8_t,65536> meshKinds_{};
    double streamRecordCpuMs_=0.0;
    uint32_t streamUploadLimit_=0;
    MeshWorkBudget workBudget_;
    VkQueryPool meshQueries_=VK_NULL_HANDLE;
    uint32_t timestampBits_=0;
    double timestampNs_=0;
    std::array<uint32_t,VulkanFrameRuntime::kFramesInFlight> timestampWork_{};
    std::array<bool,VulkanFrameRuntime::kFramesInFlight> timestampCount_{};
    static constexpr uint32_t kQueriesPerFrame=10;
    std::array<uint32_t,VulkanFrameRuntime::kFramesInFlight> timestampFlags_{};
    std::array<double,4> gpuTimes_{{-1,-1,-1,-1}};
    std::array<StaticDrawCache,VulkanFrameRuntime::kFramesInFlight> miscCache_{};
    uint64_t drawRevision_=0;
    bool reusedMisc_=false,opaqueCacheEnabled_=true;
    uint32_t maxIndirectCount_=1,hizMinResidents_=256;
    bool compactDraws_=false, multiDraw_=false,initialUploadsRecorded_=false,staticStagingReleased_=false;
    uint32_t uploadFrameSlot_=UINT32_MAX;
};

} // namespace OptiCraft::Vulkan
