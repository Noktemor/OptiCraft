#include "rendering/vulkan/worldgen/villages/VulkanVillageExecutionRuntime.h"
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
struct Set {uint32_t pass;std::vector<VkDescriptorBufferInfo> bindings;};
struct Pipeline {uint32_t pass;};
std::vector<Set*> sets;
uint32_t created=0,dispatched=0,indirect=0,cleared=0,barriers=0,updates=0;
uint32_t simFlags=0,simAccepted=0,simCount=0,simCommands=0;
uint32_t boundPass=999;
VkDevice dev=reinterpret_cast<VkDevice>(0xA1);
VkPhysicalDevice phys=reinterpret_cast<VkPhysicalDevice>(0xA2);
VkCommandBuffer cmd=reinterpret_cast<VkCommandBuffer>(0xA3);
uint32_t allocatedBuffers=0,allocatedMemories=0;
}
extern "C" {
void vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice,VkPhysicalDeviceMemoryProperties* p){
    p->memoryTypeCount=2;p->memoryHeapCount=2;
    p->memoryHeaps[0]={1024ull<<20,VK_MEMORY_HEAP_DEVICE_LOCAL_BIT};
    p->memoryHeaps[1]={1024ull<<20,0};
    p->memoryTypes[0]={VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,0};
    p->memoryTypes[1]={VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,1};
}
void vkGetPhysicalDeviceProperties(VkPhysicalDevice,VkPhysicalDeviceProperties* p){
    *p=VkPhysicalDeviceProperties{};p->limits.minStorageBufferOffsetAlignment=256;
}
VkResult vkCreateBuffer(VkDevice,const VkBufferCreateInfo* i,const void*,VkBuffer* b){
    *b=new Buffer{i->size};++allocatedBuffers;return VK_SUCCESS;
}
void vkGetBufferMemoryRequirements(VkDevice,VkBuffer b,VkMemoryRequirements* r){
    r->size=(static_cast<Buffer*>(b)->size+255)&~255ull;r->alignment=256;r->memoryTypeBits=3;
}
VkResult vkAllocateMemory(VkDevice,const VkMemoryAllocateInfo* i,const void*,VkDeviceMemory* m){
    *m=new Memory{std::vector<unsigned char>(size_t(i->allocationSize))};++allocatedMemories;return VK_SUCCESS;
}
void vkFreeMemory(VkDevice,VkDeviceMemory m,const void*){delete static_cast<Memory*>(m);--allocatedMemories;}
VkResult vkBindBufferMemory(VkDevice,VkBuffer b,VkDeviceMemory m,VkDeviceSize){
    static_cast<Buffer*>(b)->memory=static_cast<Memory*>(m);return VK_SUCCESS;
}
VkResult vkMapMemory(VkDevice,VkDeviceMemory m,VkDeviceSize,VkDeviceSize,uint32_t,void** out){
    *out=static_cast<Memory*>(m)->bytes.data();return VK_SUCCESS;
}
void vkUnmapMemory(VkDevice,VkDeviceMemory){}
void vkDestroyBuffer(VkDevice,VkBuffer b,const void*){delete static_cast<Buffer*>(b);--allocatedBuffers;}
VkResult vkFlushMappedMemoryRanges(VkDevice,uint32_t,const VkMappedMemoryRange*){return VK_SUCCESS;}
VkResult vkInvalidateMappedMemoryRanges(VkDevice,uint32_t,const VkMappedMemoryRange*){return VK_SUCCESS;}
VkResult vkCreateDescriptorPool(VkDevice,const VkDescriptorPoolCreateInfo* i,const void*,VkDescriptorPool* p){
    assert(i->maxSets==6||i->maxSets==2);*p=new int(1);return VK_SUCCESS;
}
void vkDestroyDescriptorPool(VkDevice,VkDescriptorPool p,const void*){delete static_cast<int*>(p);}
VkResult vkCreateDescriptorSetLayout(VkDevice,const VkDescriptorSetLayoutCreateInfo* i,const void*,VkDescriptorSetLayout* out){
    assert(i->bindingCount>=3&&i->bindingCount<=6);*out=new int(i->bindingCount);return VK_SUCCESS;
}
void vkDestroyDescriptorSetLayout(VkDevice,VkDescriptorSetLayout p,const void*){delete static_cast<int*>(p);}
VkResult vkAllocateDescriptorSets(VkDevice,const VkDescriptorSetAllocateInfo* i,VkDescriptorSet* p){
    auto* s=new Set{uint32_t(sets.size()),{}};sets.push_back(s);*p=s;return VK_SUCCESS;
}
VkResult vkCreatePipelineLayout(VkDevice,const VkPipelineLayoutCreateInfo* i,const void*,VkPipelineLayout* out){
    assert(i->pushConstantRangeCount==1&&i->pPushConstantRanges->size<=12);
    *out=new int(1);return VK_SUCCESS;
}
void vkDestroyPipelineLayout(VkDevice,VkPipelineLayout p,const void*){delete static_cast<int*>(p);}
VkResult vkCreateShaderModule(VkDevice,const VkShaderModuleCreateInfo* i,const void*,VkShaderModule* out){
    assert(i->codeSize==20);*out=new int(1);return VK_SUCCESS;
}
void vkDestroyShaderModule(VkDevice,VkShaderModule p,const void*){delete static_cast<int*>(p);}
VkResult vkCreateComputePipelines(VkDevice,void*,uint32_t n,const VkComputePipelineCreateInfo* i,const void*,VkPipeline* out){
    assert(n==1&&i->stage.module);*out=new Pipeline{created++};return VK_SUCCESS;
}
void vkDestroyPipeline(VkDevice,VkPipeline p,const void*){delete static_cast<Pipeline*>(p);}
void vkUpdateDescriptorSets(VkDevice,uint32_t n,const VkWriteDescriptorSet* writes,uint32_t,const void*){
    auto* set=static_cast<Set*>(writes[0].dstSet);
    assert(set->bindings.empty());
    for(uint32_t j=0;j<n;++j){
        assert(writes[j].dstBinding==j&&writes[j].dstSet==set);
        set->bindings.push_back(*static_cast<const VkDescriptorBufferInfo*>(writes[j].pBufferInfo));
    }
    ++updates;
}
void vkCmdPipelineBarrier(VkCommandBuffer,VkPipelineStageFlags src,VkPipelineStageFlags dst,
                          uint32_t,uint32_t n,const VkMemoryBarrier* mb,uint32_t,const void*,uint32_t,const void*){
    assert(src&&dst&&n==1&&mb);++barriers;
}
void vkCmdFillBuffer(VkCommandBuffer,VkBuffer b,VkDeviceSize offset,VkDeviceSize n,uint32_t value){
    assert(n==4&&value==0);
    std::memset(static_cast<Buffer*>(b)->memory->bytes.data()+offset,0,4);++cleared;
}
void vkCmdCopyBuffer(VkCommandBuffer,VkBuffer src,VkBuffer dst,uint32_t count,const VkBufferCopy* range){
    assert(count==1&&(range->size==4||range->size==16));
    auto* s=static_cast<Buffer*>(src);auto* d=static_cast<Buffer*>(dst);
    std::memcpy(d->memory->bytes.data()+range->dstOffset,s->memory->bytes.data()+range->srcOffset,
                size_t(range->size));
}
void vkCmdBindPipeline(VkCommandBuffer,uint32_t,VkPipeline p){boundPass=static_cast<Pipeline*>(p)->pass;}
void vkCmdBindDescriptorSets(VkCommandBuffer,uint32_t,VkPipelineLayout,uint32_t,uint32_t,
                             const VkDescriptorSet* ds,uint32_t,const uint32_t*){
    auto* s=static_cast<Set*>(*ds);assert(s->pass==boundPass && !s->bindings.empty());
}
void vkCmdPushConstants(VkCommandBuffer,VkPipelineLayout,uint32_t,uint32_t,uint32_t n,const void*){
    assert(n==4||n==8||n==12);
}
void vkCmdDispatch(VkCommandBuffer,uint32_t x,uint32_t y,uint32_t z){
    assert(x&&y&&z==1);
    // Pipeline 1 is the stable compaction kernel; emulate only its 16B stats.
    if(boundPass==1){
        auto* set=sets[1];assert(set->bindings.size()==4);
        auto* b=static_cast<Buffer*>(set->bindings[3].buffer);
        uint32_t words[4]{simAccepted,simCount,0,0};
        std::memcpy(b->memory->bytes.data(),words,16);
    }
    // Sampler 3 may signal missing terrain/river data; only after recordSites.
    if(boundPass==6 && simFlags){
        auto* b=static_cast<Buffer*>(sets[6]->bindings[5].buffer);
        std::memcpy(b->memory->bytes.data(),&simFlags,4);
    }
    if(boundPass==4){
        auto* b=static_cast<Buffer*>(sets[4]->bindings[2].buffer);
        uint32_t words[4]{simCommands,simAccepted,0,0};
        std::memcpy(b->memory->bytes.data(),words,16);
    }
    ++dispatched;
}
void vkCmdDispatchIndirect(VkCommandBuffer,VkBuffer buffer,VkDeviceSize offset){
    assert(buffer && (offset==0||offset==12));++indirect;
}
}
int main(){
    const auto dir=std::filesystem::temp_directory_path()/"optistage169_execution";
    std::filesystem::create_directories(dir);
    constexpr uint32_t fake[]{0x07230203,0x10000,0,0,0};
    for(const auto* name:{"worldgen_village_sites.comp.spv","worldgen_village_compact.comp.spv",
                           "worldgen_village_layout.comp.spv","worldgen_village_result_count.comp.spv",
                           "worldgen_village_result_offsets.comp.spv","worldgen_village_result_emit.comp.spv",
                           "worldgen_village_sites_sample.comp.spv",
                           "worldgen_village_layout_sample.comp.spv"}){
        std::ofstream f(dir/name,std::ios::binary);f.write(reinterpret_cast<const char*>(fake),sizeof(fake));
    }
    {
        VulkanVillageExecutionRuntime execution;VulkanVillageSamplerRuntime sampler;
        execution.initialize(phys,dev,dir);sampler.initialize(phys,dev,dir);
        assert(execution.ready()&&sampler.ready()&&created==8);
        VulkanVillageTileRuntime::ReaderView view{
            reinterpret_cast<VkBuffer>(0x40),reinterpret_cast<VkBuffer>(0x41),4,128,10};
        std::array<Gpu_Village_Sites::Cell,5> cells{{
            {-32,-32,123,63},{0,0,123,63},{1,-1,123,63},{200,100,123,63},{22,14,123,63}}};
        assert(!execution.record(cmd,view,cells,sampler)); // reader not leased
        sampler.beginLease(view);
        std::array<Gpu_Village_Sites::Cell,129> excess{};
        assert(!execution.record(cmd,view,excess,sampler));
        auto invalid=cells;invalid[0].cell_x=INT32_MIN;
        assert(!execution.record(cmd,view,invalid,sampler));
        assert(updates==0&&dispatched==0);
        simAccepted=2;simCount=uint32_t(cells.size());simCommands=138;simFlags=0;
        assert(execution.record(cmd,view,cells,sampler));
        assert(dispatched==7 && indirect==3 && cleared==1 && updates==8 && barriers>=18);
        assert(!execution.record(cmd,view,cells,sampler));
        auto out=execution.output();
        assert(out.compact_sites&&out.layout_results&&out.ordered_commands&&out.capacity==128&&out.epoch==10);
        assert(!execution.submitted(11)&&execution.submitted(10));
        assert(!execution.cancel(10));
        assert(!execution.completed(11).valid);
        auto result=execution.completed(10);
        assert(result.valid && result.accepted_villages==2 && result.emitted_commands==138 && result.submitted_cells==5 && result.status_flags==0);
        sampler.endLease(10);
        for(auto* set:sets)set->bindings.clear();
        view.epoch=12;sampler.beginLease(view);simFlags=1;simAccepted=0;simCommands=0;
        assert(execution.record(cmd,view,cells,sampler));
        assert(execution.submitted(12));
        result=execution.completed(12);
        assert(!result.valid&&result.status_flags==1&&result.accepted_villages==0);
        sampler.endLease(12);
        for(auto* set:sets)set->bindings.clear();
        view.epoch=14;sampler.beginLease(view);simFlags=0;simAccepted=1;simCommands=20;
        assert(execution.record(cmd,view,cells,sampler));
        assert(execution.cancel(14));
        assert(!execution.submitted(14));
        sampler.endLease(14);
        assert(indirect==9);
        execution.shutdown();sampler.shutdown();
    }
    for(auto* set:sets)delete set;
    assert(allocatedBuffers==0&&allocatedMemories==0);
    std::filesystem::remove_all(dir);
    std::cout<<"Stage169-171 GPU ten-dispatch village scheduler: buffers, descriptors, indirect, fence, missing-tile, no-village, cancellation PASS\n";
}
