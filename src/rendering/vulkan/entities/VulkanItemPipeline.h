#pragma once
#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include "rendering/vulkan/rendering/WorldViewParams.h"
#include "rendering/vulkan/entities/ItemQuadIndexPlan.h"
#include "rendering/vulkan/entities/ItemImmutableVersionPool.h"
#include "rendering/vulkan/entities/FarItemQuad.h"
#include "rendering/vulkan/entities/FarQuadIndexPlan.h"
#include <array>
#include <span>
#include <limits>
#include "world/decoration/Wall_Map_Visual.h"
namespace OptiCraft::Vulkan {
struct ItemVertex {float x,y,z,u,v,nx,ny,nz,light;uint32_t pigment=0;};
static_assert(sizeof(ItemVertex)==40);
struct ItemDrawRange {uint32_t first=0,count=0;};
// Dynamic item geometry uses the original gameplay mesh and block atlas.
class VulkanItemPipeline {
public:
    explicit VulkanItemPipeline(bool translucent=false,bool farFormat=false,bool compactAllowed=false):translucent_(translucent),farFormat_(farFormat),compactAllowed_(compactAllowed){}
    ~VulkanItemPipeline(){shutdown();}
    void initialize(VulkanFrameRuntime&,VkDescriptorSetLayout atlasLayout,VkDescriptorSetLayout sceneLightLayout,std::span<const uint32_t> vs,std::span<const uint32_t> fs);
    void initialize(VkPhysicalDevice,VkDevice,VkRenderPass,VkDescriptorSetLayout,VkDescriptorSetLayout,std::span<const uint32_t>,std::span<const uint32_t>);
    void recreate(VkRenderPass,std::span<const uint32_t> vs,std::span<const uint32_t> fs);
    void prepare(const VulkanFrameRuntime::Frame&,std::span<const ItemVertex>,std::span<const Wall_Map_Visual::Tile_Ptr> ={});
    void prepareImmutable(const VulkanFrameRuntime::Frame&,std::span<const ItemVertex>,uint64_t revision);
    // Returns true only when the published shared version owns all geometry.
    bool preparePackedImmutable(const VulkanFrameRuntime::Frame&,std::span<const FarItemQuad>,uint32_t sourceCount,uint64_t revision,const DeviceMemoryUsage* budget=nullptr);
    bool prepareCompactImmutable(const VulkanFrameRuntime::Frame&,const FarQuadStorage&,uint32_t sourceCount,uint64_t revision,const DeviceMemoryUsage* budget=nullptr);
    bool hasPackedRevision(uint64_t revision,uint32_t sourceCount,bool compact)const noexcept;
    bool activatePackedRevision(uint64_t revision,uint32_t sourceCount,bool compact,const DeviceMemoryUsage* budget)noexcept;
    void reclaimPackedIdle(const DeviceMemoryUsage& budget);
    void prepareVisualMask(const VulkanFrameRuntime::Frame&,std::span<const uint32_t>);
    void draw(const VulkanFrameRuntime::Frame&,VkDescriptorSet,const WorldViewParams&,VkDescriptorSet sceneLights)const;
    void drawRanges(const VulkanFrameRuntime::Frame&,VkDescriptorSet,const WorldViewParams&,VkDescriptorSet sceneLights,std::span<const ItemDrawRange>)const;
    void shutdown()noexcept;
    struct Stats {uint64_t sourceBytes=0,uploadBytes=0;bool indexed=false;};
    const Stats& stats()const noexcept{return stats_;}
    bool compactSupported()const noexcept{return compactPipeline_!=VK_NULL_HANDLE;}
private:
    Stats stats_{};
    bool translucent_=false,farFormat_=false,compactAllowed_=false;
    VkDevice device_=VK_NULL_HANDLE;
    VkPhysicalDevice physical_=VK_NULL_HANDLE;
    VkPipelineLayout layout_=VK_NULL_HANDLE;
    VkPipeline pipeline_=VK_NULL_HANDLE,compactPipeline_=VK_NULL_HANDLE;
    VkDescriptorSetLayout mapLayout_=VK_NULL_HANDLE;
    VkDescriptorPool mapPool_=VK_NULL_HANDLE;
    struct ItemFrame {
        VulkanDeviceBuffer vertices,indices,mapPixels;
        Wall_Map_Visual::Upload_Slots mapUploads;
        VkDescriptorSet mapSet=VK_NULL_HANDLE;
        uint32_t count=0;
        bool indexed=false,compact=false;
        uint64_t immutableRevision=UINT64_MAX;
    };
    VulkanDeviceBuffer farQuadIndices_;
    struct PackedMesh {
        VulkanDeviceBuffer vertices;
        uint64_t revision=UINT64_MAX;uint32_t count=0;bool indexed=false,compact=false;
    };
    ItemImmutableVersionPool<PackedMesh,VulkanFrameRuntime::kFramesInFlight> packedVersions_;
    std::array<ItemFrame,VulkanFrameRuntime::kFramesInFlight> buffers_{};
    ItemQuadIndexPlan<ItemVertex> scratch_;
    bool prepareFarImmutable(const VulkanFrameRuntime::Frame&,std::span<const std::byte>,size_t,bool,uint32_t,uint64_t,const DeviceMemoryUsage*,std::span<const std::span<const std::byte>> segments={});
};
}
