#pragma once
#include "rendering/vulkan/VulkanFrameRuntime.h"
#include <array>
#include <span>
#include <cstdint>

namespace OptiCraft::Vulkan {
// One procedural full-screen triangle before opaque terrain; fragments outside
// the projected solar/lunar discs are discarded. Terrain draws over sky bodies.
struct alignas(16) SkyScreenBodies {
    std::array<float,4> sun{};  // NDC center xy, projected ellipse radius xy
    std::array<float,4> moon{};
    std::array<float,4> phases{}; // sun horizon, sun darkness, moon horizon, moon illumination
    std::array<float,4> extra{};  // x moon darkness
};
static_assert(sizeof(SkyScreenBodies)==64);
class VulkanSkyPipeline {
public:
    ~VulkanSkyPipeline(){shutdown();}
    void initialize(VkDevice,VkRenderPass,std::span<const uint32_t> vert,std::span<const uint32_t> frag);
    void recreate(VkRenderPass,std::span<const uint32_t> vert,std::span<const uint32_t> frag);
    void draw(const VulkanFrameRuntime::Frame&,const SkyScreenBodies&)const;
    void shutdown() noexcept;
private:
    VkDevice device_=VK_NULL_HANDLE;
    VkPipelineLayout layout_=VK_NULL_HANDLE;
    VkPipeline pipeline_=VK_NULL_HANDLE;
};
}
