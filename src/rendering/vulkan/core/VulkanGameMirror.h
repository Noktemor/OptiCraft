#include "rendering/Item_Tint_Range.h"
#pragma once

#include "rendering/vulkan/rendering/VulkanLiveWorldRenderer.h"
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <memory>

struct GLFWwindow;
class Block_Registry;

namespace OptiCraft::Vulkan {

// Primary Vulkan presentation path. Window owns the borrowed GLFW_NO_API window.
// A hidden legacy GL context remains for the unported game resource classes.
class VulkanGameMirror final {
public:
    VulkanGameMirror() = default;
    ~VulkanGameMirror() { shutdown(); }
    VulkanGameMirror(const VulkanGameMirror&) = delete;
    VulkanGameMirror& operator=(const VulkanGameMirror&) = delete;

    void initialize(GLFWwindow* window,const Block_Registry& registry,
                    std::span<const World_Material_Palette::Tile> palette={});
    void beginGameFrame();
    void setWorld(const glm::mat4& gameOpenGlViewProjection,const glm::vec3& sky,const glm::vec3& eye,float ambient,float fogEnd,const glm::vec3& sunDirection,const std::array<float,4>& heldLight,const glm::vec4& waterFog=glm::vec4(0.f));
    void setMenuClear(const glm::vec3& color);
    void setPostSettings(int aa,float grain) noexcept {fxaa_=aa;grain_=grain;}
    bool supportsPostSettings()const noexcept{return runtime_.supportsSceneCopy();}
    void setVignetteStrength(float strength){vignetteStrength_=strength;}
    void setSkyBodies(const glm::mat4& gameVp,const glm::vec3& eye,
                      const glm::vec3& right,const glm::vec3& up,
                      const glm::vec3& sun,const glm::vec3& moon,
                      float sunDarkness,float moonDarkness,float moonIllumination,
                      float animationTime,float skyBrightness,float cloudiness,float lightning_flash=0.f);
    void setSceneTime(float seconds) noexcept{skyBodies_.sunDirection[3]=seconds;}
    void setFloraDistance(uint32_t chunks) noexcept{floraDistance_=chunks;}
    void setChunkFade(float duration) noexcept{chunkFade_=duration;}
    void setWetSurface(const Wet_Surface::Frame& wet){wet_=wet;}
    void setChestClip(std::span<const glm::ivec4> cells){
        chestCount_=std::min(cells.size(),chestCells_.size());
        std::copy_n(cells.begin(),chestCount_,chestCells_.begin());
    }
    void setSceneLights(std::span<const ScenePointLight> lights){pointLights_.assign(lights.begin(),lights.end());}
    void submitUi(std::span<const UiVertex> vertices,bool blocks){ui_.append(vertices,blocks);}
    template<class Vertex> void submitItems(const std::vector<Vertex>& vertices,std::span<const Wall_Map_Visual::Tile_Ptr> maps={},std::span<const Item_Tint_Range> tints={}){
        wallMapTiles_.assign(maps.begin(),maps.end());
        items_.clear();items_.reserve(vertices.size());
        if(!Item_Tint::valid(tints,vertices.size()))tints={};
        size_t cursor=0,index=0;
        for(const auto& v:vertices)items_.push_back({v.x,v.y,v.z,v.u,v.v,v.nx,v.ny,v.nz,v.light,Item_Tint::at(tints,cursor,index++)});
    }
    template<class Vertex> void submitRain(const std::vector<Vertex>& vertices){
        rain_.clear();rain_.reserve(vertices.size());
        for(const auto& v:vertices)rain_.push_back({v.x,v.y,v.z,v.u,v.v,v.nx,v.ny,v.nz,v.light});
    }
    void submitEntity(EntityDraw&& draw){entities_.push_back(std::move(draw));}
    // Immutable window sample from the platform owner; no GLFW queries here.
    void present(int framebufferWidth, int framebufferHeight, bool closeRequested);
    void submitSurfacePreview(std::shared_ptr<const Chunk_Residency::SurfaceFrame> frame){scene_.setSurfacePreview(std::move(frame));}
    void submitFarSaved(std::shared_ptr<const Chunk_Residency::Far_Saved_Frame> frame){scene_.setFarSaved(std::move(frame));}
    void prewarmFarHorizon(std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> frame){scene_.prewarmFarHorizon(std::move(frame));}
    Chunk_Residency::Far_Loading_Mesh_Sink loadingFarMeshSink(){return scene_.loadingFarMeshSink();}
    bool farPrewarmReady()const noexcept{return scene_.farPrewarmReady();}
    void submitFarHorizon(std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> frame,int nearRadius,const Chunk_Residency::Far_Horizon_Window& window){scene_.setFarHorizon(std::move(frame),nearRadius,window);}
    void attachWorld(Chunk_Manager& manager){scene_.attachWorld(manager);}
    bool flushOwnedWrites(){return scene_.flushOwnedWrites();}
    void detachWorld(bool destroyingStream=false);
    uint32_t cpuMirrorCapacity()const{return scene_.cpuMirrorCapacity();}
    void shutdown() noexcept;
    const std::string& gpuName() const {return runtime_.gpuName();}
    VulkanFrameRuntime& worldgenRuntime() {return runtime_;}
    const auto& entityStats() const noexcept {return scene_.entityStats();}
    const auto& itemStats() const noexcept {return scene_.itemStats();}
    bool compactDraws() const {return scene_.compactDraws();}
    uint32_t residentCapacity() const { return scene_.residentCapacity(); }
    size_t pendingUploads() const { return scene_.pendingUploads(); }
    const auto& uploadStats() const {return scene_.uploadStats();}
    uint64_t denseVoxelBytes() const {return scene_.denseVoxelBytes();}
    uint64_t voxelAllocatedBytes() const {return scene_.voxelAllocatedBytes();}
    size_t boundaryPayloadBytes() const {return scene_.boundaryPayloadBytes();}
    uint64_t meshArenaBytes() const {return scene_.meshArenaBytes();}
    double streamRecordCpuMs() const {return scene_.streamRecordCpuMs();}
    uint32_t streamUploadLimit() const {return scene_.streamUploadLimit();}
    uint64_t voxelGrowthCount() const {return scene_.voxelGrowthCount();}
    uint64_t voxelShrinkCount() const {return scene_.voxelShrinkCount();}
    uint64_t voxelAdmissionMisses() const {return scene_.voxelAdmissionMisses();}
    size_t pendingMeshes() const {return scene_.pendingMeshes();}
    size_t inFlightMeshes() const {return scene_.inFlightMeshes();}
    uint32_t residentCount() const {return scene_.residentCount();}
    uint32_t workBudget() const {return scene_.workBudget();}
    DeviceMemoryUsage deviceMemoryUsage() const {return runtime_.deviceMemoryUsage();}
    double lastMeshGpuMs() const {return scene_.lastMeshGpuMs();}
    const auto& gpuTimes() const {return scene_.gpuTimes();}
    bool reusedMiscCommands() const {return scene_.reusedMiscCommands();}
    bool reusedOpaqueCommands() const {return scene_.reusedOpaqueCommands();}
    bool minimapTile(int dim,int x,int z,std::array<uint32_t,64>& out){return scene_.minimapTile(dim,x,z,out);}
    bool minimapCaveTile(int dim,int x,int z,int y,std::array<uint32_t,64>& out){return scene_.minimapCaveTile(dim,x,z,y,out);}
    void pumpWorldgen(){scene_.pumpWorldgen();}
    uint64_t framesPresented() const {return runtime_.framesPresented();}
    const auto& meshStats() const {return scene_.stats();}
    const auto& meshKinds() const { return scene_.meshKinds(); }

    VulkanGameChunkFeed::UploadSink uploadSink() { return scene_.uploadSink(); }
    VulkanGameChunkFeed::EvictSink evictSink() { return scene_.evictSink(); }
    VulkanGameChunkFeed::SnapshotLeaseSink snapshotLeaseSink() {return scene_.snapshotLeaseSink();}
private:
    GLFWwindow* window_ = nullptr;
    VulkanFrameRuntime runtime_;
    VulkanLiveWorldRenderer scene_;
    uint32_t floraDistance_=0;
    float chunkFade_=0.f;
    UiBatch ui_;
    std::vector<ItemVertex> items_,rain_;
    std::vector<Wall_Map_Visual::Tile_Ptr> wallMapTiles_;
    Wet_Surface::Frame wet_;
    std::array<glm::ivec4,4> chestCells_{};
    size_t chestCount_=0;
    std::vector<EntityDraw> entities_;
    std::vector<ScenePointLight> pointLights_;
    glm::mat4 viewProjection_{1.f};
    WorldViewParams worldView_{};
    std::array<float,4> clear_{0.1f,0.1f,0.1f,1.f};
    bool drawWorld_=false;
    int fxaa_=0;float grain_=0.0f;
    float vignetteStrength_=0.0f;
    SkyScreenBodies skyBodies_{};
};

} // namespace OptiCraft::Vulkan
