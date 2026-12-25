#pragma once
#include "world/chunks/Orgasm_Far_Saved.h"

#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#include "rendering/vulkan/worldgen/VulkanRidgeHeightBatch.h"
#include "world/generation/Ridge_Height_Prefetch.h"
#include "rendering/vulkan/rendering/Far_Cell_Owner_Map.h"
#include <atomic>
#include <optional>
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
#include "world/chunks/Orgasm_Visual_Surface.h"
#include "world/chunks/Orgasm_Far_Horizon.h"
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
        std::span<const World_Material_Palette::Tile> materialPalette{};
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
                     bool drawWorld,float vignetteStrength,int fxaa,float grain,const SkyScreenBodies& skyBodies,const std::array<float,4>& clearColor,const UiBatch& ui,std::span<const ItemVertex> items,std::span<const EntityDraw> entities,std::span<const ScenePointLight> lights,uint32_t floraDistance,float chunkFade,std::span<const ItemVertex> rain={},const Wet_Surface::Frame& wet={},std::span<const glm::ivec4> chestClip={},
                     std::span<const Wall_Map_Visual::Tile_Ptr> wallMaps={});
    VulkanGameChunkFeed::UploadSink uploadSink(){return stream_.uploadSink();}
    VulkanGameChunkFeed::EvictSink evictSink(){return stream_.evictSink();}
    VulkanGameChunkFeed::SnapshotLeaseSink snapshotLeaseSink(){return stream_.snapshotLeaseSink();}
    void pumpWorldgen();
    void attachWorld(Chunk_Manager& manager);
    void ridgeHeightSubmitted(VkFence fence);
    bool flushOwnedWrites(){return true;}
    void setSurfacePreview(std::shared_ptr<const Chunk_Residency::SurfaceFrame> frame){surfacePreview_=std::move(frame);}
    void setFarSaved(std::shared_ptr<const Chunk_Residency::Far_Saved_Frame> frame){farSaved_=std::move(frame);}
    void setFarHorizon(std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> frame,int nearRadius,const Chunk_Residency::Far_Horizon_Window& window);
    void prewarmFarHorizon(std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> frame);
    Chunk_Residency::Far_Loading_Mesh_Sink loadingFarMeshSink();
    bool farPrewarmReady()const noexcept;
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
    void pumpRidgeHeight(const VulkanFrameRuntime::Frame&,bool allowRecord);
    std::atomic<std::shared_ptr<Worldgen_Ridge::Height_Prefetch>> ridgeTarget_;
    std::shared_ptr<Worldgen_Ridge::Height_Prefetch> ridgeMailbox_;
    VulkanRidgeHeightBatch ridgeHeight_;
    std::optional<Worldgen_Ridge::Height_Result> ridgePending_;
    bool ridgeInitialized_=false,ridgeRecorded_=false,ridgeFailed_=false;
    struct FrameIndirect {
        VulkanDeviceBuffer opaque, misc, opaqueCount, miscCount, previewMisc, miscSubmitCount;
        VulkanGpuCuller opaqueCuller, miscCuller;
    };
    bool preferFarTerrain(int x,int z)const noexcept;
    void prepareSurfacePreview(const VulkanFrameRuntime::Frame&,bool drawWorld);
    struct FarMeshData;
    static std::unique_ptr<FarMeshData> buildFarMesh(std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame>,std::stop_token,bool compactSupported,
        std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> previous={},
        std::shared_ptr<const Far_Cell_Owner_Map> previousOwner={});
    void updateFarMesh(bool drawWorld,const DeviceMemoryUsage* budget=nullptr);
    void stashFarMeshRecall(const std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame>& next);
    bool restoreFarMeshRecall(const std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame>& target,const DeviceMemoryUsage* budget);
    void cancelFarMeshWork()noexcept;
    void installFarMesh(std::unique_ptr<FarMeshData>);
    bool adoptLoadingFarMesh(const std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame>&);
    void retireLoadingFarMesh()noexcept;
    void prepareFarHorizon(const VulkanFrameRuntime::Frame&,bool drawWorld,const DeviceMemoryUsage& budget);
    void prepareFarSaved(const VulkanFrameRuntime::Frame&,bool drawWorld,const DeviceMemoryUsage& budget);
    bool farSavedEligible(int x,int y,int z);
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
    VulkanItemPipeline proxyPipeline_;
    VulkanItemPipeline farHorizonPipeline_{false,true,true};
    bool farHorizonEnabled_=false;
    int farNearRadius_=32;
    std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> farHorizon_,preparedFarHorizon_;
    std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> farPrewarmTarget_;
    std::chrono::steady_clock::time_point farPrewarmStart_{};
    FarQuadStorage farHorizonVertices_;
    struct FarDrawBand{ItemDrawRange range;std::array<float,3> lo,hi;};
    std::vector<FarDrawBand> farVoxelBands_;
    std::shared_ptr<const Far_Cell_Owner_Map> farCellOwner_;
    std::vector<uint32_t> farMaskWords_;
    uint32_t farHorizonSourceCount_=0;
    struct FarMeshData {
        std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> source;
        FarQuadStorage vertices;
        size_t indexCount()const noexcept{return vertices.size()*6;}
        std::shared_ptr<const Far_Cell_Owner_Map> cellOwner;
        std::vector<FarDrawBand> bands;
        uint32_t sourceCount=0;
    };
    // Only the CPU result is shared with the coarse-source worker. The
    // renderer keeps all GPU ownership and checks the source identity.
    struct LoadingFarMeshReceipt {
        std::mutex mutex;
        std::atomic<bool> active{true};
        std::unique_ptr<FarMeshData> ready;
    };
    std::shared_ptr<LoadingFarMeshReceipt> loadingFarMesh_;
    std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> farMeshRequested_,farMeshFailed_,proxyFarTerrain_;
    std::mutex farMeshMutex_;
    std::unique_ptr<FarMeshData> farMeshPending_;
    std::chrono::steady_clock::time_point farIntermediateDeadline_{};
    std::atomic<bool> farMeshDone_{false};
    std::jthread farMeshWorker_;
    Chunk_Residency::Far_Horizon_Window farWindow_;
    uint64_t farHorizonRevision_=0,farHorizonSerial_=0;
    struct FarMeshRecall {
        std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> source;
        std::shared_ptr<const Far_Cell_Owner_Map> owner;
        std::vector<FarDrawBand> bands;
        uint64_t revision=0;uint32_t count=0;bool compact=false;
    };
    FarMeshRecall farRecall_;
    VulkanItemPipeline farSavedPipeline_{false,true};
    bool farSavedEnabled_=false;
    std::shared_ptr<const Chunk_Residency::Far_Saved_Frame> farSaved_,preparedFarSaved_;
    uint64_t farSavedFrameMask_=0; // immutable for this frame recording
    std::vector<FarItemQuad> farSavedVertices_;
    std::vector<FarDrawBand> farSavedBands_;
    uint64_t farSavedRevision_=0;
    uint32_t farSavedSourceCount_=0;
    bool proxyEnabled_=false,proxyUsingFarTerrain_=false;
    std::shared_ptr<const Chunk_Residency::SurfaceFrame> surfacePreview_,preparedSurfacePreview_;
    std::vector<ItemVertex> proxyVertices_;
    uint64_t proxyDrawRevision_=UINT64_MAX,proxyVertexRevision_=0;
    VulkanItemPipeline rainPipeline_{true};
    VulkanEntityPipeline entityPipeline_;
    VulkanChunkMeshing meshing_;
    VulkanMiscPipeline miscPipeline_;
    VulkanOpaqueMaterialPipeline opaquePipeline_;
    VulkanSceneLights sceneLights_;
    std::array<FrameIndirect,VulkanFrameRuntime::kFramesInFlight> indirect_{};
    struct TraceReadback {VulkanDeviceBuffer buffer;uint64_t frame=0;};
    std::array<TraceReadback,VulkanFrameRuntime::kFramesInFlight> traceReadback_{};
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
    std::array<uint64_t,VulkanFrameRuntime::kFramesInFlight> timestampFrames_{},timestampPublished_{};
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
