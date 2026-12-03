#pragma once
#include "rendering/vulkan/worldgen/villages/VulkanVillageSamplerRuntime.h"
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include "world/generation/Gpu_Village_Compact.h"
#include "world/generation/Gpu_Village_Layout.h"
#include "world/generation/Gpu_Village_Result_Commands.h"
#include "world/generation/Gpu_Village_Sites.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>

namespace OptiCraft::Vulkan {
// Stage 169/170: one GPU transaction for candidate -> sampling -> rejection ->
// stable compact -> layout query -> sampling -> resolved results.  All middle
// data is GPU-only; host reads 20 certificate bytes ONLY after the reader fence.
// This is a command recorder; the renderer owns submission/fence and decides
// when/if a certified result is allowed to reach the structure overlay.
class VulkanVillageExecutionRuntime final {
public:
    static constexpr uint32_t batch_capacity=128;
    struct Certificate {
        uint64_t epoch=0;
        uint32_t submitted_cells=0,accepted_villages=0,emitted_commands=0;
        uint32_t status_flags=0;
        bool valid=false;
    };
    struct Output {
        VkBuffer compact_sites=VK_NULL_HANDLE;
        VkBuffer layout_results=VK_NULL_HANDLE;
        VkBuffer statistics=VK_NULL_HANDLE;
        VkBuffer ordered_commands=VK_NULL_HANDLE;
        VkBuffer command_summary=VK_NULL_HANDLE;
        VkBuffer site_offsets=VK_NULL_HANDLE;
        uint32_t capacity=0;
        uint64_t epoch=0;
    };
    VulkanVillageExecutionRuntime()=default;
    ~VulkanVillageExecutionRuntime(){shutdown();}
    VulkanVillageExecutionRuntime(const VulkanVillageExecutionRuntime&)=delete;
    VulkanVillageExecutionRuntime& operator=(const VulkanVillageExecutionRuntime&)=delete;
    void initialize(VkPhysicalDevice physical,VkDevice device,const std::filesystem::path& shaders);
    bool record(VkCommandBuffer cmd,const VulkanVillageTileRuntime::ReaderView& view,
                std::span<const Gpu_Village_Sites::Cell> cells,
                VulkanVillageSamplerRuntime& samplers);
    // Called only after a SUCCESSFUL vkQueueSubmit and after that submission's fence.
    bool submitted(uint64_t epoch)noexcept;
    Certificate completed(uint64_t epoch)noexcept;
    bool cancel(uint64_t epoch)noexcept; // only before queue submit
    [[nodiscard]] bool ready()const noexcept{return device_ && pipeline_[0].pipeline && pipeline_[1].pipeline && pipeline_[2].pipeline &&
            pipeline_[3].pipeline && pipeline_[4].pipeline && pipeline_[5].pipeline;}
    [[nodiscard]] bool recorded()const noexcept{return recorded_ && !inFlight_;}
    [[nodiscard]] bool inFlight()const noexcept{return inFlight_;}
    [[nodiscard]] Output output()const noexcept;
    [[nodiscard]] Certificate lastCertificate()const noexcept{return last_;}
    void shutdown()noexcept; // owner has confirmed all fences
private:
    struct Pass {VkDescriptorSetLayout layout=VK_NULL_HANDLE;VkDescriptorSet set=VK_NULL_HANDLE;
                 VkPipelineLayout pipelineLayout=VK_NULL_HANDLE;VkPipeline pipeline=VK_NULL_HANDLE;};
    void bind(uint32_t pass,VkCommandBuffer cmd,uint32_t phase,uint32_t count,
              std::span<const VkDescriptorBufferInfo> buffers);
    void computeBarrier(VkCommandBuffer cmd)const noexcept;
    VkDevice device_=VK_NULL_HANDLE;
    VkPhysicalDevice physical_=VK_NULL_HANDLE;
    VkDescriptorPool pool_=VK_NULL_HANDLE;
    std::array<Pass,6> pipeline_{};
    VulkanDeviceBuffer cells_,candidates_,siteQueries_,siteResponses_,accepted_,compact_,
                       dispatch_,stats_,layoutQueries_,layoutHeights_,layoutResults_,siteCounts_,siteOffsets_,commandStats_,orderedCommands_,status_,
                       certificateReadback_;
    uint64_t epoch_=0;
    uint32_t count_=0;
    bool recorded_=false,inFlight_=false;
    Certificate last_{};
};
}
