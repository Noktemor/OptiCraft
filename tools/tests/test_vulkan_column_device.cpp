// Real Vulkan smoke test: catches initialization failures hidden by CPU fallback.
#include "rendering/vulkan/worldgen/VulkanColumnMaterialRuntime.h"
#include <iostream>
#include <vector>
#include <stdexcept>
using namespace OptiCraft::Vulkan;
static void check(VkResult r){if(r!=VK_SUCCESS)throw std::runtime_error("Vulkan error "+std::to_string(r));}
int main(int argc,char** argv){
 if(argc!=2)return 2;
 VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.apiVersion=VK_API_VERSION_1_2;
 VkInstance instance{};VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ci.pApplicationInfo=&app;check(vkCreateInstance(&ci,nullptr,&instance));
 uint32_t count=0;check(vkEnumeratePhysicalDevices(instance,&count,nullptr));if(!count)return 77;
 std::vector<VkPhysicalDevice> physical(count);check(vkEnumeratePhysicalDevices(instance,&count,physical.data()));
 auto gpu=physical.front();uint32_t families=0;vkGetPhysicalDeviceQueueFamilyProperties(gpu,&families,nullptr);
 std::vector<VkQueueFamilyProperties> props(families);vkGetPhysicalDeviceQueueFamilyProperties(gpu,&families,props.data());
 uint32_t family=0;while(family<families && !(props[family].queueFlags&VK_QUEUE_COMPUTE_BIT))++family;if(family==families)return 77;
 float priority=1;VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qi.queueFamilyIndex=family;qi.queueCount=1;qi.pQueuePriorities=&priority;
 VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};di.queueCreateInfoCount=1;di.pQueueCreateInfos=&qi;
 VkDevice device{};check(vkCreateDevice(gpu,&di,nullptr,&device));
 {
  VulkanColumnMaterialRuntime runtime;
  bool rejected=false;try{runtime.initialize(gpu,VK_NULL_HANDLE,argv[1]);}catch(const std::invalid_argument&){rejected=true;}
  if(!rejected)throw std::runtime_error("Null device accepted");
  runtime.initialize(gpu,device,argv[1]);
  rejected=false;try{runtime.initialize(gpu,device,argv[1]);}catch(const std::invalid_argument&){rejected=true;}
  if(!rejected)throw std::runtime_error("Double initialization accepted");
  runtime.initializeRiver(argv[1]);runtime.initializeCave(argv[1]);

  VkCommandPool pool{};VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pi.queueFamilyIndex=family;
  check(vkCreateCommandPool(device,&pi,nullptr,&pool));
  VkCommandBuffer cmd{};VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ai.commandPool=pool;ai.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ai.commandBufferCount=1;check(vkAllocateCommandBuffers(device,&ai,&cmd));
  using R=VulkanColumnMaterialRuntime;using Res=R::Resource;
  R::Sources sources{};std::array<VulkanDeviceBuffer,6> inputs;
  auto upload=[&](size_t i,Res r,const void* data,size_t bytes){
   inputs[i].create(gpu,device,bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
   inputs[i].write(0,data,bytes);sources[size_t(r)]={inputs[i].buffer(),0,bytes,bytes};
  };
  std::array<int32_t,2048> perm{};std::array<Gpu_Fp32_Material::Gradient,2048> gradients{};
  Gpu_Fp32_Material::Node node{};std::array<int32_t,8> starts;starts.fill(-1);
  std::array<Gpu_Fp32_Material::Column,1024> columns;for(auto& c:columns)c={90.f,90,0,1};
  Gpu_Base_Region region;region.reset(1,-1,12);for(size_t c=0;c<1024;++c)region.profile(c,false,0,0,0,1,1);
  std::vector<uint32_t> words(9,0);words.insert(words.end(),region.data.begin(),region.data.end());
  upload(0,Res::OrePermutation,perm.data(),sizeof(perm));upload(1,Res::OreGradients,gradients.data(),sizeof(gradients));
  upload(2,Res::OreLattice,&node,sizeof(node));upload(3,Res::OreOctants,starts.data(),sizeof(starts));
  upload(4,Res::Columns,columns.data(),sizeof(columns));upload(5,Res::InputWords,words.data(),words.size()*4);
  VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};check(vkBeginCommandBuffer(cmd,&begin));
  std::array<int32_t,1> levels{0};std::array<uint32_t,10> ids{1,2,3,4,5,6,7,8,9,10};
  if(!runtime.recordPrepared(cmd,0,0,levels,-256,1024,ids,1,sources,216,4))throw std::runtime_error("Prepared dispatch rejected");
  auto result=runtime.result();VulkanDeviceBuffer readback;
  readback.create(gpu,device,65536,VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
  vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&barrier,0,nullptr,0,nullptr);
  VkBufferCopy copy{result.offset,0,65536};vkCmdCopyBuffer(cmd,result.buffer,readback.buffer(),1,&copy);
  check(vkEndCommandBuffer(cmd));VkQueue queue{};vkGetDeviceQueue(device,family,0,&queue);
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;
  VkFence fence{};VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};check(vkCreateFence(device,&fi,nullptr,&fence));
  check(vkQueueSubmit(queue,1,&submit,fence));check(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX));
  if(runtime.certificates()!=std::vector<uint32_t>{512})throw std::runtime_error("Incomplete certificate");
  std::array<uint32_t,16384> blocks{};readback.read(0,blocks.data(),sizeof(blocks));
  for(auto word:blocks)if(word!=0x00010001u)throw std::runtime_error("Expected V4 stone section");
  runtime.retire();vkDestroyFence(device,fence,nullptr);vkDestroyCommandPool(device,pool,nullptr);
  runtime.shutdown();runtime.initialize(gpu,device,argv[1]);
 }
 vkDestroyDevice(device,nullptr);vkDestroyInstance(instance,nullptr);
 std::cout<<"Vulkan column pipelines: initialize, river/cave, shutdown/reinitialize PASS\n";
}
