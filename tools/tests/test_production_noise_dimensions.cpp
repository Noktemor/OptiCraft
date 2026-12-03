// Real Vulkan smoke test: catches initialization failures hidden by CPU fallback.
#include "world/generation/World_Generator.h"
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

 struct Case {int rx,rz,x,z;bool sky;bool cave=false;Dimension_Id dimension=Dimension_Id::Single_Biome;Biome_Id biome=Biome_Id::Forest;};
 std::vector<Case> cases{{0,0,96,128,false},{-256,256,-160,384,false,false,Dimension_Id::Single_Biome,Biome_Id::Desert},{0,0,0,0,true,false,Dimension_Id::Single_Islands}};
 {
  World_Generator finder("",123,Dimension_Id::Single_Islands);finder.set_generation_algorithm(4);
  auto tables=std::make_unique<Gpu_Climate_Tables>();finder.export_gpu_climate_tables(*tables);
  auto climate=std::make_unique<Worldgen_FP32::Climate>(*tables);Worldgen_FP32::Sky sky(*climate,Config::world_min_y,Config::world_max_y);
  bool found=false;for(int z=-768;z<=768&&!found;z+=32)for(int x=-768;x<=768&&!found;x+=32){auto column=sky.skyColumn(x,z,123,Config::world_max_y,false);for(auto range:column.ranges)if(range.x<=range.y){auto& c=cases.back();c.x=x;c.z=z;c.rx=(x/256-int(x<0&&x%256!=0))*256;c.rz=(z/256-int(z<0&&z%256!=0))*256;found=true;break;}}
  if(!found)throw std::runtime_error("No occupied islands fixture");
 }
 for(auto test:cases){
  auto origin=std::pair{test.rx,test.rz};
  constexpr uint32_t seed=123;
  World_Generator generator("",seed,test.dimension);generator.set_biome(test.biome);generator.set_generation_algorithm(4);
  auto climate=std::make_unique<Gpu_Climate_Tables>();Gpu_Noise_Tables cave,noise;Gpu_Cave_Dispatch::Tables cave2D;
  if(!generator.export_gpu_climate_tables(*climate)||!generator.export_gpu_noise_tables(noise)||!generator.export_gpu_cave_seed_tables(cave,cave2D))return 1;
  VulkanRegionalWorldgen runtime;runtime.initialize(gpu,device,argv[1],*climate,cave,cave2D);runtime.configure(generator.get_dimension(),uint32_t(test.biome));
  VulkanColumnMaterialRuntime material;material.initialize(gpu,device,argv[1]);
  using R=VulkanColumnMaterialRuntime;using Res=R::Resource;R::Sources sources{};std::array<VulkanDeviceBuffer,4> ore;
  std::array<Gpu_Fp32_Material::Gradient,2048> gradients;std::vector<Gpu_Fp32_Material::Node> nodes;
  if(!Gpu_Fp32_Material::encode(noise,gradients,nodes))return 2;
  auto upload=[&](size_t i,Res r,const void* data,size_t bytes){ore[i].create(gpu,device,bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);ore[i].write(0,data,bytes);sources[size_t(r)]={ore[i].buffer(),0,bytes,bytes};};
  upload(0,Res::OrePermutation,noise.permutation.data(),sizeof(noise.permutation));upload(1,Res::OreGradients,gradients.data(),sizeof(gradients));upload(2,Res::OreLattice,nodes.data(),nodes.size()*sizeof(nodes[0]));upload(3,Res::OreOctants,noise.starts.data(),sizeof(noise.starts));
  VkCommandPool pool{};VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pi.queueFamilyIndex=family;check(vkCreateCommandPool(device,&pi,nullptr,&pool));
  VkCommandBuffer cmd{};VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ai.commandPool=pool;ai.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ai.commandBufferCount=1;check(vkAllocateCommandBuffers(device,&ai,&cmd));
  VkQueue queue{};vkGetDeviceQueue(device,family,0,&queue);
  std::vector<VkCommandBuffer> segments;
  std::function<VkCommandBuffer(VkCommandBuffer)> split=[&](VkCommandBuffer previous){
   VkCommandBuffer next{};check(vkAllocateCommandBuffers(device,&ai,&next));segments.push_back(previous);check(vkEndCommandBuffer(previous));
   VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&previous;check(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));
   VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;check(vkBeginCommandBuffer(next,&begin));return next;
  };
  runtime.setSubmissionBoundary(split);
  std::array<int32_t,9> levels=test.cave?std::array<int32_t,9>{-8,-5,-4,-3,-2,-1,0,1,2}:test.sky?std::array<int32_t,9>{6,7,8,9,10,11,12,20,32}:std::array<int32_t,9>{-8,-5,-4,-2,-1,0,1,2,3};
  const auto [first,last]=std::minmax_element(levels.begin(),levels.end());runtime.setDecorationInterval(*first*32,*last*32+31);
  NativeSceneDevice scene(gpu,device,argv[1],levels.size());
  std::array<uint32_t,10> ids{uint32_t(Block_Types::Stone),uint32_t(Block_Types::Deep_Stone),uint32_t(Block_Types::Rare_Mineral),uint32_t(Block_Types::Diamond_Ore),uint32_t(Block_Types::Gold_Ore),uint32_t(Block_Types::Copper_Ore),uint32_t(Block_Types::Lapis_Ore),uint32_t(Block_Types::Coal_Ore),uint32_t(Block_Types::Iron_Ore),uint32_t(Block_Types::Mossy_Stone)};
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};check(vkBeginCommandBuffer(cmd,&bi));
  int cx=test.x,cz=test.z;
  if(!runtime.record(cmd,origin.first,origin.second,cx,cz,seed,63,Config::world_min_y,Config::world_max_y,seed)||!runtime.recordBase(cmd,material,levels,ids,uint32_t(Block_Types::Water),uint32_t(Block_Types::Mantle_Stone),nodes.size(),sources))throw std::runtime_error("Production autonomous recording failed");
  scene.record(cmd,runtime,material,levels,cx,cz,split);
  VulkanDeviceBuffer readback;constexpr size_t graphBytes=768*768*12,profileBytes=256*256*24;
  constexpr size_t haloBytes=80928*4;
  const size_t blockBytes=levels.size()*65536;
  constexpr size_t villageBytes=VulkanRegionalWorldgen::villageWords*4;
  readback.create(gpu,device,blockBytes+graphBytes+profileBytes+villageBytes+haloBytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};mb.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;mb.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&mb,0,nullptr,0,nullptr);
  VkBufferCopy copy{0,0,blockBytes};vkCmdCopyBuffer(cmd,material.result().buffer,readback.buffer(),1,&copy);
  VkBufferCopy graphCopy{0,blockBytes,graphBytes},profileCopy{0,blockBytes+graphBytes,profileBytes};
  vkCmdCopyBuffer(cmd,runtime.riverGraph(),readback.buffer(),1,&graphCopy);vkCmdCopyBuffer(cmd,runtime.riverProfiles(),readback.buffer(),1,&profileCopy);
  VkBufferCopy villagesCopy{0,blockBytes+graphBytes+profileBytes,villageBytes};vkCmdCopyBuffer(cmd,runtime.villageCommands(),readback.buffer(),1,&villagesCopy);
  VkBufferCopy haloCopy{0,blockBytes+graphBytes+profileBytes+villageBytes,haloBytes};vkCmdCopyBuffer(cmd,runtime.decorationCaveKinds(),readback.buffer(),1,&haloCopy);check(vkEndCommandBuffer(cmd));
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.commandBufferCount=1;si.pCommandBuffers=&cmd;VkFence fence{};VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};check(vkCreateFence(device,&fi,nullptr,&fence));check(vkQueueSubmit(queue,1,&si,fence));check(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX));
  if(segments.empty())throw std::runtime_error("Production chain did not split submissions");
  std::cout<<"Production bounded queue submissions: "<<segments.size()+1<<"\n"<<std::flush;
  if(!runtime.complete()||material.certificates()!=std::vector<uint32_t>(levels.size(),512))throw std::runtime_error("Production certificates incomplete");
  std::vector<uint32_t> blocks(levels.size()*16384);readback.read(0,blocks.data(),blockBytes);
  size_t mismatches=0;
  for(size_t level=0;level<levels.size();++level)for(int i=0;i<32768;++i){
   auto actual=(blocks[level*16384+i/2]>>((i%2)*16))&65535u;
   auto expected=uint32_t(generator.get_block(cx+i%32,levels[level]*32+i/1024,cz+(i/32)%32));
   if(actual!=expected){if(mismatches<12)std::cerr<<"Mismatch "<<cx+i%32<<","<<levels[level]*32+i/1024<<","<<cz+(i/32)%32<<" gpu="<<actual<<" cpu="<<expected<<"\n";++mismatches;}
  }
  if(mismatches)throw std::runtime_error("Production base mismatches: "+std::to_string(mismatches));
  std::cout<<"Dimension "<<generator.get_dimension().name<<" biome "<<uint32_t(test.biome)<<" Production seed "<<seed<<" origin "<<origin.first<<","<<origin.second<<": "<<levels.size()*32768<<" exact autonomous base blocks\n"<<std::flush;
  const auto [treeCount,glowCount]=scene.counts();
  std::cout<<"GPU-selected ground trees="<<treeCount<<", Glowwood anchors="<<glowCount<<"\n"<<std::flush;
  size_t sceneMismatches=0;
  for(size_t level=0;level<levels.size();++level){
   std::vector<uint16_t> expected(32768);std::vector<uint8_t> metadata(32768);for(int i=0;i<32768;++i)expected[i]=uint16_t(blocks[level*16384+i/2]>>((i%2)*16));
   std::vector<uint32_t> ops;Generation_Overlay overlay(cx/32,levels[level],cz/32,ops);collect_generation_overlay(generator,overlay);
   overlay.replay([&](int x,int y,int z,Block_Types type){const int i=y*1024+z*32+x;const auto id=uint16_t(type);if(expected[i]!=id){expected[i]=id;metadata[i]=0;}},[&](int x,int y,int z,uint8_t meta){metadata[y*1024+z*32+x]=meta;});
   auto [actual,actualMeta]=scene.snapshot(level);
   for(int i=0;i<32768;++i){uint16_t id=uint16_t(actual[i/2]>>((i%2)*16));uint8_t meta=uint8_t(actualMeta[i/4]>>((i%4)*8));if(id!=expected[i]||meta!=metadata[i]){if(sceneMismatches<12)std::cerr<<"Scene mismatch "<<cx+i%32<<","<<levels[level]*32+i/1024<<","<<cz+(i/32)%32<<" gpu="<<id<<"/"<<unsigned(meta)<<" cpu="<<expected[i]<<"/"<<unsigned(metadata[i])<<"\n";++sceneMismatches;}}
  }
  if(sceneMismatches)throw std::runtime_error("Autonomous complete scene mismatches: "+std::to_string(sceneMismatches));
  std::cout<<levels.size()*32768<<" complete scene block/meta pairs EXACT\n"<<std::flush;
  runtime.retire();material.retire();vkDestroyFence(device,fence,nullptr);vkDestroyCommandPool(device,pool,nullptr);
 }
 vkDestroyDevice(device,nullptr);vkDestroyInstance(instance,nullptr);
}
