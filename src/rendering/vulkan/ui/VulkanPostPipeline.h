#pragma once
#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#include <array>
#include <span>

namespace OptiCraft::Vulkan {
class VulkanPostPipeline {
public:
    ~VulkanPostPipeline(){shutdown();}
    void initialize(VulkanFrameRuntime&,std::span<const uint32_t> vert,std::span<const uint32_t> frag);
    void recreate(VkRenderPass,std::span<const uint32_t> vert,std::span<const uint32_t> frag);
    bool ready() const noexcept{return pipeline_!=VK_NULL_HANDLE;}
    void prepare(VulkanFrameRuntime&,const VulkanFrameRuntime::Frame&);
    void copy(VulkanFrameRuntime&,const VulkanFrameRuntime::Frame&);
    void draw(const VulkanFrameRuntime&,const VulkanFrameRuntime::Frame&,int mode,float grain,float time) const;
    void shutdown() noexcept;
private:
    struct Slot {
        VkImage image{};
        VkImageView view{};
        VkDeviceMemory memory{};
        VkDescriptorSet set{};
        VkExtent2D extent{};
        VkFormat format=VK_FORMAT_UNDEFINED;
        bool populated=false;
    };
    void clearImage(Slot&) noexcept;
    VkDevice device_{};
    VkDescriptorSetLayout setLayout_{};
    VkDescriptorPool pool_{};
    VkSampler sampler_{};
    VkPipelineLayout layout_{};
    VkPipeline pipeline_{};
    std::array<Slot,VulkanFrameRuntime::kFramesInFlight> frames_;
};
}
