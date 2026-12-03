// Real Vulkan smoke test: catches initialization failures hidden by CPU fallback.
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
 VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.apiVersion=VK_API_VERSION_1_2;
 VkInstance instance{};VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ci.pApplicationInfo=&app;check(vkCreateInstance(&ci,nullptr,&instance));
 uint32_t count=0;check(vkEnumeratePhysicalDevices(instance,&count,nullptr));if(!count)return 77;
 std::vector<VkPhysicalDevice> physical(count);check(vkEnumeratePhysicalDevices(instance,&count,physical.data()));
 auto gpu=physical.front();VkPhysicalDeviceProperties deviceInfo{};vkGetPhysicalDeviceProperties(gpu,&deviceInfo);std::cerr<<"Regional test device: "<<deviceInfo.deviceName<<"\n";uint32_t families=0;vkGetPhysicalDeviceQueueFamilyProperties(gpu,&families,nullptr);
 std::vector<VkQueueFamilyProperties> props(families);vkGetPhysicalDeviceQueueFamilyProperties(gpu,&families,props.data());
 uint32_t family=0;while(family<families && !(props[family].queueFlags&VK_QUEUE_COMPUTE_BIT))++family;if(family==families)return 77;
 float priority=1;VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qi.queueFamilyIndex=family;qi.queueCount=1;qi.pQueuePriorities=&priority;
 VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};di.queueCreateInfoCount=1;di.pQueueCreateInfos=&qi;
 VkDevice device{};check(vkCreateDevice(gpu,&di,nullptr,&device));

 {
  auto climate=std::make_unique<Gpu_Climate_Tables>();
  Gpu_Noise_Tables noise;noise.nodes.resize(1);noise.starts.fill(-1);
  Gpu_Cave_Dispatch::Tables cave2D{};
  VulkanRegionalWorldgen runtime;runtime.initialize(gpu,device,argv[1],*climate,noise,cave2D);
  VkCommandPool pool{};VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pi.queueFamilyIndex=family;check(vkCreateCommandPool(device,&pi,nullptr,&pool));
  VkCommandBuffer cmd{};VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ai.commandPool=pool;ai.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ai.commandBufferCount=1;check(vkAllocateCommandBuffers(device,&ai,&cmd));
  // Exercise the same bounded queue submissions as the game. A single
  // regional submission can trip the Intel watchdog after halo generation.
  VkQueue queue{};vkGetDeviceQueue(device,family,0,&queue);
  runtime.enableSegmentPolicies();
  runtime.enableReusableFloodSegments();
  VkFence segmentFence{};VkFenceCreateInfo segmentFi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};check(vkCreateFence(device,&segmentFi,nullptr,&segmentFence));
  std::array<uint32_t,81> probePlan{};std::array<bool,9> floodDone{};bool planReady=false,forceNeighbor=false;size_t skipped=0,neighborCopies=0;
  runtime.setSubmissionBoundary([&](VkCommandBuffer previous){
   check(vkEndCommandBuffer(previous));
   VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&previous;
   const auto policy=runtime.segmentPolicy();
   for(uint32_t repeat=0;repeat<policy.repeats;++repeat){
    bool needsNeighbor=false;if(planReady)for(size_t i=0;i<9;++i)if(i!=4 && probePlan[i*9])needsNeighbor=true;
    if((policy.neighborCopy && planReady && !needsNeighbor) || (policy.region>=0 && planReady && probePlan[size_t(policy.region)*9]==0) ||
       (policy.flood>=0 && floodDone[policy.flood])){skipped+=policy.repeats-repeat;break;}
    if(policy.neighborCopy)++neighborCopies;
    check(vkResetFences(device,1,&segmentFence));check(vkQueueSubmit(queue,1,&submit,segmentFence));
    check(vkWaitForFences(device,1,&segmentFence,VK_TRUE,UINT64_MAX));
    if(policy.plan){probePlan=runtime.readProbePlan();planReady=true;if(forceNeighbor)probePlan[0]=583;}
    if(policy.flood>=0){const auto progress=runtime.readFloodProgress();floodDone[policy.flood]=progress[0]||progress[1];}
   }
   VkCommandBuffer next{};check(vkAllocateCommandBuffers(device,&ai,&next));
   VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};check(vkBeginCommandBuffer(next,&begin));
   return next;
  });
  VulkanColumnMaterialRuntime material;material.initialize(gpu,device,argv[1]);
  using R=VulkanColumnMaterialRuntime;using Res=R::Resource;
  R::Sources sources{};std::array<VulkanDeviceBuffer,4> ore;
  std::array<Gpu_Fp32_Material::Gradient,2048> gradients{};Gpu_Fp32_Material::Node node{};
  auto upload=[&](size_t i,Res r,const void* data,size_t bytes){ore[i].create(gpu,device,bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);ore[i].write(0,data,bytes);sources[size_t(r)]={ore[i].buffer(),0,bytes,bytes};};
  upload(0,Res::OrePermutation,noise.permutation.data(),sizeof(noise.permutation));upload(1,Res::OreGradients,gradients.data(),sizeof(gradients));upload(2,Res::OreLattice,&node,sizeof(node));upload(3,Res::OreOctants,noise.starts.data(),sizeof(noise.starts));
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};check(vkBeginCommandBuffer(cmd,&bi));
  if(!runtime.record(cmd,0,0,96,128,42,100,-256,1024))throw std::runtime_error("Region rejected");
  std::array<int32_t,1> levels{0};std::array<uint32_t,10> ids{1,2,3,4,5,6,7,8,9,10};
  if(!runtime.recordBase(cmd,material,levels,ids,12,13,1,sources))throw std::runtime_error("Autonomous material recording rejected");
  VulkanDeviceBuffer readback;constexpr size_t graphBytes=768*768*12,atlasBytes=896*896*4,stampBytes=65535*32;
  readback.create(gpu,device,graphBytes+atlasBytes+stampBytes+65536,VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};mb.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;mb.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
  vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&mb,0,nullptr,0,nullptr);
  VkBufferCopy a{0,0,graphBytes},b{0,graphBytes,atlasBytes},c{0,graphBytes+atlasBytes,stampBytes};
  vkCmdCopyBuffer(cmd,runtime.riverGraph(),readback.buffer(),1,&a);vkCmdCopyBuffer(cmd,runtime.heightAtlas(),readback.buffer(),1,&b);vkCmdCopyBuffer(cmd,runtime.caveStamps(),readback.buffer(),1,&c);
  VkBufferCopy blocksCopy{0,graphBytes+atlasBytes+stampBytes,65536};vkCmdCopyBuffer(cmd,material.result().buffer,readback.buffer(),1,&blocksCopy);
  check(vkEndCommandBuffer(cmd));
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.commandBufferCount=1;si.pCommandBuffers=&cmd;
  VkFence fence{};VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};check(vkCreateFence(device,&fi,nullptr,&fence));
  check(vkQueueSubmit(queue,1,&si,fence));check(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX));
  if(!runtime.complete()){for(auto v:runtime.completionStatus())std::cerr<<v<<",";throw std::runtime_error("Incomplete GPU region");}
  auto cpu=std::make_unique<Worldgen_FP32::Climate>(*climate);int h=cpu->height(0,0,-256,1024);if(h>100)throw std::runtime_error("Test sea too low");
  std::vector<int32_t> graph(768*768*3),atlas(896*896);readback.read(0,graph.data(),graphBytes);readback.read(graphBytes,atlas.data(),atlasBytes);
  for(size_t i=0;i<graph.size();i+=3)if(graph[i]!=1||graph[i+1]||graph[i+2])throw std::runtime_error("Graph differs from constant-field CPU");
  for(int y:atlas)if(y!=h)throw std::runtime_error("GPU atlas differs from shared CPU terrain");
  Worldgen_FP32::CaveStamps stamps(noise,atlas,0,0,96,128);stamps.generate(42);
  if(stamps.stamps.size()!=runtime.stampCount())throw std::runtime_error("Stamp count differs");
  std::vector<Gpu_Cave_Dispatch::Stamp> actual(runtime.stampCount());readback.read(graphBytes+atlasBytes,actual.data(),actual.size()*32);
  auto less=[](const auto& a,const auto& b){return std::memcmp(&a,&b,32)<0;};std::sort(actual.begin(),actual.end(),less);std::sort(stamps.stamps.begin(),stamps.stamps.end(),less);
  if(std::memcmp(actual.data(),stamps.stamps.data(),actual.size()*32))throw std::runtime_error("GPU stamps differ from CPU");
  if(material.certificates()!=std::vector<uint32_t>{512})throw std::runtime_error("Autonomous material certificate incomplete");
  std::vector<uint32_t> blocks(16384);readback.read(graphBytes+atlasBytes+stampBytes,blocks.data(),65536);
  for(int i=0;i<32768;++i){int x=96+i%32,z=128+(i/32)%32,y=i/1024;bool carved=false;
   for(const auto& stamp:stamps.stamps){
    if(stamp.type>=2||y>h-(stamp.type==1?0:5))continue;
    float dx=(float(x)+0.5f-stamp.x)/stamp.rxz,dz=(float(z)+0.5f-stamp.z)/stamp.rxz,dy=(float(y)+0.5f-stamp.y)/stamp.ry;
    if(dx*dx+dy*dy+dz*dz<=1.f){carved=true;break;}
   }
   uint32_t expected=carved?0u:1u;
   if(((blocks[i/2]>>((i%2)*16))&65535u)!=expected)throw std::runtime_error("Autonomous block differs from CPU composition");
  }
  if(!skipped)throw std::runtime_error("No inert regional segments skipped");
  std::cout<<"Skipped inert regional segments: "<<skipped<<"\n";
  std::cout<<"32768 autonomous base blocks exact; GPU certificate complete\n";
  std::cout<<"Native GPU regional chain: 589824 graph cells, 802816 heights, "<<actual.size()<<" stamps exact; no regional CPU uploads\n";
  // Reuse the finished regional graph/atlas for a neighbouring column. The
  // immutable region survives retire; per-column stamps and layers must refresh.
  runtime.retire();material.retire();check(vkResetCommandPool(device,pool,0));check(vkResetFences(device,1,&fence));
  planReady=false;forceNeighbor=true;floodDone.fill(false);const auto copiesBefore=neighborCopies;
  check(vkBeginCommandBuffer(cmd,&bi));
  if(!runtime.record(cmd,0,0,128,128,42,100,-256,1024))throw std::runtime_error("Cached region rejected");
  vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&mb,0,nullptr,0,nullptr);
  vkCmdCopyBuffer(cmd,runtime.caveStamps(),readback.buffer(),1,&c);
  vkCmdCopyBuffer(cmd,runtime.riverGraph(),readback.buffer(),1,&a);check(vkEndCommandBuffer(cmd));
  check(vkQueueSubmit(queue,1,&si,fence));check(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX));
  if(!runtime.complete())throw std::runtime_error("Cached region incomplete");
  if(neighborCopies-copiesBefore!=2)throw std::runtime_error("Neighbor preservation/restoration not exercised");
  std::vector<int32_t> restored(graph.size());readback.read(0,restored.data(),graphBytes);
  if(restored!=graph)throw std::runtime_error("Neighbor work corrupted cached river graph");
  std::cout<<"Forced neighbor work preserved cached graph exactly\n";
  Worldgen_FP32::CaveStamps neighbor(noise,atlas,0,0,128,128);neighbor.generate(42);
  if(neighbor.stamps.size()!=runtime.stampCount())throw std::runtime_error("Cached region used stale stamp count");
  actual.resize(runtime.stampCount());readback.read(graphBytes+atlasBytes,actual.data(),actual.size()*32);
  std::sort(actual.begin(),actual.end(),less);std::sort(neighbor.stamps.begin(),neighbor.stamps.end(),less);
  if(std::memcmp(actual.data(),neighbor.stamps.data(),actual.size()*32))throw std::runtime_error("Cached region used stale stamps");
  std::cout<<"Adjacent column reused region; regenerated stamps exact\n";
  // Traverse region boundaries and return. The new region must reuse the
  // overlapping atlas; the return must skip the entire central producer.
  auto visit=[&](int rx,int rz,int cx,int cz,bool withMaterial,uint32_t seed=0){
   runtime.retire();material.retire();check(vkResetCommandPool(device,pool,0));check(vkResetFences(device,1,&fence));
   planReady=false;forceNeighbor=false;floodDone.fill(false);check(vkBeginCommandBuffer(cmd,&bi));
   if(!runtime.record(cmd,rx,rz,cx,cz,42,100,-256,1024,seed))throw std::runtime_error("Archive traversal rejected");
   if(withMaterial&&!runtime.recordBase(cmd,material,levels,ids,12,13,1,sources))throw std::runtime_error("Restored material rejected");
   vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&mb,0,nullptr,0,nullptr);
   vkCmdCopyBuffer(cmd,runtime.riverGraph(),readback.buffer(),1,&a);vkCmdCopyBuffer(cmd,runtime.heightAtlas(),readback.buffer(),1,&b);
   if(withMaterial)vkCmdCopyBuffer(cmd,material.result().buffer,readback.buffer(),1,&blocksCopy);
   check(vkEndCommandBuffer(cmd));check(vkQueueSubmit(queue,1,&si,fence));check(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX));
   if(!runtime.complete())throw std::runtime_error("Archive traversal incomplete");
   std::vector<int32_t> g(graph.size()),heights(atlas.size());readback.read(0,g.data(),graphBytes);readback.read(graphBytes,heights.data(),atlasBytes);
   if(g!=graph||heights!=atlas)throw std::runtime_error("Archived or overlapping GPU region differs from CPU");
   if(withMaterial){std::vector<uint32_t> restoredBlocks(blocks.size());readback.read(graphBytes+atlasBytes+stampBytes,restoredBlocks.data(),65536);if(restoredBlocks!=blocks)throw std::runtime_error("Restored region block output differs");}
  };
  const auto before=runtime.regionCacheStats();
  visit(256,0,352,128,false);
  const auto afterB=runtime.regionCacheStats();
  if(afterB.builds!=before.builds+1||afterB.saves!=before.saves+1||afterB.atlasReusedSamples-before.atlasReusedSamples!=640u*896u)throw std::runtime_error("Axial atlas reuse missing");
  visit(0,0,96,128,true);
  const auto afterA=runtime.regionCacheStats();
  if(afterA.restores!=afterB.restores+1||afterA.builds!=afterB.builds)throw std::runtime_error("Expected full region cache hit");
  visit(-256,-256,-160,-128,false);
  const auto afterC=runtime.regionCacheStats();
  if(afterC.atlasReusedSamples-afterA.atlasReusedSamples!=640u*640u)throw std::runtime_error("Diagonal atlas reuse missing");
  visit(-256,-256,-160,-128,false,1);
  const auto afterSeed=runtime.regionCacheStats();
  if(afterSeed.builds!=afterC.builds+1||afterSeed.atlasReusedSamples!=afterC.atlasReusedSamples)throw std::runtime_error("Cross-seed cache reuse");
  std::cout<<"Region archive restore exact (graph, atlas and 32768 blocks); reused axial 573440 and diagonal 409600 heights; seed invalidation exact\n";
  runtime.retire();vkDestroyFence(device,segmentFence,nullptr);vkDestroyFence(device,fence,nullptr);vkDestroyCommandPool(device,pool,nullptr);
 }
 vkDestroyDevice(device,nullptr);vkDestroyInstance(instance,nullptr);
}
