#pragma once
#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#include "rendering/vulkan/resources/VulkanBlockAtlas.h"
#include <array>
#include <span>
#include <cstdint>

namespace OptiCraft::Vulkan {
// One textured full-screen triangle before opaque terrain. Twilight overlay
// and projected solar/lunar discs share a pass; terrain draws over them.
struct alignas(16) SkyScreenBodies {
    std::array<float,4> sun{};  // NDC center xy, projected ellipse radius xy
    std::array<float,4> moon{};
    std::array<float,4> phases{}; // sun horizon, sun darkness, moon horizon, moon illumination
    std::array<float,4> extra{};  // x moon darkness, y daylight flag + fractional flash mix, z night blend, w cloudiness
    std::array<float,4> rayCenter{}, rayX{}, rayY{}, sunDirection{};
};
static_assert(sizeof(SkyScreenBodies)==128);
class VulkanSkyPipeline {
public:
    ~VulkanSkyPipeline(){shutdown();}
    void initialize(VkPhysicalDevice,VkDevice,VkRenderPass,std::span<const uint32_t> vert,std::span<const uint32_t> frag);
    void recreate(VkRenderPass,std::span<const uint32_t> vert,std::span<const uint32_t> frag);
    VkDescriptorImageInfo cloudMask()const noexcept{
        return {textures_[2].sampler(),textures_[2].view(),VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    }
    void recordUpload(VkCommandBuffer);
    void releaseStagingAfterCompletion();
    void draw(const VulkanFrameRuntime::Frame&,const SkyScreenBodies&)const;
    void shutdown() noexcept;
private:
    VkDevice device_=VK_NULL_HANDLE;
    std::array<VulkanBlockAtlas,3> textures_;
    VkDescriptorSetLayout skySetLayout_=VK_NULL_HANDLE;
    VkDescriptorPool skyPool_=VK_NULL_HANDLE;
    VkDescriptorSet skySet_=VK_NULL_HANDLE;
    VkPipelineLayout layout_=VK_NULL_HANDLE;
    VkPipeline pipeline_=VK_NULL_HANDLE;
};
}
