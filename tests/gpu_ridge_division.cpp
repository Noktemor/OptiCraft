#include <bit>
#include <cmath>
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include <vulkan/vulkan.h>
#include <iostream>
#include <fstream>
#include <array>
#include <vector>
#include <random>
#include <chrono>
#include <memory>
using namespace OptiCraft::Vulkan;
void ok(VkResult r){if(r!=VK_SUCCESS)throw std::runtime_error("Vulkan "+std::to_string(r));}
int main(int argc,char** argv){
 if(argc!=2)return 1;
 VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.apiVersion=VK_API_VERSION_1_2;
 VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ic.pApplicationInfo=&app;
 VkInstance instance;ok(vkCreateInstance(&ic,nullptr,&instance));
 uint32_t np=0;ok(vkEnumeratePhysicalDevices(instance,&np,nullptr));if(!np)return 2;
 std::vector<VkPhysicalDevice> ps(np);ok(vkEnumeratePhysicalDevices(instance,&np,ps.data()));auto phys=ps[0];
 VkPhysicalDeviceProperties prop;vkGetPhysicalDeviceProperties(phys,&prop);
 std::cout<<prop.deviceName<<std::endl;
 uint32_t nq=0;vkGetPhysicalDeviceQueueFamilyProperties(phys,&nq,nullptr);std::vector<VkQueueFamilyProperties> qs(nq);vkGetPhysicalDeviceQueueFamilyProperties(phys,&nq,qs.data());
 uint32_t family=0;while(family<nq&&!(qs[family].queueFlags&VK_QUEUE_COMPUTE_BIT))++family;if(family==nq)return 3;
 float priority=1;VkDeviceQueueCreateInfo qc{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qc.queueFamilyIndex=family;qc.queueCount=1;qc.pQueuePriorities=&priority;
 VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qc;
 VkDevice device;ok(vkCreateDevice(phys,&dc,nullptr,&device));VkQueue queue;vkGetDeviceQueue(device,family,0,&queue);
 VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pc.queueFamilyIndex=family;pc.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
 VkCommandPool pool;ok(vkCreateCommandPool(device,&pc,nullptr,&pool));VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=pool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;
 VkCommandBuffer cmd;ok(vkAllocateCommandBuffers(device,&ca,&cmd));VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};VkFence fence;ok(vkCreateFence(device,&fc,nullptr,&fence));
 int result=0;
 {
  constexpr uint32_t count=65536;
  VulkanDeviceBuffer sb,hb;
  sb.create(phys,device,count*8,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  hb.create(phys,device,count*4,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  VkDescriptorSetLayoutBinding bindings[2]{};for(uint32_t i=0;i<2;++i){bindings[i].binding=i;bindings[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;bindings[i].descriptorCount=1;bindings[i].stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;}
  VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};dl.bindingCount=2;dl.pBindings=bindings;VkDescriptorSetLayout layout;ok(vkCreateDescriptorSetLayout(device,&dl,nullptr,&layout));
  VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,4};VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&layout;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&range;VkPipelineLayout pipelineLayout;ok(vkCreatePipelineLayout(device,&pl,nullptr,&pipelineLayout));
  VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};dp.maxSets=1;dp.poolSizeCount=1;dp.pPoolSizes=&size;VkDescriptorPool descriptors;ok(vkCreateDescriptorPool(device,&dp,nullptr,&descriptors));
  VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};da.descriptorPool=descriptors;da.descriptorSetCount=1;da.pSetLayouts=&layout;VkDescriptorSet set;ok(vkAllocateDescriptorSets(device,&da,&set));
  std::array<VkDescriptorBufferInfo,2> buffers{{{sb.buffer(),0,sb.size()},{hb.buffer(),0,hb.size()}}};VkWriteDescriptorSet writes[2]{};
  for(int i=0;i<2;++i){writes[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};writes[i].dstSet=set;writes[i].dstBinding=i;writes[i].descriptorCount=1;writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[i].pBufferInfo=&buffers[i];}vkUpdateDescriptorSets(device,2,writes,0,nullptr);
  std::ifstream in(argv[1],std::ios::binary|std::ios::ate);if(!in)return 4;std::vector<uint32_t> code(size_t(in.tellg())/4);in.seekg(0);in.read(reinterpret_cast<char*>(code.data()),code.size()*4);
  VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=code.size()*4;sm.pCode=code.data();VkShaderModule shader;ok(vkCreateShaderModule(device,&sm,nullptr,&shader));
  VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};cp.layout=pipelineLayout;cp.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};cp.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;cp.stage.module=shader;cp.stage.pName="main";VkPipeline pipe;ok(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&cp,nullptr,&pipe));vkDestroyShaderModule(device,shader,nullptr);
  std::mt19937 rng(489007);uint64_t hash=1469598103934665603ULL;size_t wrong=0,checks=0;
  std::vector<std::array<uint32_t,2>> inputs(count);
  std::vector<uint32_t> outputs(count);
  for(int batch=0;batch<16;++batch){
   for(auto& v:inputs){
    uint32_t a=rng(),b=rng();
    if((a&0x7f800000u)==0x7f800000u)a&=0xff7fffffu;
    if((b&0x7f800000u)==0x7f800000u)b&=0xff7fffffu;
    if(!(b&0x7fffffffu))b|=1u;
    if(batch==0)a&=0x807fffffu; // subnormal/zero numerators
    if(batch==1)b=(b&0x807fffffu)|1u; // subnormal denominators
    v={a,b};
   }
   if(batch==0){
    constexpr uint32_t edges[]={0u,0x80000000u,1u,0x80000001u,0x007fffffu,0x00800000u,0x00800001u,0x3f000000u,0x3f7fffffu,0x3f800000u,0x3f800001u,0x40000000u,0x7f7fffffu,0xff7fffffu,0xbf800000u};
    size_t k=0;for(uint32_t a:edges)for(uint32_t b:edges)if(b&0x7fffffffu)inputs[k++]={a,b};
   }
   sb.write(0,inputs.data(),inputs.size()*8);
   ok(vkResetFences(device,1,&fence));ok(vkResetCommandBuffer(cmd,0));VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};ok(vkBeginCommandBuffer(cmd,&begin));
   VkMemoryBarrier bar{VK_STRUCTURE_TYPE_MEMORY_BARRIER};bar.srcAccessMask=VK_ACCESS_HOST_WRITE_BIT;bar.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&bar,0,nullptr,0,nullptr);
   vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipe);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout,0,1,&set,0,nullptr);vkCmdPushConstants(cmd,pipelineLayout,VK_SHADER_STAGE_COMPUTE_BIT,0,4,&count);vkCmdDispatch(cmd,count/64,1,1);
   bar.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;bar.dstAccessMask=VK_ACCESS_HOST_READ_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&bar,0,nullptr,0,nullptr);ok(vkEndCommandBuffer(cmd));
   VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;ok(vkQueueSubmit(queue,1,&submit,fence));ok(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX));hb.read(0,outputs.data(),outputs.size()*4);
   for(size_t i=0;i<inputs.size();++i){
    volatile float a=std::bit_cast<float>(inputs[i][0]),b=std::bit_cast<float>(inputs[i][1]);
    float value=a/b;uint32_t expected=std::bit_cast<uint32_t>(value),actual=outputs[i];
    if(expected!=actual){if(wrong<8)std::cerr<<std::hex<<inputs[i][0]<<" / "<<inputs[i][1]<<" expected "<<expected<<" got "<<actual<<std::dec<<"\n";++wrong;}++checks;hash=(hash^actual)*1099511628211ULL;
   }
  }
  std::cout<<"division checks="<<checks<<" wrong="<<wrong<<" hash="<<std::hex<<hash<<std::dec<<std::endl;result=wrong?6:0;
  vkDestroyPipeline(device,pipe,nullptr);vkDestroyDescriptorPool(device,descriptors,nullptr);vkDestroyPipelineLayout(device,pipelineLayout,nullptr);vkDestroyDescriptorSetLayout(device,layout,nullptr);
 }
 vkDestroyFence(device,fence,nullptr);vkDestroyCommandPool(device,pool,nullptr);vkDestroyDevice(device,nullptr);vkDestroyInstance(instance,nullptr);return result;
}
