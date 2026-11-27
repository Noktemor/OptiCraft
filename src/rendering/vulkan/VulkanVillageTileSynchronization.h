#pragma once
#include <vulkan/vulkan.h>
#include <cstdint>

// Stage165: explicit legacy Vulkan 1.2 barriers for the village tile atlas.
// Callable from the live Vulkan worldgen command recorder. Does NOT submit
// commands, signal timeline semaphores or infer completion of an in-flight
// snapshot: that belongs to the Vulkan renderer's queue/frame lifecycle.
namespace VulkanVillageTileSynchronization {
enum class Edge : uint8_t {
    TerrainRiverToPack,    // terrain/river shader output -> pack input
    PackToSampling,       // populated atlas pixels -> village samplers
    MetadataUploadToRead, // transfer copy of sorted Tile[] metadata -> read
    HostMetadataToRead,   // Stage167 host-coherent sorted Tile[] -> compute sampling
    StatusClearToCompute, // transfer fill Status.flags=0 -> atomic OR/use
    QueryToSampling,      // sites/layout query results -> samplers
    SampleToResolve,      // site responses/house heights -> phase 1
    CompactToIndirect,    // Stage163 GPU dispatch command -> indirect launch
};
struct Dependency {
    VkPipelineStageFlags source_stage,destination_stage;
    VkAccessFlags source_access,destination_access;
};
constexpr Dependency dependency(Edge edge) noexcept {
    switch(edge){
    case Edge::TerrainRiverToPack:
    case Edge::PackToSampling:
    case Edge::QueryToSampling:
    case Edge::SampleToResolve:
        return {VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT};
    case Edge::HostMetadataToRead:
        return {VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                VK_ACCESS_HOST_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT};
    case Edge::MetadataUploadToRead:
        return {VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT};
    case Edge::StatusClearToCompute:
        return {VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT};
    case Edge::CompactToIndirect:
        return {VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,
                VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_INDIRECT_COMMAND_READ_BIT};
    }
    return {};
}
inline void record(VkCommandBuffer command_buffer,Edge edge) noexcept {
    const auto d=dependency(edge);
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    barrier.srcAccessMask=d.source_access;
    barrier.dstAccessMask=d.destination_access;
    vkCmdPipelineBarrier(command_buffer,d.source_stage,d.destination_stage,0,1,&barrier,0,nullptr,0,nullptr);
}
}
