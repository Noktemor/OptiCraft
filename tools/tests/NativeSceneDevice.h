#pragma once
#include "world/generation/Gpu_Tree_Overlay_Catalog.h"
#include "world/generation/Gpu_Native_Flora.h"
#include "rendering/vulkan/worldgen/VulkanRegionalWorldgen.h"
#include <fstream>
#include <functional>
// Real production overlay SPIR-V, immutable asset catalog and device-only
// regional records. No CPU-generated instance or decoration command inputs.
class NativeSceneDevice {
 using Buffer=OptiCraft::Vulkan::VulkanDeviceBuffer;
 VkDevice device_{};VkDescriptorSetLayout setLayout_{};VkDescriptorPool pool_{};VkDescriptorSet set_{};VkPipelineLayout layout_{};VkPipeline pipeline_{};
 std::array<Buffer,5> buffers_;Buffer readback_;uint32_t floraOffset_=0,villageOffset_=0;size_t levels_=0;
 static void checked(VkResult r){if(r!=VK_SUCCESS)throw std::runtime_error("Scene Vulkan error "+std::to_string(r));}
public:
 NativeSceneDevice(VkPhysicalDevice physical,VkDevice device,const std::filesystem::path& dir,size_t levels):device_(device),levels_(levels){
  const auto catalog=Gpu_Tree_Overlay::catalog_words();if(catalog.empty())throw std::runtime_error("Scene asset catalog unavailable");
  constexpr uint32_t treeOffset=146433;
  floraOffset_=treeOffset+uint32_t(catalog.size());villageOffset_=floraOffset_+4096;
  const size_t commandWords=villageOffset_+Gpu_Native_Flora::scene_offset+Gpu_Native_Flora::scene_words;
  const VkDeviceSize sizes[]{levels*65536,levels*32768,8192*12,commandWords*4,8192*4};
  for(size_t i=0;i<5;++i)buffers_[i].create(physical,device,sizes[i],VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT,i==2||i==3?VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT:VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,i==2||i==3?VK_MEMORY_PROPERTY_HOST_COHERENT_BIT:0);
  std::vector<uint32_t> tasks(8192*3),commands(commandWords);
  for(uint32_t group=0;group<8192;++group){tasks[group*3]=group;tasks[group*3+1]=group;tasks[group*3+2]=group+1;commands[group]=(group<<18)|Gpu_Native_Flora::scene_tag;}
  std::copy(catalog.begin(),catalog.end(),commands.begin()+treeOffset);
  buffers_[2].write(0,tasks.data(),tasks.size()*4);buffers_[3].write(0,commands.data(),commands.size()*4);
  readback_.create(physical,device,levels*98304+2304*16+2304*32*16,VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  std::array<VkDescriptorSetLayoutBinding,5> binding{};for(uint32_t i=0;i<5;++i)binding[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
  VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};sl.bindingCount=5;sl.pBindings=binding.data();checked(vkCreateDescriptorSetLayout(device,&sl,nullptr,&setLayout_));
  VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,5};VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};dp.maxSets=1;dp.poolSizeCount=1;dp.pPoolSizes=&size;checked(vkCreateDescriptorPool(device,&dp,nullptr,&pool_));
  VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};da.descriptorPool=pool_;da.descriptorSetCount=1;da.pSetLayouts=&setLayout_;checked(vkAllocateDescriptorSets(device,&da,&set_));
  std::array<VkDescriptorBufferInfo,5> infos;std::array<VkWriteDescriptorSet,5> writes{};
  for(uint32_t i=0;i<5;++i){infos[i]={buffers_[i].buffer(),0,buffers_[i].size()};writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;writes[i].dstSet=set_;writes[i].dstBinding=i;writes[i].descriptorCount=1;writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[i].pBufferInfo=&infos[i];}vkUpdateDescriptorSets(device,5,writes.data(),0,nullptr);
  VkPushConstantRange push{VK_SHADER_STAGE_COMPUTE_BIT,0,32};VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&setLayout_;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&push;checked(vkCreatePipelineLayout(device,&pl,nullptr,&layout_));
  std::ifstream source(dir/"worldgen_overlay.comp.spv",std::ios::binary|std::ios::ate);const auto bytes=source.tellg();if(!source||bytes<20||bytes%4)throw std::runtime_error("Scene SPIR-V missing");std::vector<uint32_t> code(size_t(bytes)/4);source.seekg(0);source.read(reinterpret_cast<char*>(code.data()),bytes);
  VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=size_t(bytes);sm.pCode=code.data();VkShaderModule module{};checked(vkCreateShaderModule(device,&sm,nullptr,&module));VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};cp.layout=layout_;cp.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;cp.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;cp.stage.module=module;cp.stage.pName="main";const auto status=vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&cp,nullptr,&pipeline_);vkDestroyShaderModule(device,module,nullptr);checked(status);
 }
 ~NativeSceneDevice(){if(pipeline_)vkDestroyPipeline(device_,pipeline_,nullptr);if(layout_)vkDestroyPipelineLayout(device_,layout_,nullptr);if(pool_)vkDestroyDescriptorPool(device_,pool_,nullptr);if(setLayout_)vkDestroyDescriptorSetLayout(device_,setLayout_,nullptr);}
 void record(VkCommandBuffer& cmd,OptiCraft::Vulkan::VulkanRegionalWorldgen& regional,OptiCraft::Vulkan::VulkanColumnMaterialRuntime& material,std::span<const int32_t> levels,int x,int z,const std::function<VkCommandBuffer(VkCommandBuffer)>& split){
  auto barrier=[&](VkPipelineStageFlags src,VkAccessFlags read,VkPipelineStageFlags dst,VkAccessFlags write){VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};b.srcAccessMask=read;b.dstAccessMask=write;vkCmdPipelineBarrier(cmd,src,dst,0,1,&b,0,nullptr,0,nullptr);};
  barrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT|VK_PIPELINE_STAGE_HOST_BIT,VK_ACCESS_MEMORY_WRITE_BIT|VK_ACCESS_HOST_WRITE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT);
  VkBufferCopy base{material.result().offset,0,levels_*65536};vkCmdCopyBuffer(cmd,material.result().buffer,buffers_[0].buffer(),1,&base);vkCmdFillBuffer(cmd,buffers_[1].buffer(),0,VK_WHOLE_SIZE,0);
  auto copy=[&](VkBuffer source,uint32_t offset,size_t words){VkBufferCopy c{0,uint64_t(offset)*4,words*4};vkCmdCopyBuffer(cmd,source,buffers_[3].buffer(),1,&c);};
  copy(regional.floraRecords(),floraOffset_,4096);copy(regional.villageCommands(),villageOffset_,Gpu_Native_Flora::village_words);copy(regional.oceanRecords(),villageOffset_+Gpu_Native_Flora::village_words,Gpu_Native_Flora::ocean_words);
  if(std::any_of(levels.begin(),levels.end(),[](int y){return y>=6;}))copy(regional.skyDecorRecords(),villageOffset_+Gpu_Native_Flora::village_words+Gpu_Native_Flora::ocean_words,Gpu_Native_Flora::sky_words);
  copy(regional.groundTreeRecords(),villageOffset_+Gpu_Native_Flora::ground_offset,Gpu_Native_Flora::ground_words);copy(regional.glowwoodRecords(),villageOffset_+Gpu_Native_Flora::glow_offset,Gpu_Native_Flora::glow_words);copy(regional.decorationScene(),villageOffset_+Gpu_Native_Flora::scene_offset,Gpu_Native_Flora::scene_words);
  barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
  for(uint32_t level=0;level<levels.size();++level){
   vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline_);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout_,0,1,&set_,0,nullptr);
   const uint32_t push[]{8192,level*16384,level*8192,floraOffset_,uint32_t(levels[level]*32),villageOffset_,uint32_t(x),uint32_t(z)};vkCmdPushConstants(cmd,layout_,VK_SHADER_STAGE_COMPUTE_BIT,0,32,push);vkCmdDispatch(cmd,128,1,1);
   barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
   if(split)cmd=split(cmd);
  }
  barrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_ACCESS_MEMORY_WRITE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_READ_BIT);
  VkBufferCopy b{0,0,levels_*65536},m{0,levels_*65536,levels_*32768},trees{0,levels_*98304,2304*16},glow{0,levels_*98304+2304*16,2304*32*16};
  vkCmdCopyBuffer(cmd,buffers_[0].buffer(),readback_.buffer(),1,&b);vkCmdCopyBuffer(cmd,buffers_[1].buffer(),readback_.buffer(),1,&m);vkCmdCopyBuffer(cmd,regional.groundTreeRecords(),readback_.buffer(),1,&trees);vkCmdCopyBuffer(cmd,regional.glowwoodRecords(),readback_.buffer(),1,&glow);
  barrier(VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_HOST_BIT,VK_ACCESS_HOST_READ_BIT);
 }
 std::pair<std::vector<uint32_t>,std::vector<uint32_t>> snapshot(size_t level)const{std::vector<uint32_t> b(16384),m(8192);readback_.read(level*65536,b.data(),65536);readback_.read(levels_*65536+level*32768,m.data(),32768);return {std::move(b),std::move(m)};}
 std::pair<size_t,size_t> counts()const{std::vector<int32_t> tree(2304*4),glow(2304*32*4);readback_.read(levels_*98304,tree.data(),tree.size()*4);readback_.read(levels_*98304+2304*16,glow.data(),glow.size()*4);size_t trees=0,glows=0;for(size_t i=0;i<2304;++i){trees+=tree[i*4+1]>=0;glows+=glow[i*128]<glow[i*128+1];}return {trees,glows};}
};
