#pragma once
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include "world/generation/Gpu_Climate_Data.h"
#include "world/generation/Ridge_Height_Ticket.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace OptiCraft::Vulkan {
// Transient height-only accelerator. The CPU remains world authority. Results
// are candidates until the consumer validates the exact seed/epoch and the
// chosen GPU arithmetic contract. No chunk slots, block IDs or saves here.
// One instance owns one independent dispatch/readback lane; caller owns the
// queue, command buffer and exact successful-submission fence.
class VulkanRidgeHeightBatch {
public:
    static constexpr uint32_t maxPoints=Worldgen_Ridge::kHeightMaxPoints;
    using Seeds=Worldgen_Ridge::Seeds;
    using Request=Worldgen_Ridge::Height_Ticket;
    using Result=Worldgen_Ridge::Height_Result;
    static Seeds deriveSeeds(const Gpu_Climate_Tables&)noexcept;
    VulkanRidgeHeightBatch()=default;
    ~VulkanRidgeHeightBatch(){shutdown();}
    VulkanRidgeHeightBatch(const VulkanRidgeHeightBatch&)=delete;
    VulkanRidgeHeightBatch& operator=(const VulkanRidgeHeightBatch&)=delete;
    void initialize(VkPhysicalDevice,VkDevice,const std::filesystem::path& spv,VkPipelineCache=VK_NULL_HANDLE,bool strictRequested=false);
    static bool supportsStrictFloat32(VkPhysicalDevice) noexcept;
    bool strictFloat32()const noexcept{return strictFloat32_;}
    bool record(VkCommandBuffer,const Request&); // false without recording on invalid/busy
    // Only exact submission fence success. Not-ready returns no data and does
    // not mutate the lane. Device loss/errors propagate to the owning backend.
    void submitted(VkFence); // only after successful queue submit
    bool tryComplete(Result&);
    // After command buffer discarded without submitting, or after real GPU idle.
    void retire()noexcept{busy_=false;fence_=VK_NULL_HANDLE;}
    void shutdown()noexcept; // caller has retired all GPU references
    bool busy()const noexcept{return busy_;}
private:
    VkDevice device_=VK_NULL_HANDLE;
    VkDescriptorSetLayout layout_=VK_NULL_HANDLE;
    VkDescriptorPool pool_=VK_NULL_HANDLE;
    VkDescriptorSet set_=VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_=VK_NULL_HANDLE;
    VkPipeline pipeline_=VK_NULL_HANDLE;
    VulkanDeviceBuffer seeds_,heights_;
    Request request_{};
    VkFence fence_=VK_NULL_HANDLE;
    bool busy_=false,strictFloat32_=false;
};
}
