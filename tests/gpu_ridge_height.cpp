#include "world/generation/Climate_FP32.h"
#include "rendering/vulkan/worldgen/VulkanRidgeHeightBatch.h"
#include <vulkan/vulkan.h>
#include <iostream>
#include <fstream>
#include <array>
#include <vector>
#include <random>
#include <chrono>
#include <memory>
#include <string_view>
using namespace OptiCraft::Vulkan;
void ok(VkResult r){if(r!=VK_SUCCESS)throw std::runtime_error("Vulkan "+std::to_string(r));}
int main(int argc,char** argv){
 if(argc!=2&&argc!=3)return 1;
 const bool strictRequested=argc==3&&std::string_view(argv[2])=="strict";
 if(argc==3&&!strictRequested)return 1;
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
  VulkanRidgeHeightBatch producer;producer.initialize(phys,device,argv[1],VK_NULL_HANDLE,strictRequested);
  if(strictRequested){
   const bool supported=VulkanRidgeHeightBatch::supportsStrictFloat32(phys);
   if(producer.strictFloat32()!=supported)return 15;
   std::cout<<"strict FP32 "<<(producer.strictFloat32()?"active":"unsupported, verified exact fallback")<<std::endl;
  }
  std::mt19937 rng(1292347);uint64_t hash=1469598103934665603ULL;size_t checks=0,wrong=0,notReady=0;
  for(int batch=0;batch<20;++batch){
   auto t=std::make_unique<Gpu_Climate_Tables>();for(auto& n:t->permutation)n=rng()%2048;
   auto k=std::make_unique<Worldgen_FP32::Climate>(*t);k->useRidgeNoise(true);
   VulkanRidgeHeightBatch::Request req;req.worldEpoch=7+batch/4;req.requestId=batch+1;
   req.seeds=VulkanRidgeHeightBatch::deriveSeeds(*t);req.x=int(rng()%20000001)-10000000;req.z=int(rng()%20000001)-10000000;
   if(batch==0){req.x=-33;req.z=-1;}if(batch==1){req.x=0;req.z=0;}if(batch==2){req.x=90000000;req.z=-90000000;}
   req.step=4;req.width=batch<12?193:batch<16?64:81;req.height=batch<12?193:batch<16?16:81;req.minY=-256;req.maxY=511;
   auto invalid=req;invalid.width=0;if(invalid.valid()||producer.record(cmd,invalid))return 8;
   ok(vkResetFences(device,1,&fence));ok(vkResetCommandBuffer(cmd,0));
   VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};ok(vkBeginCommandBuffer(cmd,&begin));
   if(!producer.record(cmd,req)||!producer.busy()||producer.record(cmd,req))return 9;
   VulkanRidgeHeightBatch::Result result;
   if(producer.tryComplete(result))return 10; // recorded != submitted
   ok(vkEndCommandBuffer(cmd));VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;
   auto start=std::chrono::steady_clock::now();ok(vkQueueSubmit(queue,1,&submit,fence));producer.submitted(fence);
   bool duplicateRejected=false;try{producer.submitted(fence);}catch(const std::invalid_argument&){duplicateRejected=true;}
   if(!duplicateRejected)return 12;
   if(!producer.tryComplete(result)){++notReady;
       if(!producer.busy()||!result.heights.empty())return 13;
       ok(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX));
       if(!producer.tryComplete(result))return 14;
   }
   auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
   if(producer.busy()||result.request!=req||producer.tryComplete(result)||result.heights.size()!=size_t(req.width*req.height))return 11;
   std::vector<double> cpu(req.width);
   for(int z=0;z<req.height;++z){
    if(!k->ridgeHeightRow(req.x,req.z+4*z,4,-256,511,cpu)){
     // Non-x86 or unsupported AVX2: canonical scalar authority.
     for(int x=0;x<req.width;++x){Worldgen_FP32::Climate::Raw r{};for(int f:{2,3,5,6,7})r.value[f]=k->sampleFieldUncached(f,float(req.x+4*x),float(req.z+4*z));cpu[x]=std::floor(k->heightAt(r,-256,511));}
    }
    for(int x=0;x<req.width;++x){int n=result.heights[z*req.width+x];if(n!=int(cpu[x])){if(wrong<8)std::cerr<<"mismatch "<<batch<<" "<<x<<" "<<z<<" "<<n<<" "<<cpu[x]<<"\n";++wrong;}++checks;hash=(hash^uint32_t(n))*1099511628211ULL;}
   }
   std::cout<<"batch "<<batch<<" rect="<<req.width<<"x"<<req.height<<" gpu_submit_wait_ms="<<ms<<std::endl;
  }
  std::cout<<"checks="<<checks<<" wrong="<<wrong<<" pending_polls="<<notReady<<" hash="<<std::hex<<hash<<std::dec<<std::endl;result=wrong?6:0;
  producer.shutdown();
 }
 vkDestroyFence(device,fence,nullptr);vkDestroyCommandPool(device,pool,nullptr);vkDestroyDevice(device,nullptr);vkDestroyInstance(instance,nullptr);return result;
}
