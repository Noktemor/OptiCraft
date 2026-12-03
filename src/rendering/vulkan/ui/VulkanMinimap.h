#pragma once
#include "rendering/vulkan/streaming/VulkanChunkStreamGpu.h"
#include <array>
#include <deque>
#include <span>
#include <unordered_map>
namespace OptiCraft::Vulkan {
// Compact, independent surface summaries: never consume promotion readbacks.
// Frame-slot fences retire 256 bytes per section; no worldgen or synchronous waits.
class VulkanMinimap {
public:
    ~VulkanMinimap(){shutdown();}
    void initialize(VkPhysicalDevice physical,VkDevice device,std::span<const uint32_t> shader,std::span<const uint32_t> visibility);
    void shutdown() noexcept;
    void resetIdle();
    bool tile(const VulkanChunkStreamGpu& stream,int dimension,int cx,int cz,std::array<uint32_t,64>& out);
    bool caveTile(const VulkanChunkStreamGpu& stream,int dimension,int cx,int cz,int y,std::array<uint32_t,64>& out);
    void record(VulkanChunkStreamGpu& stream,VkCommandBuffer cmd,uint32_t frameSlot);
private:
    static constexpr uint32_t jobsPerFrame=2;
    struct Job {StreamResident source;int top=31,bottom=0;bool cave=false,wall=false;};
    struct Summary {Job job;std::array<uint32_t,64> cells{};};
    struct Frame {VulkanDeviceBuffer output;VkDescriptorSet set=VK_NULL_HANDLE;std::vector<Job> jobs;};
    VkDevice device_=VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout_=VK_NULL_HANDLE;
    VkDescriptorPool pool_=VK_NULL_HANDLE;
    VkPipelineLayout layout_=VK_NULL_HANDLE;
    VkPipeline pipeline_=VK_NULL_HANDLE;
    VulkanDeviceBuffer visibility_;
    std::array<Frame,VulkanChunkStreamGpu::kFrameSlots> frames_{};
    std::unordered_map<uint32_t,Summary> summaries_; // bounded by logical resident slots
    std::unordered_map<uint32_t,Summary> caveSummaries_;
    std::deque<Job> pending_;
    static bool sameJob(const Job& a,const Job& b);
    void enqueue(const Job& job);
    static bool same(const StreamResident& a,const StreamResident& b);
};
}
