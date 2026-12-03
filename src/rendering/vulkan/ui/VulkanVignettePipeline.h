#pragma once
#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#include <span>
#include <cstdint>

namespace OptiCraft::Vulkan {
// One full-screen black-alpha overlay. Does not sample swapchain or depth;
// runs inside the existing color pass, after world translucency and before HUD.
class VulkanVignettePipeline {
public:
    VulkanVignettePipeline()=default;
    ~VulkanVignettePipeline(){shutdown();}
    VulkanVignettePipeline(const VulkanVignettePipeline&)=delete;
    VulkanVignettePipeline& operator=(const VulkanVignettePipeline&)=delete;
    void initialize(VkDevice device,VkRenderPass pass,
                    std::span<const uint32_t> vertex,std::span<const uint32_t> fragment);
    void recreate(VkRenderPass pass,std::span<const uint32_t> vertex,std::span<const uint32_t> fragment);
    void draw(const VulkanFrameRuntime::Frame& frame,float strength)const;
    void shutdown()noexcept;
private:
    VkDevice device_=VK_NULL_HANDLE;
    VkPipelineLayout layout_=VK_NULL_HANDLE;
    VkPipeline pipeline_=VK_NULL_HANDLE;
};
}
