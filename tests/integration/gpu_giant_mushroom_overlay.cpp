#include "world/generation/Generation_Overlay_Packet.h"
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include <vulkan/vulkan.h>
#include <array>
#include <vector>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace OptiCraft::Vulkan;
static void ck(bool v,const char* why){if(!v)throw std::runtime_error(why);}
static void ok(VkResult v){if(v!=VK_SUCCESS)throw std::runtime_error("Vulkan "+std::to_string(v));}
static std::vector<uint32_t> read(std::ifstream& in,uint32_t limit){
    uint32_t n=0;in.read(reinterpret_cast<char*>(&n),4);ck(bool(in)&&n<=limit,"fixture length");
    std::vector<uint32_t> v(n);in.read(reinterpret_cast<char*>(v.data()),n*4);ck(bool(in),"fixture payload");return v;
}
int main(int argc,char**argv)try{
    ck(argc==3,"shader and fixture required");std::ifstream f(argv[2],std::ios::binary);
    uint32_t cases=0;f.read(reinterpret_cast<char*>(&cases),4);ck(bool(f)&&cases>0&&cases<=100,"cases");
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.apiVersion=VK_API_VERSION_1_2;
    VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ic.pApplicationInfo=&app;
    VkInstance inst;ok(vkCreateInstance(&ic,nullptr,&inst));
    uint32_t np=0;ok(vkEnumeratePhysicalDevices(inst,&np,nullptr));ck(np>0,"no Vulkan device");
    std::vector<VkPhysicalDevice> ps(np);ok(vkEnumeratePhysicalDevices(inst,&np,ps.data()));
    VkPhysicalDevice phys=ps[0];VkPhysicalDeviceProperties pr;vkGetPhysicalDeviceProperties(phys,&pr);std::cout<<pr.deviceName<<'\n';
    uint32_t nq=0;vkGetPhysicalDeviceQueueFamilyProperties(phys,&nq,nullptr);std::vector<VkQueueFamilyProperties> qs(nq);vkGetPhysicalDeviceQueueFamilyProperties(phys,&nq,qs.data());
    uint32_t q=0;while(q<nq&&!(qs[q].queueFlags&VK_QUEUE_COMPUTE_BIT))++q;ck(q<nq,"compute queue");
    float priority=1;VkDeviceQueueCreateInfo qc{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qc.queueFamilyIndex=q;qc.queueCount=1;qc.pQueuePriorities=&priority;
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qc;
    VkDevice dev;ok(vkCreateDevice(phys,&dc,nullptr,&dev));VkQueue queue;vkGetDeviceQueue(dev,q,0,&queue);
    VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pc.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;pc.queueFamilyIndex=q;
    VkCommandPool pool;ok(vkCreateCommandPool(dev,&pc,nullptr,&pool));
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=pool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;
    VkCommandBuffer cmd;ok(vkAllocateCommandBuffers(dev,&ca,&cmd));VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};VkFence fence;ok(vkCreateFence(dev,&fc,nullptr,&fence));
    size_t total=0,totalWrites=0;
    {
      std::array<VulkanDeviceBuffer,5> buf;
      const std::array<size_t,5> sizes{65536,32768,8192*12,131072*4,32768};
      for(int i=0;i<5;++i)buf[i].create(phys,dev,sizes[i],VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
      std::array<VkDescriptorSetLayoutBinding,5> bindings{};
      for(uint32_t i=0;i<5;++i){bindings[i].binding=i;bindings[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;bindings[i].descriptorCount=1;bindings[i].stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;}
      VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};dl.bindingCount=5;dl.pBindings=bindings.data();
      VkDescriptorSetLayout layout;ok(vkCreateDescriptorSetLayout(dev,&dl,nullptr,&layout));
      struct Push {uint32_t count,base,meta,flora;int32_t y;uint32_t village;int32_t x,z;};
      VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(Push)};
      VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&layout;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&range;
      VkPipelineLayout pipeLayout;ok(vkCreatePipelineLayout(dev,&pl,nullptr,&pipeLayout));
      VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,5};VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};dp.maxSets=1;dp.poolSizeCount=1;dp.pPoolSizes=&size;
      VkDescriptorPool descriptors;ok(vkCreateDescriptorPool(dev,&dp,nullptr,&descriptors));
      VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};da.descriptorPool=descriptors;da.descriptorSetCount=1;da.pSetLayouts=&layout;
      VkDescriptorSet set;ok(vkAllocateDescriptorSets(dev,&da,&set));
      std::array<VkDescriptorBufferInfo,5> infos;std::array<VkWriteDescriptorSet,5> writes{};
      for(int i=0;i<5;++i){infos[i]={buf[i].buffer(),0,buf[i].size()};writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;writes[i].dstSet=set;writes[i].dstBinding=i;writes[i].descriptorCount=1;writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[i].pBufferInfo=&infos[i];}
      vkUpdateDescriptorSets(dev,5,writes.data(),0,nullptr);
      std::ifstream in(argv[1],std::ios::binary|std::ios::ate);ck(bool(in),"shader");
      std::vector<uint32_t> code(size_t(in.tellg())/4);in.seekg(0);in.read(reinterpret_cast<char*>(code.data()),code.size()*4);
      VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=code.size()*4;sm.pCode=code.data();
      VkShaderModule shader;ok(vkCreateShaderModule(dev,&sm,nullptr,&shader));
      VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};cp.layout=pipeLayout;cp.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;cp.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;cp.stage.module=shader;cp.stage.pName="main";
      VkPipeline pipe;ok(vkCreateComputePipelines(dev,VK_NULL_HANDLE,1,&cp,nullptr,&pipe));vkDestroyShaderModule(dev,shader,nullptr);
      for(uint32_t test=0;test<cases;++test){
        auto blocks=read(f,16384),ops=read(f,131072);ck(blocks.size()==16384&&!ops.empty(),"fixture dimensions");
        std::vector<uint32_t> meta(8192,0x03020104u),expected=blocks,expectedMeta=meta;
        Generation_Overlay_Packet packet;ck(packet.compile(ops)&&!packet.tasks.empty(),"packet");
        std::vector<uint32_t> changes(packet.tasks.size());
        for(size_t i=0;i<packet.tasks.size();++i){auto t=packet.tasks[i];changes[i]=Generation_Overlay_Packet::apply(std::span<const uint32_t>(packet.commands).subspan(t.begin,t.end-t.begin),expected[t.group*2],expected[t.group*2+1],expectedMeta[t.group]);}
        buf[0].write(0,blocks.data(),blocks.size()*4);buf[1].write(0,meta.data(),meta.size()*4);
        buf[2].write(0,packet.tasks.data(),packet.tasks.size()*12);buf[3].write(0,packet.commands.data(),packet.commands.size()*4);
        ok(vkResetFences(dev,1,&fence));ok(vkResetCommandBuffer(cmd,0));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};ok(vkBeginCommandBuffer(cmd,&begin));
        VkMemoryBarrier bar{VK_STRUCTURE_TYPE_MEMORY_BARRIER};bar.srcAccessMask=VK_ACCESS_HOST_WRITE_BIT;bar.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&bar,0,nullptr,0,nullptr);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipe);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeLayout,0,1,&set,0,nullptr);
        const Push push{uint32_t(packet.tasks.size()),0,0,0,0,0,0,0};vkCmdPushConstants(cmd,pipeLayout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(push),&push);
        vkCmdDispatch(cmd,(push.count+63)/64,1,1);
        bar.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;bar.dstAccessMask=VK_ACCESS_HOST_READ_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&bar,0,nullptr,0,nullptr);ok(vkEndCommandBuffer(cmd));
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.commandBufferCount=1;si.pCommandBuffers=&cmd;ok(vkQueueSubmit(queue,1,&si,fence));ok(vkWaitForFences(dev,1,&fence,VK_TRUE,10000000000ull));
        std::vector<uint32_t> got(changes.size());buf[0].read(0,blocks.data(),blocks.size()*4);buf[1].read(0,meta.data(),meta.size()*4);buf[4].read(0,got.data(),got.size()*4);
        ck(blocks==expected&&meta==expectedMeta&&got==changes,"actual GPU overlay mismatches CPU");
        total+=32768;totalWrites+=ops.size();
      }
      vkDestroyPipeline(dev,pipe,nullptr);vkDestroyPipelineLayout(dev,pipeLayout,nullptr);vkDestroyDescriptorPool(dev,descriptors,nullptr);vkDestroyDescriptorSetLayout(dev,layout,nullptr);
    }
    vkDestroyFence(dev,fence,nullptr);vkDestroyCommandPool(dev,pool,nullptr);vkDestroyDevice(dev,nullptr);vkDestroyInstance(inst,nullptr);
    std::cout<<"PASS "<<cases<<" actual generated base sections, "<<total<<" voxel IDs and metadata, "<<totalWrites<<" ordered decoration writes\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
