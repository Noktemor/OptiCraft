#pragma once
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include "world/generation/Gpu_Village_Tile_Submissions.h"
#include <cstdint>
#include <filesystem>
#include <optional>

namespace OptiCraft::Vulkan {
// Stage166 optional Vulkan tile producer. No CPU terrain/river data transfer:
// consumes the actual worldgen_terrain + worldgen_river_column_resolve GPU
// scratch and packs it into a persistent device-local atlas.
//
// One outstanding producer is supported because VulkanMaterialWorldgen owns a
// single command buffer + fence. The owner must call submitted() only after
// successful vkQueueSubmit and completed() after its fence becomes signalled.
// Stage167 reader snapshots are held until their own submission fence.
// Stage168 attaches native site/layout sampling via VulkanColumnMaterialRuntime;
// the full game village scheduling chain is still not wired to GPU Overlay.
class VulkanVillageTileRuntime final {
public:
    explicit VulkanVillageTileRuntime(uint32_t capacity=128):coordinator_(capacity){}
    ~VulkanVillageTileRuntime(){shutdown();}
    VulkanVillageTileRuntime(const VulkanVillageTileRuntime&)=delete;
    VulkanVillageTileRuntime& operator=(const VulkanVillageTileRuntime&)=delete;
    void initialize(VkPhysicalDevice physical,VkDevice device,const std::filesystem::path& shaders,
                    uint32_t capacity=128);
    // Returns false on an already-resident tile or bounded backpressure. A
    // false return never changes the normal worldgen result/certificate.
    bool record(VkCommandBuffer cmd,int32_t chunk_x,int32_t chunk_z,
                VkBuffer terrain,VkBuffer river);
    bool submitted(uint64_t fence_epoch) noexcept;
    // source_match must be derived only from the finished producer's
    // climate/river certificates on the same submission; false => no publish.
    bool completed(uint64_t fence_epoch,bool source_match) noexcept;
    struct ReaderView {
        VkBuffer metadata=VK_NULL_HANDLE,atlas=VK_NULL_HANDLE;
        uint32_t tile_count=0,atlas_capacity=0;
        uint64_t epoch=0;
    };
    // Call only when the previous producer fence completed. Reader view and
    // metadata are immutable until its own queue submission fence completes.
    std::optional<ReaderView> beginReader(uint64_t fence_epoch);
    void recordReaderBarriers(VkCommandBuffer cmd)const noexcept;
    bool submittedReader(uint64_t fence_epoch)noexcept;
    bool completedReader(uint64_t fence_epoch)noexcept;
    bool cancelReader()noexcept;
    [[nodiscard]] size_t resident_count()const noexcept{return coordinator_.resident_count();}
    [[nodiscard]] uint32_t capacity()const noexcept{return coordinator_.capacity();}
    [[nodiscard]] VkBuffer packed_gpu_buffer()const noexcept{return atlas_.buffer();}
    void cancel()noexcept{coordinator_.cancel();}
    void shutdown()noexcept; // caller has waited for producer AND all readers
private:
    VkDevice device_=VK_NULL_HANDLE;
    uint64_t pendingEpoch_=0;
    Gpu_Village_Tile_Submissions::Coordinator coordinator_;
    VulkanDeviceBuffer atlas_,status_,readback_,readerMetadata_;
    VkDescriptorSetLayout layout_=VK_NULL_HANDLE;
    VkDescriptorPool descriptors_=VK_NULL_HANDLE;
    VkDescriptorSet set_=VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_=VK_NULL_HANDLE;
    VkPipeline pipeline_=VK_NULL_HANDLE;
};
}
