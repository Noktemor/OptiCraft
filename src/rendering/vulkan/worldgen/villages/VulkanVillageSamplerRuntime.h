#pragma once
#include "rendering/vulkan/worldgen/villages/VulkanVillageTileRuntime.h"
#include "world/generation/Gpu_Village_Terrain_Bridge.h"
#include <vulkan/vulkan.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <span>

namespace OptiCraft::Vulkan {
// Stage168: record the REAL site/layout sampling compute pipelines against a
// Stage167 immutable, fence-leased resident tile snapshot. Not a CPU sampler.
// GPU query/resolve and compact dispatches are owned by the next stage.
// One recording per pass per reader lease: descriptor sets must not be updated
// while a command buffer which references them is executable or in flight.
class VulkanVillageSamplerRuntime final {
public:
    // The caller owns these SSBOs through the *reader fence*; status must also
    // have VK_BUFFER_USAGE_TRANSFER_DST_BIT (cleared by vkCmdFillBuffer).
    // Status flags are GPU output: 1=site missing, 2=layout missing. Do not
    // admit any village output until the read fence and status certification.
    struct Buffer {
        VkBuffer handle=VK_NULL_HANDLE;
        VkDeviceSize offset=0,bytes=0; // bytes available FROM offset
    };
    struct SiteBuffers {
        Buffer queries,candidates,responses,status;
    };
    struct LayoutBuffers {
        Buffer queries,heights,status;
    };
    VulkanVillageSamplerRuntime()=default;
    ~VulkanVillageSamplerRuntime(){shutdown();}
    VulkanVillageSamplerRuntime(const VulkanVillageSamplerRuntime&)=delete;
    VulkanVillageSamplerRuntime& operator=(const VulkanVillageSamplerRuntime&)=delete;
    void initialize(VkPhysicalDevice physical,VkDevice device,const std::filesystem::path& shaderDir);
    void beginLease(const VulkanVillageTileRuntime::ReaderView& view) noexcept;
    // Called only once the exact reader fence completed or an unsubmitted
    // reader was cancelled. NEVER reuse sets while the GPU might read them.
    void endLease(uint64_t epoch) noexcept;
    bool recordSites(VkCommandBuffer cmd,const VulkanVillageTileRuntime::ReaderView& view,
                     uint32_t cellCount,const SiteBuffers& buffers) noexcept;
    bool recordLayout(VkCommandBuffer cmd,const VulkanVillageTileRuntime::ReaderView& view,
                      uint32_t siteCount,const LayoutBuffers& buffers) noexcept;
    // Stage163 GPU-only compact -> indirect layout launch. DispatchPair has
    // query at offset 0 and resolve at offset 12; this sampler consumes the
    // QUERY command, x=8, y=GPU accepted count, z=1. No CPU readback.
    // The push constant uses max_sites (1024), while indirect y is the exact
    // active count. Buffers must be allocated for the full max_sites bound.
    bool recordLayoutIndirect(VkCommandBuffer cmd,const VulkanVillageTileRuntime::ReaderView& view,
                              const LayoutBuffers& buffers,VkBuffer indirectCommands,
                              VkDeviceSize queryCommandOffset=0,uint32_t capacity=Gpu_Village_Layout::max_sites) noexcept;
    bool ready()const noexcept{return device_ && pipeline_[0] && pipeline_[1];}
    bool leaseReady(const VulkanVillageTileRuntime::ReaderView& v)const noexcept {
        return validView(v) && !sitesRecorded_ && !layoutRecorded_;
    }
    void shutdown()noexcept; // caller waited for every reader fence
private:
    bool valid(Buffer buffer,VkDeviceSize need)const noexcept;
    bool recordLayoutImpl(VkCommandBuffer cmd,const VulkanVillageTileRuntime::ReaderView& view,
                          uint32_t count,const LayoutBuffers& buffers,VkBuffer indirect,
                          VkDeviceSize indirectOffset) noexcept;
    bool validView(const VulkanVillageTileRuntime::ReaderView& view)const noexcept;
    void bind(uint32_t pass,VkCommandBuffer cmd,
              std::span<const VkDescriptorBufferInfo> buffers,
              const Gpu_Village_Terrain_Bridge::SamplePush& push,
              uint32_t groupsX,uint32_t groupsY,VkBuffer indirect=VK_NULL_HANDLE,
              VkDeviceSize indirectOffset=0)noexcept;
    VkDevice device_=VK_NULL_HANDLE;
    VkDeviceSize alignment_=1,storageRange_=0;
    std::array<VkDescriptorSetLayout,2> layout_{};
    std::array<VkDescriptorSet,2> sets_{};
    std::array<VkPipelineLayout,2> pipelineLayout_{};
    std::array<VkPipeline,2> pipeline_{};
    VkDescriptorPool pool_=VK_NULL_HANDLE;
    uint64_t activeEpoch_=0;
    VulkanVillageTileRuntime::ReaderView heldView_{};
    bool sitesRecorded_=false,layoutRecorded_=false;
    Buffer status_{};
};
}
