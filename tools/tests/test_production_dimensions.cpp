// Real Vulkan smoke test: catches initialization failures hidden by CPU fallback.
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/generation/Gpu_Owned_Worldgen_Input.h"
#include "world/generation/Sky_FP32.h"
#include "world/generation/Cave_Network.h"
#include "world/generation/Generation_Overlay.h"
#include "NativeSceneDevice.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/generation/Village_Layout.h"
#include "rendering/vulkan/worldgen/VulkanRegionalWorldgen.h"
#include "rendering/vulkan/worldgen/VulkanColumnMaterialRuntime.h"
#include "world/generation/Climate_FP32.h"
#include "world/generation/Cave_Stamps_FP32.h"
#include <memory>
#include <cstring>
#include <algorithm>
#include <iostream>
#include <vector>
#include <stdexcept>
using namespace OptiCraft::Vulkan;
static void check(VkResult r){if(r!=VK_SUCCESS)throw std::runtime_error("Vulkan error "+std::to_string(r));}
int main(int argc,char** argv){
 if(argc!=2)return 2;
 Atlas_Registry::get_instance().load_all("assets/atlases",false);
 (void)Block_Registry::get_instance();
 VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.apiVersion=VK_API_VERSION_1_2;
 VkInstance instance{};VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ci.pApplicationInfo=&app;check(vkCreateInstance(&ci,nullptr,&instance));
 uint32_t count=0;check(vkEnumeratePhysicalDevices(instance,&count,nullptr));if(!count)return 77;
 std::vector<VkPhysicalDevice> physical(count);check(vkEnumeratePhysicalDevices(instance,&count,physical.data()));
 auto gpu=physical.front();VkPhysicalDeviceProperties deviceInfo{};vkGetPhysicalDeviceProperties(gpu,&deviceInfo);std::cout<<"Production test device: "<<deviceInfo.deviceName<<"\n"<<std::flush;uint32_t families=0;vkGetPhysicalDeviceQueueFamilyProperties(gpu,&families,nullptr);
 std::vector<VkQueueFamilyProperties> props(families);vkGetPhysicalDeviceQueueFamilyProperties(gpu,&families,props.data());
 uint32_t family=0;while(family<families && !(props[family].queueFlags&VK_QUEUE_COMPUTE_BIT))++family;if(family==families)return 77;
 float priority=1;VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qi.queueFamilyIndex=family;qi.queueCount=1;qi.pQueuePriorities=&priority;
  VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};di.queueCreateInfoCount=1;di.pQueueCreateInfos=&qi;
 VkDevice device{};check(vkCreateDevice(gpu,&di,nullptr,&device));


 size_t checked=0;const bool dense=std::getenv("OPTICRAFT_END_DENSE")!=nullptr;
 std::vector<Dimension_Id> dimensions=dense?std::vector<Dimension_Id>{Dimension_Id::End}:std::vector<Dimension_Id>{Dimension_Id::Flat_Test,Dimension_Id::Superflat,Dimension_Id::Void_Test,Dimension_Id::Nether,Dimension_Id::End};
 for(uint32_t seed:{123u,4202026u})for(auto id:dimensions){
  World_Generator generator("",seed,id);generator.set_generation_algorithm(4);Gpu_Dimension_Data data;
  if(!generator.export_gpu_dimension_tables(data))throw std::runtime_error("Dimension tables");
  VulkanColumnMaterialRuntime material;material.initialize(gpu,device,argv[1]);
  std::vector<std::pair<int,int>> origins{{0,0},{32,0},{-64,-64},{-160,384},{320,-352},{-256,-64},{-288,-96}};
  if(dense){origins.clear();for(int z=-512;z<=512;z+=32)for(int x=-512;x<=512;x+=32)origins.emplace_back(x,z);}
  for(auto origin:origins){
   VkCommandPool pool{};VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pi.queueFamilyIndex=family;check(vkCreateCommandPool(device,&pi,nullptr,&pool));
   VkCommandBuffer cmd{};VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ai.commandPool=pool;ai.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ai.commandBufferCount=1;check(vkAllocateCommandBuffers(device,&ai,&cmd));
   VkQueue queue{};vkGetDeviceQueue(device,family,0,&queue);VkFence fence{};VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};check(vkCreateFence(device,&fi,nullptr,&fence));
   for(int first=dense?0:Config::world_min_chunk_y;first<=(dense?3:Config::world_max_chunk_y);first+=9){
    std::vector<int> levels;for(int y=first;y<=(dense?3:Config::world_max_chunk_y)&&y<first+9;++y)levels.push_back(y);
    std::vector<Gpu_Owned_Worldgen_Input> prepared;if(!generator.prepare_owned_gpu_column(origin.first/32,origin.second/32,levels,prepared))throw std::runtime_error("Autonomous dimension preparation failed");
    check(vkResetCommandPool(device,pool,0));check(vkResetFences(device,1,&fence));VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};check(vkBeginCommandBuffer(cmd,&begin));
    if(!material.recordDimension(cmd,argv[1],data,origin.first/32,origin.second/32,levels,generator.get_dimension(),seed))throw std::runtime_error("Dimension rejected");
    VulkanDeviceBuffer readback;size_t bytes=levels.size()*65536;readback.create(gpu,device,bytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkBufferCopy copy{0,0,bytes};vkCmdCopyBuffer(cmd,material.result().buffer,readback.buffer(),1,&copy);check(vkEndCommandBuffer(cmd));VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;check(vkQueueSubmit(queue,1,&submit,fence));check(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX));
    if(material.certificates()!=std::vector<uint32_t>(levels.size(),512))throw std::runtime_error("Dimension certificates");
    std::vector<uint32_t> blocks(bytes/4);readback.read(0,blocks.data(),bytes);size_t mismatches=0;
    for(size_t l=0;l<levels.size();++l){
     Chunk_Block_Grid expectedChunk;generator.generate_chunk(expectedChunk,origin.first/32,levels[l],origin.second/32);
     for(int i=0;i<32768;++i){int x=origin.first+i%32,y=levels[l]*32+i/1024,z=origin.second+(i/32)%32;uint32_t actual=(blocks[l*16384+i/2]>>((i%2)*16))&65535u,expected=uint32_t(expectedChunk.get(i%32,i/1024,(i/32)%32));
     if(actual!=expected){if(mismatches<8)std::cerr<<"Dimension mismatch "<<generator.get_dimension().name<<" "<<x<<","<<y<<","<<z<<" GPU="<<actual<<" CPU="<<expected<<"\n";++mismatches;}}}
    if(mismatches)throw std::runtime_error("Dimension mismatches: "+std::to_string(mismatches));checked+=levels.size()*32768;material.retire();
   }
   std::cout<<"Dimension "<<generator.get_dimension().name<<" seed "<<seed<<" origin "<<origin.first<<","<<origin.second<<(dense?": occupied End Y exact\n":": ALL world Y exact\n")<<std::flush;
   vkDestroyFence(device,fence,nullptr);vkDestroyCommandPool(device,pool,nullptr);
  }
 }
 std::cout<<checked<<" specialized dimension blocks EXACT\n";
 vkDestroyDevice(device,nullptr);vkDestroyInstance(instance,nullptr);
}
