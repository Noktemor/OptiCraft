#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include "rendering/vulkan/entities/FarItemQuad.h"
#include <vulkan/vulkan.h>
#include <vector>
#include <array>
#include <cstring>
#include <iostream>
#include <random>
#include <cassert>
using namespace OptiCraft::Vulkan;
void ok(VkResult x){if(x!=VK_SUCCESS)throw std::runtime_error("Vulkan "+std::to_string(x));}
int main(){
 VkApplicationInfo ai{VK_STRUCTURE_TYPE_APPLICATION_INFO};ai.apiVersion=VK_API_VERSION_1_2;
 VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ci.pApplicationInfo=&ai;
 VkInstance instance;ok(vkCreateInstance(&ci,nullptr,&instance));
 uint32_t n=0;ok(vkEnumeratePhysicalDevices(instance,&n,nullptr));if(!n)return 2;
 std::vector<VkPhysicalDevice> ps(n);ok(vkEnumeratePhysicalDevices(instance,&n,ps.data()));
 auto phys=ps[0];VkPhysicalDeviceProperties props;vkGetPhysicalDeviceProperties(phys,&props);std::cout<<props.deviceName<<'\n';
 uint32_t nq=0;vkGetPhysicalDeviceQueueFamilyProperties(phys,&nq,nullptr);std::vector<VkQueueFamilyProperties> qs(nq);vkGetPhysicalDeviceQueueFamilyProperties(phys,&nq,qs.data());
 uint32_t family=0;while(family<nq&&!(qs[family].queueFlags&VK_QUEUE_TRANSFER_BIT))++family;if(family==nq)return 3;
 float priority=1;VkDeviceQueueCreateInfo qc{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qc.queueFamilyIndex=family;qc.queueCount=1;qc.pQueuePriorities=&priority;
 VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qc;
 VkDevice device;ok(vkCreateDevice(phys,&dc,nullptr,&device));VkQueue queue;vkGetDeviceQueue(device,family,0,&queue);
 VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pc.queueFamilyIndex=family;
 VkCommandPool pool;ok(vkCreateCommandPool(device,&pc,nullptr,&pool));
 VkCommandBufferAllocateInfo ac{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ac.commandPool=pool;ac.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ac.commandBufferCount=1;
 VkCommandBuffer cmd;ok(vkAllocateCommandBuffers(device,&ac,&cmd));
 {
  constexpr size_t size=3000000,offset=13;std::mt19937 rng(31337);
  std::vector<std::byte> pilot(size,std::byte{0x83}),expected=pilot,out(size);
  std::vector<std::vector<std::byte>> data;std::vector<std::span<const std::byte>> views;
  size_t at=offset;for(int i=0;i<25;++i){data.emplace_back(i%3?100003+i:0);for(auto& b:data.back())b=std::byte(uint8_t(rng()));}
  for(auto& v:data){views.emplace_back(v);if(!v.empty())memcpy(expected.data()+at,v.data(),v.size());at+=v.size();}
  VulkanDeviceBuffer src,dst;src.create(phys,device,size,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  dst.create(phys,device,size,VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  src.write(0,pilot.data(),size);src.writeSegments(offset,views);src.writeSegments(size,{});
  bool rejected=false;try{src.writeSegments(size-2,views);}catch(const std::out_of_range&){rejected=true;}assert(rejected);
  VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};ok(vkBeginCommandBuffer(cmd,&begin));
  VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};b.srcAccessMask=VK_ACCESS_HOST_WRITE_BIT;b.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
  vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&b,0,nullptr,0,nullptr);
  VkBufferCopy region{0,0,size};vkCmdCopyBuffer(cmd,src.buffer(),dst.buffer(),1,&region);
  b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;b.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
  vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&b,0,nullptr,0,nullptr);
  ok(vkEndCommandBuffer(cmd));VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;
  ok(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));ok(vkQueueWaitIdle(queue));dst.read(0,out.data(),size);
  assert(out==expected);std::cout<<"3,000,000 bytes exact GPU transfer, "<<views.size()<<" spans incl empty, unaligned offset, rejected overflow unchanged PASS\n";
 }
 vkDestroyCommandPool(device,pool,nullptr);vkDestroyDevice(device,nullptr);vkDestroyInstance(instance,nullptr);
}
