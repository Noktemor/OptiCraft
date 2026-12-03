#include "rendering/vulkan/worldgen/villages/VulkanVillageTileSynchronization.h"
#include <cassert>
#include <iostream>
namespace V=VulkanVillageTileSynchronization;
namespace {
struct Captured {VkPipelineStageFlags src=0,dst=0;VkAccessFlags read=0,write=0;uint32_t count=0;} last;
}
extern "C" void vkCmdPipelineBarrier(VkCommandBuffer,VkPipelineStageFlags src,VkPipelineStageFlags dst,
                                      uint32_t,uint32_t count,const VkMemoryBarrier* barriers,
                                      uint32_t,const void*,uint32_t,const void*){
    assert(count==1&&barriers&&barriers[0].sType==VK_STRUCTURE_TYPE_MEMORY_BARRIER);
    last={src,dst,barriers[0].srcAccessMask,barriers[0].dstAccessMask,count};
}
int main(){
    for(auto k:{V::Edge::TerrainRiverToPack,V::Edge::PackToSampling,
        V::Edge::MetadataUploadToRead,V::Edge::HostMetadataToRead,V::Edge::StatusClearToCompute,
        V::Edge::QueryToSampling,V::Edge::SampleToResolve,V::Edge::CompactToIndirect}){
        const auto d=V::dependency(k);assert(d.source_stage && d.destination_stage);
        V::record(nullptr,k);
        assert(last.src==d.source_stage && last.dst==d.destination_stage &&
               last.read==d.source_access && last.write==d.destination_access && last.count==1);
    }
    assert(V::dependency(V::Edge::CompactToIndirect).destination_access==VK_ACCESS_INDIRECT_COMMAND_READ_BIT);
    assert(V::dependency(V::Edge::StatusClearToCompute).destination_access & VK_ACCESS_SHADER_WRITE_BIT);
    std::cout<<"Stage165 Vulkan: 8 barrier edges, stage/access masks, command recorder PASS\n";
}
