#include <bit>
#include <cstring>
#include "world/generation/Layers_FP32.h"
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
  constexpr uint32_t count=1024;
  VulkanDeviceBuffer sb,hb;
  sb.create(phys,device,count*sizeof(Gpu_Climate_Dispatch::Terrain),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  hb.create(phys,device,count*sizeof(Gpu_Layer_Dispatch::Layer),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  VkDescriptorSetLayoutBinding bindings[2]{};for(uint32_t i=0;i<2;++i){bindings[i].binding=i;bindings[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;bindings[i].descriptorCount=1;bindings[i].stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;}
  VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};dl.bindingCount=2;dl.pBindings=bindings;VkDescriptorSetLayout layout;ok(vkCreateDescriptorSetLayout(device,&dl,nullptr,&layout));
  VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(Gpu_Layer_Dispatch::Push)};VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&layout;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&range;VkPipelineLayout pipelineLayout;ok(vkCreatePipelineLayout(device,&pl,nullptr,&pipelineLayout));
  VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};dp.maxSets=1;dp.poolSizeCount=1;dp.pPoolSizes=&size;VkDescriptorPool descriptors;ok(vkCreateDescriptorPool(device,&dp,nullptr,&descriptors));
  VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};da.descriptorPool=descriptors;da.descriptorSetCount=1;da.pSetLayouts=&layout;VkDescriptorSet set;ok(vkAllocateDescriptorSets(device,&da,&set));
  std::array<VkDescriptorBufferInfo,2> buffers{{{sb.buffer(),0,sb.size()},{hb.buffer(),0,hb.size()}}};VkWriteDescriptorSet writes[2]{};
  for(int i=0;i<2;++i){writes[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};writes[i].dstSet=set;writes[i].dstBinding=i;writes[i].descriptorCount=1;writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[i].pBufferInfo=&buffers[i];}vkUpdateDescriptorSets(device,2,writes,0,nullptr);
  std::ifstream in(argv[1],std::ios::binary|std::ios::ate);if(!in)return 4;std::vector<uint32_t> code(size_t(in.tellg())/4);in.seekg(0);in.read(reinterpret_cast<char*>(code.data()),code.size()*4);
  VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=code.size()*4;sm.pCode=code.data();VkShaderModule shader;ok(vkCreateShaderModule(device,&sm,nullptr,&shader));
  VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};cp.layout=pipelineLayout;cp.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};cp.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;cp.stage.module=shader;cp.stage.pName="main";VkPipeline pipe;ok(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&cp,nullptr,&pipe));vkDestroyShaderModule(device,shader,nullptr);
  std::mt19937 rng(489007);uint64_t hash=1469598103934665603ULL;size_t wrong=0,checks=0,mycelium=0,wet=0,land=0,podzol=0,coarse=0;
  std::vector<Gpu_Climate_Dispatch::Terrain> inputs(count);
  std::vector<Gpu_Layer_Dispatch::Layer> outputs(count);
  auto rnd=[&](float lo,float hi){return lo+(hi-lo)*float(rng()&65535u)/65535.f;};
  for(int batch=0;batch<96;++batch){
   Gpu_Layer_Dispatch::Push push{(batch-48)*137,-batch*53,uint32_t(31337+batch),uint32_t(batch>=39),uint32_t(batch%39)};
   Worldgen_FP32::Layers cpu(push.seed,push.single_biome!=0,push.selected_biome);
   for(auto& v:inputs)v={rnd(-180,500),rnd(0,12),rnd(0,1),rnd(0,1),rnd(-1,1),rnd(-1,1),rnd(-1,1),rnd(0,1)};
   sb.write(0,inputs.data(),inputs.size()*sizeof(inputs[0]));
   ok(vkResetFences(device,1,&fence));ok(vkResetCommandBuffer(cmd,0));VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};ok(vkBeginCommandBuffer(cmd,&begin));
   VkMemoryBarrier bar{VK_STRUCTURE_TYPE_MEMORY_BARRIER};bar.srcAccessMask=VK_ACCESS_HOST_WRITE_BIT;bar.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&bar,0,nullptr,0,nullptr);
   vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipe);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout,0,1,&set,0,nullptr);vkCmdPushConstants(cmd,pipelineLayout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(push),&push);vkCmdDispatch(cmd,count/64,1,1);
   bar.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;bar.dstAccessMask=VK_ACCESS_HOST_READ_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&bar,0,nullptr,0,nullptr);ok(vkEndCommandBuffer(cmd));
   VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;ok(vkQueueSubmit(queue,1,&submit,fence));ok(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX));hb.read(0,outputs.data(),outputs.size()*sizeof(outputs[0]));
   for(size_t i=0;i<inputs.size();++i){
    const auto expected=cpu.evaluate(inputs[i],push.origin_x+int(i%32),push.origin_z+int(i/32));
    const auto& actual=outputs[i];
    if(std::memcmp(&expected,&actual,sizeof(actual))!=0){if(wrong<8)std::cerr<<"mismatch "<<batch<<" "<<i<<" expected "<<expected.biome<<","<<expected.packed_layers<<" actual "<<actual.biome<<","<<actual.packed_layers<<"\n";++wrong;}
    if(push.single_biome&&push.selected_biome==38u){
      const bool above=inputs[i].height>=62.f;
      const bool soil=(actual.packed_layers&65535u)==1287u;
      if(above)++land;else ++wet;
      if(soil)++mycelium;
      if(soil!=above)++wrong;
    }
    const auto surface=actual.packed_layers&65535u;
    if(surface==1290u){++podzol;if(actual.biome!=6u)++wrong;}
    if(surface==1289u){++coarse;if(actual.biome!=11u&&actual.biome!=8u&&actual.biome!=30u)++wrong;}
    ++checks;
    for(size_t n=0;n<sizeof(actual);++n){hash^=reinterpret_cast<const unsigned char*>(&actual)[n];hash*=1099511628211ULL;}
   }
  }
  std::cout<<"layer checks="<<checks<<" wrong="<<wrong<<" hash="<<std::hex<<hash<<std::dec<<std::endl;std::cout<<"forced mushroom land="<<land<<" mycelium="<<mycelium<<" underwater controls="<<wet<<std::endl;std::cout<<"podzol="<<podzol<<" coarse="<<coarse<<std::endl;result=(wrong||land==0||wet==0||land!=mycelium||!podzol||!coarse)?6:0;
  vkDestroyPipeline(device,pipe,nullptr);vkDestroyDescriptorPool(device,descriptors,nullptr);vkDestroyPipelineLayout(device,pipelineLayout,nullptr);vkDestroyDescriptorSetLayout(device,layout,nullptr);
 }
 vkDestroyFence(device,fence,nullptr);vkDestroyCommandPool(device,pool,nullptr);vkDestroyDevice(device,nullptr);vkDestroyInstance(instance,nullptr);return result;
}
