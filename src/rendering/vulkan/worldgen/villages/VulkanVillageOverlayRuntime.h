#pragma once
#include "rendering/vulkan/worldgen/villages/VulkanVillageExecutionRuntime.h"
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include "world/generation/Gpu_Village_Overlay_Catalog.h"
#include <array>
#include <filesystem>

namespace OptiCraft::Vulkan {
// Stage176: optional GPU-only raster of an already fence-certified village
// result into a fresh, privately owned chunk snapshot. Does NOT mutate the
// original/certified chunk and never publishes changes to gameplay by itself.
// Owner must submit/retire on the SAME VkQueue and exact VkFence as Worldgen.
class VulkanVillageOverlayRuntime final {
public:
    struct Certificate {
        uint64_t epoch=0;
        uint32_t selected=0,sites=0,source_commands=0,flags=0;
        uint32_t changed_words=0,first_changed_word=UINT32_MAX;
        uint32_t block_words=0,metadata_words=0;
        uint32_t mismatch_words=0,first_mismatch_word=UINT32_MAX;
        uint32_t mismatch_blocks=0,mismatch_metadata=0;
        // Conservative dirty footprint from Stage187 GPU parity pass.
        uint32_t dirty_faces=0,changed_block_ids=0,changed_meta_bytes=0,changed_y_layers=0;
        uint32_t light_halo_faces=0;
        bool command_valid=false,has_cpu_reference=false,matches_cpu=false;
        bool valid=false;
    };
    VulkanVillageOverlayRuntime()=default;
    ~VulkanVillageOverlayRuntime(){shutdown();}
    VulkanVillageOverlayRuntime(const VulkanVillageOverlayRuntime&)=delete;
    VulkanVillageOverlayRuntime& operator=(const VulkanVillageOverlayRuntime&)=delete;
    void initialize(VkPhysicalDevice,VkDevice,const std::filesystem::path&,
                    const Gpu_Village_Overlay_Catalog::Pack&);
    bool ready()const noexcept {return device_&&pass_[0].pipeline&&pass_[1].pipeline&&pass_[2].pipeline&&pass_[3].pipeline;}
    // Source snapshot must have TRANSFER_SRC + STORAGE usage (GPU audit).
    // Destination must be a
    // distinct 98304-byte buffer with STORAGE + TRANSFER_DST usage, unleased.
    // CPU expected must be an independent finalized reference for this chunk.
    // NULL expected allows delta-only diagnostics, NEVER a valid parity cert.
    // The target stays unpublished until `completed` returns a valid cert.
    bool record(VkCommandBuffer,const VulkanVillageExecutionRuntime::Output&,
                const VulkanVillageExecutionRuntime::Certificate&,
                int32_t chunkX,int32_t chunkY,int32_t chunkZ,
                VkBuffer sourceSnapshot,VkBuffer targetSnapshot,
                VkBuffer cpuExpectedSnapshot=VK_NULL_HANDLE) noexcept;
    bool submitted(uint64_t epoch)noexcept;
    Certificate completed(uint64_t epoch)noexcept; // exact fence must signal
    bool cancel(uint64_t epoch)noexcept; // not submitted
    bool inFlight()const noexcept{return inFlight_;}
    void shutdown()noexcept;
private:
    struct Pass {VkDescriptorSetLayout layout=VK_NULL_HANDLE;VkDescriptorSet set=VK_NULL_HANDLE;
        VkPipelineLayout pipelineLayout=VK_NULL_HANDLE;VkPipeline pipeline=VK_NULL_HANDLE;};
    struct Push {int32_t x,y,z;uint32_t capacity;};
    std::array<Pass,4> pass_{};
    VkDevice device_=VK_NULL_HANDLE;
    VkDescriptorPool pool_=VK_NULL_HANDLE;
    VulkanDeviceBuffer catalog_,indices_,filter_,tileBins_,changes_,readback_;
    VulkanDeviceBuffer differences_,differenceReadback_;
    uint64_t epoch_=0;
    bool recorded_=false,inFlight_=false,hasCpuReference_=false;
    uint32_t sourceSites_=0,sourceCommands_=0;
};
}
