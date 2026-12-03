#include "rendering/vulkan/worldgen/villages/VulkanVillageSamplerRuntime.h"
#include "world/generation/Gpu_Village_Layout.h"
#include "world/generation/Gpu_Village_Sites.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>
using namespace OptiCraft::Vulkan;
namespace {
uint32_t allocations=0,pipelineCreates=0,binds=0,dispatches=0,clears=0,barriers=0,writes=0;
uint32_t expectedCount=0,indirectDispatches=0;
std::array<std::vector<VkDescriptorBufferInfo>,2> sets;
VkDescriptorSet handles[2]{reinterpret_cast<void*>(0x100),reinterpret_cast<void*>(0x200)};
uint32_t lastPass=0;
VkBuffer id(uintptr_t n){return reinterpret_cast<VkBuffer>(n);}
VulkanVillageSamplerRuntime::Buffer b(uintptr_t ptr,VkDeviceSize bytes,VkDeviceSize offset=0){return {id(ptr),offset,bytes};}
}
extern "C" {
void vkGetPhysicalDeviceProperties(VkPhysicalDevice,VkPhysicalDeviceProperties* p){
    *p=VkPhysicalDeviceProperties{};
}
VkResult vkCreateDescriptorPool(VkDevice,const VkDescriptorPoolCreateInfo* info,const void*,VkDescriptorPool* p){
    assert(info->maxSets==2&&info->pPoolSizes->descriptorCount==11);
    *p=new int(1);return VK_SUCCESS;
}
void vkDestroyDescriptorPool(VkDevice,VkDescriptorPool p,const void*){delete static_cast<int*>(p);}
VkResult vkCreateDescriptorSetLayout(VkDevice,const VkDescriptorSetLayoutCreateInfo* info,const void*,VkDescriptorSetLayout* p){
    assert(info->bindingCount==6||info->bindingCount==5);
    *p=new int(int(info->bindingCount));return VK_SUCCESS;
}
void vkDestroyDescriptorSetLayout(VkDevice,VkDescriptorSetLayout p,const void*){delete static_cast<int*>(p);}
VkResult vkAllocateDescriptorSets(VkDevice,const VkDescriptorSetAllocateInfo* info,VkDescriptorSet* p){
    assert(info->descriptorSetCount==1&&allocations<2);
    *p=handles[allocations++];return VK_SUCCESS;
}
VkResult vkCreatePipelineLayout(VkDevice,const VkPipelineLayoutCreateInfo* info,const void*,VkPipelineLayout* p){
    assert(info->pushConstantRangeCount==1&&info->pPushConstantRanges->size==12);
    *p=new int(1);return VK_SUCCESS;
}
void vkDestroyPipelineLayout(VkDevice,VkPipelineLayout p,const void*){delete static_cast<int*>(p);}
VkResult vkCreateShaderModule(VkDevice,const VkShaderModuleCreateInfo* info,const void*,VkShaderModule* p){
    assert(info->codeSize==20);*p=new int(2);return VK_SUCCESS;
}
void vkDestroyShaderModule(VkDevice,VkShaderModule p,const void*){delete static_cast<int*>(p);}
VkResult vkCreateComputePipelines(VkDevice,void*,uint32_t n,const VkComputePipelineCreateInfo* info,const void*,VkPipeline* p){
    assert(n==1 && info->stage.pName);
    *p=new int(int(++pipelineCreates));return VK_SUCCESS;
}
void vkDestroyPipeline(VkDevice,VkPipeline p,const void*){delete static_cast<int*>(p);}
void vkUpdateDescriptorSets(VkDevice,uint32_t count,const VkWriteDescriptorSet* writesIn,uint32_t,const void*){
    assert(count==6||count==5);
    uint32_t pass=writesIn[0].dstSet==handles[0]?0:1;
    assert(count==(pass==0?6u:5u));
    assert(sets[pass].empty()); // NEVER rewrite a descriptor set mid-lease.
    for(uint32_t i=0;i<count;++i){
        assert(writesIn[i].dstBinding==i && writesIn[i].descriptorCount==1);
        sets[pass].push_back(*static_cast<const VkDescriptorBufferInfo*>(writesIn[i].pBufferInfo));
    }
    ++writes;
}
void vkCmdPipelineBarrier(VkCommandBuffer,VkPipelineStageFlags src,VkPipelineStageFlags dst,uint32_t,uint32_t n,const VkMemoryBarrier* mb,uint32_t,const void*,uint32_t,const void*){
    assert(n==1 && mb && src && dst);++barriers;
}
void vkCmdFillBuffer(VkCommandBuffer,VkBuffer buffer,VkDeviceSize offset,VkDeviceSize n,uint32_t value){
    assert(buffer==id(6)&&offset==0&&n==4&&value==0);++clears;
}
void vkCmdBindPipeline(VkCommandBuffer,uint32_t,VkPipeline pipeline){
    assert(pipeline);lastPass=uint32_t(*static_cast<int*>(pipeline))-1;
}
void vkCmdBindDescriptorSets(VkCommandBuffer,uint32_t,VkPipelineLayout,uint32_t,uint32_t,const VkDescriptorSet* ds,uint32_t,const uint32_t*){
    assert(*ds==handles[lastPass]);++binds;
}
void vkCmdPushConstants(VkCommandBuffer,VkPipelineLayout,uint32_t,uint32_t,uint32_t bytes,const void* ptr){
    assert(bytes==12);auto p=static_cast<const Gpu_Village_Terrain_Bridge::SamplePush*>(ptr);
    assert(p->count==expectedCount&&p->tile_count==2&&p->atlas_capacity==128);
}
void vkCmdDispatchIndirect(VkCommandBuffer,VkBuffer indirect,VkDeviceSize offset){
    assert(lastPass==1 && indirect==id(10) && offset==0);
    ++indirectDispatches;
}
void vkCmdDispatch(VkCommandBuffer,uint32_t x,uint32_t y,uint32_t z){
    assert(z==1);
    if(lastPass==0){assert(x==(expectedCount*9+63)/64&&y==1);}
    else{assert(x==Gpu_Village_Layout::groups_x&&y==expectedCount);}
    ++dispatches;
}
}
int main(){
    auto dir=std::filesystem::temp_directory_path()/"oc_stage168_sampler_mock";
    std::filesystem::create_directories(dir);
    for(const auto* n:{"worldgen_village_sites_sample.comp.spv","worldgen_village_layout_sample.comp.spv"}){
        std::ofstream f(dir/n,std::ios::binary);
        const uint32_t fake[5]{0x07230203,0x10000,0,0,0};
        f.write(reinterpret_cast<const char*>(fake),sizeof(fake));
    }
    int dev=1,physical=2,cmdObj=3;auto cmd=&cmdObj;
    {
        VulkanVillageSamplerRuntime runtime;
        runtime.initialize(&physical,&dev,dir);assert(runtime.ready()&&pipelineCreates==2);
        VulkanVillageTileRuntime::ReaderView view{id(7),id(8),2,128,9};
        VulkanVillageSamplerRuntime::SiteBuffers site{b(1,9*16*3),b(2,16*3),b(3,9*8*3),b(6,4)};
        VulkanVillageSamplerRuntime::LayoutBuffers layout{b(4,3ull*477*48),b(5,3ull*477*20),b(6,4)};
        expectedCount=3;
        assert(!runtime.recordSites(cmd,view,3,site)); // no lease
        runtime.beginLease(view);
        auto wrong=view;wrong.epoch=10;
        assert(!runtime.recordSites(cmd,wrong,3,site));
        auto badBuffer=view;badBuffer.atlas=id(44);
        assert(!runtime.recordSites(cmd,badBuffer,3,site));
        auto small=site;small.responses.bytes--;
        assert(!runtime.recordSites(cmd,view,3,small));
        small=site;small.queries.offset=1;
        assert(!runtime.recordSites(cmd,view,3,small));
        assert(!runtime.recordSites(cmd,view,1025,site));
        assert(runtime.recordSites(cmd,view,3,site));
        assert(sets[0].size()==6 && sets[0][2].buffer==view.metadata && sets[0][3].buffer==view.atlas);
        assert(sets[0][3].range==128u*1024u*8u);
        assert(!runtime.recordSites(cmd,view,3,site));
        auto mismatch=layout;mismatch.status.handle=id(9);
        assert(!runtime.recordLayout(cmd,view,3,mismatch));
        assert(runtime.recordLayout(cmd,view,3,layout));
        assert(sets[1].size()==5 && sets[1][1].buffer==view.metadata);
        assert(!runtime.recordLayout(cmd,view,3,layout));
        assert(clears==1&&dispatches==2&&binds==2&&writes==2&&barriers>=5);
        runtime.endLease(10); // stale fence cannot retire
        assert(!runtime.recordSites(cmd,view,3,site));
        runtime.endLease(9);
        sets[0].clear();sets[1].clear();
        // Next lease supports layout-only sampling; clear the new status once.
        view.epoch=11;runtime.beginLease(view);expectedCount=1;
        layout.queries.bytes=477*48;layout.heights.bytes=477*20;
        assert(runtime.recordLayout(cmd,view,1,layout));
        assert(clears==2&&dispatches==3);
        runtime.endLease(11);
        sets[0].clear();sets[1].clear();
        // GPU-only Stage163 compact count drives the layout sampler (no CPU readback).
        view.epoch=13;runtime.beginLease(view);expectedCount=1024;
        layout.queries.bytes=1024ull*477*48;
        layout.heights.bytes=1024ull*477*20;
        assert(!runtime.recordLayoutIndirect(cmd,view,layout,id(10),1)); // alignment
        assert(runtime.recordLayoutIndirect(cmd,view,layout,id(10),0));
        assert(!runtime.recordLayoutIndirect(cmd,view,layout,id(10),0));
        assert(indirectDispatches==1 && clears==3 && dispatches==3);
        runtime.endLease(13);
        runtime.shutdown();assert(!runtime.ready());
    }
    std::filesystem::remove_all(dir);
    std::cout<<"Stage168 Vulkan Site/Layout sampling descriptor ABI, sparse atlas, lease epochs, buffer bounds and command order PASS\n";
}
