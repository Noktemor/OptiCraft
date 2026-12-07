#pragma once
#include "world/dimensions/Dimension.h"
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include "rendering/vulkan/worldgen/VulkanColumnMaterialRuntime.h"
#include "world/generation/Gpu_Climate_Data.h"
#include "world/generation/Gpu_Cave_Data.h"
#include "world/generation/Gpu_Fp32_Material.h"
#include <array>
#include <filesystem>
#include <span>
#include <functional>
namespace OptiCraft::Vulkan {
// GPU regional producers. Upload only immutable seed tables, never regional
// heights, drainage graphs or cave stamps. Caller owns submission and fence.
// Output leases last until the next record/shutdown, after all readers retire.
class VulkanRegionalWorldgen {
public:
    ~VulkanRegionalWorldgen(){shutdown();}
    VulkanRegionalWorldgen()=default;
    VulkanRegionalWorldgen(const VulkanRegionalWorldgen&)=delete;
    VulkanRegionalWorldgen& operator=(const VulkanRegionalWorldgen&)=delete;
    void initialize(VkPhysicalDevice,VkDevice,const std::filesystem::path&,
                    const Gpu_Climate_Tables&,const Gpu_Noise_Tables& caveNoise,
                    const Gpu_Cave_Dispatch::Tables& cave2D);
    void configure(const Dimension_Info& d,uint32_t biome){if(d.id!=dimension_.id||biome!=biome_)invalidateRegionCache();dimension_=d;biome_=biome;}
    void setDecorationInterval(int low,int high)noexcept{decorMinY_=low;decorMaxY_=high;}
    bool record(VkCommandBuffer&,int regionX,int regionZ,int chunkX,int chunkZ,
                uint32_t caveSeed,int sea,int minY,int maxY,uint32_t worldSeed=0);
    // Append packing and material generation to the SAME command buffer as
    // record(). Only seed tables and Y indices come from the caller. On false,
    // discard the command buffer and retire both recorders before retrying.
    bool recordBase(VkCommandBuffer&,VulkanColumnMaterialRuntime&,
                    std::span<const int32_t> levels,const std::array<uint32_t,10>& ids,
                    uint32_t water,uint32_t floor,uint64_t oreNodes,
                    const VulkanColumnMaterialRuntime::Sources& oreTables);
    // Optional queue owner splits long recordings without reading procedural
    // data back. Every returned primary is already begun on the SAME queue.
    // All previous primaries must stay alive through the final fence.
    void setSubmissionBoundary(std::function<VkCommandBuffer(VkCommandBuffer)> boundary){boundary_=std::move(boundary);}
    // Optional production scheduler metadata. These are GPU-computed control
    // words only; no block, height or river data crosses the host.
    struct SegmentPolicy {int region=-1;int flood=-1;bool plan=false;bool neighborCopy=false;uint32_t repeats=1;};
    void enableSegmentPolicies() noexcept {policies_=true;}
    void enableReusableFloodSegments() noexcept {reusableFlood_=true;}
    SegmentPolicy segmentPolicy() const noexcept {return policy_;}
    std::array<uint32_t,81> readProbePlan() const {std::array<uint32_t,81> out{};buffers_[PlanReadback].read(0,out.data(),sizeof(out));return out;}
    std::array<uint32_t,2> readFloodProgress() const {std::array<uint32_t,2> out{};buffers_[FloodProgress].read(0,out.data(),sizeof(out));return out;}
    // Only after the exact submission fence: validates producer status.
    bool complete();
    std::array<uint32_t,15> completionStatus() const {std::array<uint32_t,15> result{};buffers_[Readback].read(0,result.data(),60);return result;}
    void retire() noexcept {if(busy_&&!ready_)cached_=false;pendingSave_=-1;busy_=false;ready_=false;pendingCommand_=VK_NULL_HANDLE;}
    struct RegionCacheStats {uint64_t activeHits=0,restores=0,builds=0,saves=0,evictions=0,allocationMisses=0,atlasReusedSamples=0;};
    RegionCacheStats regionCacheStats() const noexcept {return cacheStats_;}
    void shutdown() noexcept;
    bool ready() const noexcept {return ready_;}
    VkBuffer riverGraph()const noexcept{return buffers_[Graph].buffer();}
    VkBuffer riverProfiles()const noexcept{return buffers_[Profiles].buffer();}
    VkBuffer caveStamps()const noexcept{return buffers_[Stamps].buffer();}
    VkBuffer caveStatus()const noexcept{return buffers_[CaveState].buffer();}
    VkBuffer heightAtlas()const noexcept{return buffers_[Atlas].buffer();}
    VkBuffer villageCommands()const noexcept{return buffers_[VOutput].buffer();}
    static constexpr uint32_t villageWords=20+1908*4;
    VkBuffer skyDecorRecords()const noexcept{return buffers_[SkyDecorRecords].buffer();}
    VkBuffer oceanRecords()const noexcept{return buffers_[OceanRecords].buffer();}
    VkBuffer floraRecords()const noexcept{return buffers_[FloraRecords].buffer();}
    VkBuffer layers()const noexcept{return buffers_[Layers].buffer();}
    VkBuffer groundTreeRecords()const noexcept{return buffers_[GroundRecords].buffer();}
    VkBuffer glowwoodRecords()const noexcept{return buffers_[GlowRecords].buffer();}
    VkBuffer decorationScene()const noexcept{return buffers_[SceneRecords].buffer();}
    VkBuffer decorationColumns()const noexcept{return buffers_[DecorColumns].buffer();}
    VkBuffer decorationRivers()const noexcept{return buffers_[DecorRivers].buffer();}
    VkBuffer decorationCaveKinds()const noexcept{return buffers_[DecorKinds].buffer();}
    VkBuffer caveKinds()const noexcept{return buffers_[Kinds].buffer();}
    uint32_t stampCount()const noexcept{return stampCount_;}
private:
    enum Buffer {CP,CG,CL,NP,NG,NN,NS,Coarse,Height,Horizontal,Smooth,Cells,Scratch,Basins,FloodState,Graph,River,Profiles,Atlas,Stamps,CaveState,Readback,C2P,C2G,C2L,CaveHeights,Masks,Kinds,Dispatch,Raw,Terrain,Layers,SkyRanges,SkyLevels,FloraRecords,VCells,VCandidates,VQueries,VResponses,VSites,VIndirect,VLayoutQueries,VLayoutHeights,VLayoutResults,VOutput,VStatus,SavedGraph,SavedRiver,SavedFlood,SavedHeight,OceanRecords,SkyDecorRecords,DecorStamps,DecorState,DecorHeights,DecorMasks,DecorKinds,DecorDispatch,DecorColumns,DecorRivers,GroundRecords,GlowRecords,SceneRecords,PlanReadback,FloodProgress,Count};
    struct Pass {VkDescriptorSetLayout setLayout{};VkDescriptorSet set{};VkPipelineLayout layout{};VkPipeline pipeline{};};
    std::array<VulkanDeviceBuffer,Count> buffers_;
    std::array<Pass,35> passes_{};
    VkPhysicalDevice physical_{};VkDevice device_{};VkDescriptorPool pool_{};
    VkCommandBuffer pendingCommand_{};int chunkX_=0,chunkZ_=0;uint32_t worldSeed_=0;
    using RegionKey=std::array<int,5>;
    RegionKey cachedKey_{},pendingKey_{};bool cached_=false;
    uint32_t cachedSeed_=0;
    // Six lazy device-local archives plus the active region. Only certified
    // results enter the cache; slot contents are never exposed to the CPU.
    struct RegionArchive {VulkanDeviceBuffer data;RegionKey key{};uint32_t seed=0;uint64_t touch=0;bool valid=false;};
    std::array<RegionArchive,6> archives_{};
    static constexpr std::array<Buffer,6> archiveBuffers_{Height,Graph,River,FloodState,Profiles,Atlas};
    uint64_t cacheClock_=0;
    RegionCacheStats cacheStats_{};
    int pendingSave_=-1;
    void invalidateRegionCache() noexcept;
    int findRegionArchive(const RegionKey&,uint32_t) const noexcept;
    void archiveCopy(VkCommandBuffer&,RegionArchive&,bool save);
    void preserveActiveRegion(VkCommandBuffer&,int exclude);
    void recordHeightAtlas(VkCommandBuffer&,int,int,int,int,uint32_t);
    bool busy_=false,ready_=false;uint32_t stampCount_=0;
    void makePass(size_t,const std::filesystem::path&,const char*,uint32_t,uint32_t,uint32_t);
    void bind(size_t,uint32_t,std::initializer_list<Buffer>);
    std::function<VkCommandBuffer(VkCommandBuffer)> boundary_;
    Dimension_Info dimension_{};uint32_t biome_=0;
    uint32_t dispatches_=0;int decorMinY_=-256,decorMaxY_=1024;
    bool policies_=false,reusableFlood_=false;
    SegmentPolicy policy_{};
    void flushSegment(VkCommandBuffer&);
    void split(VkCommandBuffer&);
    void run(VkCommandBuffer&,size_t,uint32_t,const void*,uint32_t,uint32_t groupsY=1);
    void runIndirect(VkCommandBuffer&,size_t,uint32_t,const void*,uint32_t);
    void recordVillages(VkCommandBuffer&,int,int,int,int,uint32_t,int,int,int);
};
}
