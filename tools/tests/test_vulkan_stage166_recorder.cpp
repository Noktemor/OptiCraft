#include "rendering/vulkan/worldgen/villages/VulkanVillageTileRuntime.h"
#include "rendering/vulkan/core/VulkanAllocationLedger.h"
#include <array>
#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>
using namespace OptiCraft::Vulkan;
namespace {
struct Memory {std::vector<unsigned char> bytes;};
struct Buffer {VkDeviceSize size;Memory* memory=nullptr;};
std::array<VkDescriptorBufferInfo,4> sources{};
unsigned dispatches=0,reads=0,barriers=0,clears=0;
uint32_t fakeStatus=0;
}
extern "C" {
void vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice,VkPhysicalDeviceMemoryProperties* p){
    p->memoryTypeCount=2;p->memoryHeapCount=2;
    p->memoryHeaps[0]={1024ull<<20,VK_MEMORY_HEAP_DEVICE_LOCAL_BIT};p->memoryHeaps[1]={1024ull<<20,0};
    p->memoryTypes[0]={VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,0};
    p->memoryTypes[1]={VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,1};
}
void vkGetPhysicalDeviceProperties(VkPhysicalDevice,VkPhysicalDeviceProperties* p){p->limits.nonCoherentAtomSize=64;}
VkResult vkCreateBuffer(VkDevice,const VkBufferCreateInfo* i,const void*,VkBuffer* b){*b=new Buffer{i->size};return VK_SUCCESS;}
void vkGetBufferMemoryRequirements(VkDevice,VkBuffer b,VkMemoryRequirements* r){r->size=(static_cast<Buffer*>(b)->size+63)&~63ull;r->alignment=64;r->memoryTypeBits=3;}
VkResult vkAllocateMemory(VkDevice,const VkMemoryAllocateInfo* i,const void*,VkDeviceMemory* m){*m=new Memory{std::vector<unsigned char>(size_t(i->allocationSize))};return VK_SUCCESS;}
void vkFreeMemory(VkDevice,VkDeviceMemory m,const void*){delete static_cast<Memory*>(m);}
VkResult vkBindBufferMemory(VkDevice,VkBuffer b,VkDeviceMemory m,VkDeviceSize){static_cast<Buffer*>(b)->memory=static_cast<Memory*>(m);return VK_SUCCESS;}
VkResult vkMapMemory(VkDevice,VkDeviceMemory m,VkDeviceSize,VkDeviceSize,uint32_t,void** v){*v=static_cast<Memory*>(m)->bytes.data();return VK_SUCCESS;}
void vkUnmapMemory(VkDevice,VkDeviceMemory){}
void vkDestroyBuffer(VkDevice,VkBuffer b,const void*){delete static_cast<Buffer*>(b);}
VkResult vkFlushMappedMemoryRanges(VkDevice,uint32_t,const VkMappedMemoryRange*){return VK_SUCCESS;}
VkResult vkInvalidateMappedMemoryRanges(VkDevice,uint32_t,const VkMappedMemoryRange*){++reads;return VK_SUCCESS;}
VkResult vkCreateDescriptorSetLayout(VkDevice,const VkDescriptorSetLayoutCreateInfo* i,const void*,VkDescriptorSetLayout* h){assert(i->bindingCount==4);*h=new int(1);return VK_SUCCESS;}
VkResult vkCreateDescriptorPool(VkDevice,const VkDescriptorPoolCreateInfo*,const void*,VkDescriptorPool* h){*h=new int(2);return VK_SUCCESS;}
VkResult vkAllocateDescriptorSets(VkDevice,const VkDescriptorSetAllocateInfo*,VkDescriptorSet* h){*h=reinterpret_cast<void*>(0xabc);return VK_SUCCESS;}
VkResult vkCreatePipelineLayout(VkDevice,const VkPipelineLayoutCreateInfo* i,const void*,VkPipelineLayout* h){assert(i->pushConstantRangeCount==1);*h=new int(3);return VK_SUCCESS;}
VkResult vkCreateShaderModule(VkDevice,const VkShaderModuleCreateInfo* i,const void*,VkShaderModule* h){assert(i->codeSize==20);*h=new int(4);return VK_SUCCESS;}
VkResult vkCreateComputePipelines(VkDevice,void*,uint32_t n,const VkComputePipelineCreateInfo* i,const void*,VkPipeline* h){assert(n==1 && i->stage.module);*h=new int(5);return VK_SUCCESS;}
void vkDestroyShaderModule(VkDevice,VkShaderModule h,const void*){delete static_cast<int*>(h);}
void vkDestroyPipeline(VkDevice,VkPipeline h,const void*){delete static_cast<int*>(h);}
void vkDestroyPipelineLayout(VkDevice,VkPipelineLayout h,const void*){delete static_cast<int*>(h);}
void vkDestroyDescriptorPool(VkDevice,VkDescriptorPool h,const void*){delete static_cast<int*>(h);}
void vkDestroyDescriptorSetLayout(VkDevice,VkDescriptorSetLayout h,const void*){delete static_cast<int*>(h);}
void vkUpdateDescriptorSets(VkDevice,uint32_t n,const VkWriteDescriptorSet* w,uint32_t,const void*){
    assert(n==4);for(unsigned i=0;i<4;++i){assert(w[i].dstBinding==i);sources[i]=*static_cast<const VkDescriptorBufferInfo*>(w[i].pBufferInfo);}
}
void vkCmdPipelineBarrier(VkCommandBuffer,VkPipelineStageFlags,VkPipelineStageFlags,uint32_t,uint32_t n,const VkMemoryBarrier* deps,uint32_t,const void*,uint32_t,const void*){assert(n==1&&deps);++barriers;}
void vkCmdFillBuffer(VkCommandBuffer,VkBuffer buffer,VkDeviceSize offset,VkDeviceSize n,uint32_t value){assert(n==4 && value==0);++clears;auto* b=static_cast<Buffer*>(buffer);std::memset(b->memory->bytes.data()+offset,0,size_t(n));}
void vkCmdCopyBuffer(VkCommandBuffer,VkBuffer src,VkBuffer dst,uint32_t count,const VkBufferCopy* copy){assert(count==1&&copy->size==4);auto* s=static_cast<Buffer*>(src);auto* d=static_cast<Buffer*>(dst);std::memcpy(d->memory->bytes.data()+copy->dstOffset,s->memory->bytes.data()+copy->srcOffset,4);}
void vkCmdBindPipeline(VkCommandBuffer,uint32_t,VkPipeline){}
void vkCmdBindDescriptorSets(VkCommandBuffer,uint32_t,VkPipelineLayout,uint32_t,uint32_t,const VkDescriptorSet*,uint32_t,const uint32_t*){}
void vkCmdPushConstants(VkCommandBuffer,VkPipelineLayout,uint32_t,uint32_t,uint32_t size,const void* v){assert(size==sizeof(Gpu_Village_Terrain_Bridge::PackPush));auto* p=static_cast<const Gpu_Village_Terrain_Bridge::PackPush*>(v);assert(p->atlas_capacity==128&&p->slot<128);}
void vkCmdDispatch(VkCommandBuffer,uint32_t gx,uint32_t gy,uint32_t gz){
    assert(gx==16&&gy==1&&gz==1);++dispatches;
    assert(sources[0].range==65536 && sources[1].range==25600 && sources[2].range==1048576 && sources[3].range==4);
    auto* b=static_cast<Buffer*>(sources[3].buffer);std::memcpy(b->memory->bytes.data(),&fakeStatus,4);
}
}
int main(){
    // This is a Vulkan command-recorder mock, NOT real GPU execution.
    auto dir=std::filesystem::temp_directory_path()/"oc_stage166_mock";
    std::filesystem::create_directories(dir);
    {std::ofstream f(dir/"worldgen_village_tile_pack.comp.spv",std::ios::binary);
     const uint32_t spv[5]{0x07230203,0x10000,0,0,0};f.write(reinterpret_cast<const char*>(spv),sizeof(spv));}
    int deviceObj=1,physObj=2,cmdObj=3;auto d=&deviceObj,p=&physObj,cmd=&cmdObj;
    {VulkanVillageTileRuntime runtime;
     runtime.initialize(p,d,dir);
     assert(runtime.capacity()==128&&runtime.packed_gpu_buffer());
     assert(runtime.record(cmd,-2,4,reinterpret_cast<void*>(0x123),reinterpret_cast<void*>(0x456)));
     assert(!runtime.record(cmd,-2,4,reinterpret_cast<void*>(0x123),reinterpret_cast<void*>(0x456)));
     assert(dispatches==1&&clears==1&&barriers>=4);
     assert(runtime.submitted(1));assert(!runtime.completed(2,true));
     assert(runtime.completed(1,true)&&runtime.resident_count()==1);
     assert(!runtime.record(cmd,-2,4,reinterpret_cast<void*>(0x123),reinterpret_cast<void*>(0x456)));
     fakeStatus=4;
     assert(runtime.record(cmd,3,4,reinterpret_cast<void*>(0x123),reinterpret_cast<void*>(0x456)));
     assert(runtime.submitted(2));assert(!runtime.completed(2,true));assert(runtime.resident_count()==1);
     fakeStatus=0;
     assert(runtime.record(cmd,3,4,reinterpret_cast<void*>(0x123),reinterpret_cast<void*>(0x456)));
     assert(runtime.submitted(3));assert(!runtime.completed(3,false));assert(runtime.resident_count()==1);
     assert(runtime.record(cmd,3,4,reinterpret_cast<void*>(0x123),reinterpret_cast<void*>(0x456)));
     assert(runtime.submitted(4));assert(runtime.completed(4,true));assert(runtime.resident_count()==2);
     // Stage167: immutable metadata for the real GPU sampler bindings.
     auto reader=runtime.beginReader(5);
     assert(reader && reader->epoch==5 && reader->tile_count==2);
     assert(reader->atlas_capacity==128 && reader->atlas==runtime.packed_gpu_buffer());
     assert(reader->metadata && reader->metadata!=reader->atlas);
     auto* b=static_cast<Buffer*>(reader->metadata);
     const auto* tiles=reinterpret_cast<const Gpu_Village_Terrain_Bridge::Tile*>(b->memory->bytes.data());
     // Metadata is sorted in (z,x) order: (3,4) and (8? no), (-2,4).
     assert(tiles[0].chunk_x==-2 && tiles[0].chunk_z==4);
     assert(tiles[1].chunk_x==3 && tiles[1].chunk_z==4);
     const auto before=barriers;
     runtime.recordReaderBarriers(cmd);
     assert(barriers==before+2);
     assert(!runtime.record(cmd,8,8,reinterpret_cast<void*>(0x123),reinterpret_cast<void*>(0x456)));
     assert(!runtime.completedReader(5));
     assert(runtime.submittedReader(5));
     assert(!runtime.cancelReader());
     assert(!runtime.completedReader(4));
     assert(runtime.completedReader(5));
     assert(!runtime.completedReader(5));
     assert(runtime.record(cmd,8,8,reinterpret_cast<void*>(0x123),reinterpret_cast<void*>(0x456)));
     assert(runtime.submitted(6));assert(runtime.completed(6,true));
     auto cancelled=runtime.beginReader(7);assert(cancelled);
     assert(runtime.cancelReader());assert(!runtime.submittedReader(7));
     assert(runtime.record(cmd,9,8,reinterpret_cast<void*>(0x123),reinterpret_cast<void*>(0x456)));
     assert(runtime.submitted(8));assert(runtime.completed(8,true));
     runtime.shutdown();
    }
    assert(trackedMemory(d).total()==0);
    std::filesystem::remove_all(dir);
    std::cout<<"Stage166 Vulkan command mock: GPU source SSBOs, pack pipeline, barriers, status readback, exact-fence certification PASS\n";
}
