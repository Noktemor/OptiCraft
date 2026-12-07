#include "rendering/vulkan/worldgen/VulkanRegionalWorldgen.h"
#include "rendering/vulkan/worldgen/RegionalFloodSchedule.h"
#include <fstream>
#include <algorithm>
#include <vector>
#include <stdexcept>
namespace OptiCraft::Vulkan {
namespace {
void check(VkResult r){if(r!=VK_SUCCESS)throw VulkanBufferError(r,"Regional worldgen");}
// Only invocation zero advances the ordered flood. The larger budget keeps
// the same per-action ordering while amortizing barriers/fence scheduling.
constexpr uint32_t N=RegionalFloodSchedule::cells,Capacity=65535,
                   Budget=RegionalFloodSchedule::actionsPerDispatch;
void hostRead(VkCommandBuffer cmd){
 VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;b.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
 vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&b,0,nullptr,0,nullptr);
}
void dependency(VkCommandBuffer cmd){
 VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};b.srcAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;b.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;
 vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,1,&b,0,nullptr,0,nullptr);
}
}
void VulkanRegionalWorldgen::makePass(size_t i,const std::filesystem::path& dir,const char* name,uint32_t first,uint32_t count,uint32_t push){
 auto& p=passes_[i];std::vector<VkDescriptorSetLayoutBinding> bindings;
 for(uint32_t k=0;k<count;++k)bindings.push_back({first+k,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr});
 VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};dl.bindingCount=count;dl.pBindings=bindings.data();check(vkCreateDescriptorSetLayout(device_,&dl,nullptr,&p.setLayout));
 VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};da.descriptorPool=pool_;da.descriptorSetCount=1;da.pSetLayouts=&p.setLayout;check(vkAllocateDescriptorSets(device_,&da,&p.set));
 VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,push};VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&p.setLayout;pl.pushConstantRangeCount=push?1:0;pl.pPushConstantRanges=push?&range:nullptr;check(vkCreatePipelineLayout(device_,&pl,nullptr,&p.layout));
 std::ifstream f(dir/(std::string(name)+".spv"),std::ios::binary|std::ios::ate);auto bytes=f.tellg();if(!f||bytes<20||bytes%4)throw std::runtime_error("Regional SPIR-V missing");
 std::vector<uint32_t> code(size_t(bytes)/4);f.seekg(0);if(!f.read(reinterpret_cast<char*>(code.data()),bytes))throw std::runtime_error("Regional SPIR-V read failed");
 VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=size_t(bytes);sm.pCode=code.data();VkShaderModule module{};check(vkCreateShaderModule(device_,&sm,nullptr,&module));
 VkComputePipelineCreateInfo pc{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};pc.flags=VK_PIPELINE_CREATE_DISPATCH_BASE_BIT;pc.layout=p.layout;pc.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;pc.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;pc.stage.module=module;pc.stage.pName="main";
 auto result=vkCreateComputePipelines(device_,VK_NULL_HANDLE,1,&pc,nullptr,&p.pipeline);vkDestroyShaderModule(device_,module,nullptr);check(result);
}
void VulkanRegionalWorldgen::bind(size_t pass,uint32_t first,std::initializer_list<Buffer> names){
 std::vector<VkDescriptorBufferInfo> info;for(auto n:names)info.push_back({buffers_[n].buffer(),0,buffers_[n].size()});
 std::vector<VkWriteDescriptorSet> writes;
 for(size_t k=0;k<info.size();++k){VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.dstSet=passes_[pass].set;w.dstBinding=first+uint32_t(k);w.descriptorCount=1;w.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w.pBufferInfo=&info[k];writes.push_back(w);}
 vkUpdateDescriptorSets(device_,uint32_t(writes.size()),writes.data(),0,nullptr);
}
void VulkanRegionalWorldgen::initialize(VkPhysicalDevice physical,VkDevice device,const std::filesystem::path& dir,const Gpu_Climate_Tables& climate,const Gpu_Noise_Tables& noise,const Gpu_Cave_Dispatch::Tables& cave2D){
 if(device_||!physical||!device)throw std::invalid_argument("Regional device");
 std::array<Gpu_Fp32_Material::Gradient,2048> gradients;std::vector<Gpu_Fp32_Material::Node> nodes;
 if(!Gpu_Fp32_Material::encode(noise,gradients,nodes))throw std::invalid_argument("Regional cave tables");
 VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(physical,&props);
 if(props.limits.maxStorageBufferRange<N*16ull||props.limits.maxPerStageDescriptorStorageBuffers<8||props.limits.maxDescriptorSetStorageBuffers<8||props.limits.maxComputeWorkGroupCount[0]<12544||props.limits.maxComputeWorkGroupInvocations<64||props.limits.maxComputeWorkGroupSize[0]<64||props.limits.maxPushConstantsSize<40)throw std::runtime_error("Regional device limits");
 physical_=physical;device_=device;
 try{
  VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,199};VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};dp.maxSets=35;dp.poolSizeCount=1;dp.pPoolSizes=&size;check(vkCreateDescriptorPool(device_,&dp,nullptr,&pool_));
  auto allocate=[&](Buffer b,uint64_t bytes,bool upload=false){buffers_[b].create(physical_,device_,bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,upload?VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT:VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,upload?VK_MEMORY_PROPERTY_HOST_COHERENT_BIT:0);};
  auto table=[&](Buffer b,const void* data,size_t bytes){allocate(b,bytes,true);buffers_[b].write(0,data,bytes);};
  table(CP,climate.permutation.data(),sizeof(climate.permutation));table(CG,climate.gradient.data(),sizeof(climate.gradient));table(CL,climate.lattice.data(),sizeof(climate.lattice));
  table(NP,noise.permutation.data(),sizeof(noise.permutation));table(NG,gradients.data(),sizeof(gradients));table(NN,nodes.data(),nodes.size()*sizeof(nodes[0]));table(NS,noise.starts.data(),sizeof(noise.starts));
  for(auto b:{Height,Horizontal,Smooth})allocate(b,N*4ull);
  allocate(Coarse,193*193*4);allocate(Cells,N*16ull);allocate(Scratch,N*12ull+((N+31)/32)*4ull);allocate(Basins,N*16ull);allocate(FloodState,32);allocate(Graph,N*12ull);allocate(River,N*8ull);allocate(Profiles,256*256*24);allocate(Atlas,896*896*4);allocate(Stamps,Capacity*32ull);allocate(CaveState,8);allocate(Readback,60,true);
  table(C2P,cave2D.permutation.data(),sizeof(cave2D.permutation));table(C2G,cave2D.gradient.data(),sizeof(cave2D.gradient));table(C2L,cave2D.lattice.data(),sizeof(cave2D.lattice));
  allocate(CaveHeights,34*34*4);allocate(Masks,8992*8);allocate(Kinds,35968*4);allocate(Dispatch,12);allocate(Raw,1089*32);allocate(Terrain,1024*32);allocate(Layers,1024*16);allocate(SkyRanges,1024*19*8);allocate(SkyLevels,9*4,true);allocate(FloraRecords,1024*16);
  allocate(GroundRecords,2304*16);allocate(GlowRecords,2304*32*16);allocate(SceneRecords,(4+2304*2)*4);allocate(DecorColumns,2304*16);allocate(DecorRivers,2304*24);allocate(DecorStamps,Capacity*32ull);allocate(DecorState,8);allocate(DecorHeights,2500*4);allocate(DecorMasks,53952*4);allocate(DecorKinds,80928*4);allocate(DecorDispatch,12);
  allocate(SkyDecorRecords,2304*64);allocate(OceanRecords,1296*16);allocate(VCells,4*16);allocate(VCandidates,4*16);allocate(VQueries,36*16);allocate(VResponses,36*8);allocate(VSites,4*16);allocate(VIndirect,9*3*12);
  allocate(PlanReadback,81*4,true);allocate(FloodProgress,8,true);
  allocate(VLayoutQueries,4*477*48);allocate(VLayoutHeights,4*477*5*4);allocate(VLayoutResults,4*477*16);allocate(VOutput,villageWords*4);allocate(VStatus,4);allocate(SavedGraph,N*12ull);allocate(SavedRiver,N*8ull);allocate(SavedFlood,32);allocate(SavedHeight,N*4ull);
  makePass(0,dir,"worldgen_region_height.comp",0,4,40);makePass(1,dir,"worldgen_river_height.comp",0,2,0);makePass(2,dir,"worldgen_river_smooth_fp32.comp",1,3,4);makePass(3,dir,"worldgen_river_graph.comp",0,7,16);makePass(4,dir,"worldgen_river_resolve.comp",1,5,4);makePass(5,dir,"worldgen_river_profile.comp",1,6,0);makePass(6,dir,"worldgen_region_height.comp",0,4,40);makePass(7,dir,"worldgen_cave_stamps.comp",0,7,24);
  makePass(8,dir,"worldgen_cave_prepare.comp",0,4,8);makePass(9,dir,"worldgen_cave_carve_generated.comp",0,7,16);makePass(10,dir,"worldgen_cave_resolve.comp",4,3,16);
  makePass(11,dir,"worldgen_climate.comp",0,4,8);makePass(12,dir,"worldgen_terrain.comp",0,2,8);makePass(13,dir,"worldgen_layers.comp",0,2,20);
  makePass(14,dir,"worldgen_sky_columns.comp",0,4,24);makePass(15,dir,"worldgen_sky_apply.comp",0,3,16);makePass(16,dir,"worldgen_flora_columns.comp",0,7,28);
  makePass(17,dir,"worldgen_village_cells.comp",0,1,16);makePass(18,dir,"worldgen_village_sites.comp",0,5,8);makePass(19,dir,"worldgen_village_probe_plan.comp",0,7,20);makePass(20,dir,"worldgen_village_probe_resolve.comp",0,8,16);makePass(21,dir,"worldgen_village_layout.comp",0,4,8);makePass(22,dir,"worldgen_village_layout_atlas.comp",0,4,8);makePass(23,dir,"worldgen_village_compose_local.comp",0,4,8);
  makePass(24,dir,"worldgen_ocean_columns.comp",0,4,28);bind(24,0,{CP,CG,CL,OceanRecords});
  makePass(25,dir,"worldgen_sky_decor.comp",0,4,24);bind(25,0,{CP,CG,CL,SkyDecorRecords});
  makePass(26,dir,"worldgen_decor_cave_stamps.comp",0,7,24);bind(26,0,{NP,NG,NN,NS,Atlas,DecorStamps,DecorState});
  makePass(27,dir,"worldgen_decor_cave_prepare.comp",0,4,8);bind(27,0,{Atlas,DecorHeights,DecorState,DecorDispatch});
  makePass(28,dir,"worldgen_decor_cave_carve.comp",0,7,16);bind(28,0,{C2P,C2G,C2L,DecorStamps,DecorHeights,DecorMasks,DecorState});
  makePass(29,dir,"worldgen_decor_cave_resolve.comp",4,3,16);bind(29,4,{DecorHeights,DecorMasks,DecorKinds});
  makePass(30,dir,"worldgen_decor_columns.comp",0,5,36);bind(30,0,{CP,CG,CL,DecorColumns,DecorKinds});
  makePass(31,dir,"worldgen_decor_rivers.comp",0,7,16);bind(31,0,{Height,Graph,River,DecorColumns,DecorRivers,VStatus,FloodState});
  makePass(32,dir,"worldgen_decor_trees.comp",0,6,12);bind(32,0,{DecorColumns,DecorKinds,DecorRivers,GroundRecords,VSites,VStatus});
  makePass(33,dir,"worldgen_decor_glowwood.comp",0,5,12);bind(33,0,{DecorColumns,DecorKinds,DecorRivers,GlowRecords,VStatus});
  makePass(34,dir,"worldgen_decor_scene.comp",0,6,8);bind(34,0,{SkyDecorRecords,GlowRecords,GroundRecords,OceanRecords,FloraRecords,SceneRecords});
  bind(0,0,{CP,CG,CL,Coarse});bind(1,0,{Coarse,Height});bind(2,1,{Height,Horizontal,Smooth});bind(3,0,{Height,Smooth,Cells,Scratch,Basins,FloodState,Graph});
  // Unused descriptor slots between sparse shader bindings receive valid buffers.
  bind(4,1,{Height,Horizontal,Smooth,Graph,River});bind(5,1,{Height,Horizontal,Smooth,Graph,River,Profiles});bind(6,0,{CP,CG,CL,Atlas});bind(7,0,{NP,NG,NN,NS,Atlas,Stamps,CaveState});
  bind(8,0,{Atlas,CaveHeights,CaveState,Dispatch});bind(9,0,{C2P,C2G,C2L,Stamps,CaveHeights,Masks,CaveState});bind(10,4,{CaveHeights,Masks,Kinds});
  bind(11,0,{CP,CG,CL,Raw});bind(12,0,{Raw,Terrain});bind(13,0,{Terrain,Layers});bind(14,0,{CP,CG,CL,SkyRanges});bind(16,0,{CP,CG,CL,Layers,Profiles,Kinds,FloraRecords});
  bind(17,0,{VCells});bind(18,0,{VCells,VCandidates,VQueries,VResponses,VSites});bind(19,0,{VCandidates,VQueries,VResponses,VIndirect,Atlas,VStatus,DecorColumns});bind(20,0,{VQueries,VCandidates,Atlas,Graph,River,VResponses,VStatus,FloodState});bind(21,0,{VSites,VLayoutQueries,VLayoutHeights,VLayoutResults});bind(22,0,{VLayoutQueries,Atlas,VLayoutHeights,VStatus});bind(23,0,{VLayoutResults,VSites,VOutput,VStatus});
 }catch(...){shutdown();throw;}
}
void VulkanRegionalWorldgen::flushSegment(VkCommandBuffer& cmd){
 if(!boundary_)return;
 if(policies_ && policy_.flood>=0){
  VkBufferCopy c{24,0,8};vkCmdCopyBuffer(cmd,buffers_[FloodState].buffer(),buffers_[FloodProgress].buffer(),1,&c);
  hostRead(cmd);dependency(cmd);
 }
 cmd=boundary_(cmd);dispatches_=0;if(!cmd)throw std::runtime_error("Regional submission boundary failed");
}
void VulkanRegionalWorldgen::split(VkCommandBuffer& cmd){
 if(boundary_&&++dispatches_>=(policies_ && policy_.flood>=0?2u:4u))flushSegment(cmd);
}
void VulkanRegionalWorldgen::run(VkCommandBuffer& cmd,size_t i,uint32_t groups,const void* push,uint32_t bytes,uint32_t groupsY){
 // DispatchBase preserves global invocation indices and FP32 sampling.
 const bool tileable=groupsY==1 && (i==0||i==1||i==2||i==3||i==4||i==5||i==6||i==10||i==29);
 const uint32_t tile=(boundary_ && policies_ && tileable)?((i==0||i==6)?256u:1024u):groups;
 for(uint32_t first=0;first<groups;first+=tile){
  auto& p=passes_[i];vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,p.pipeline);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,p.layout,0,1,&p.set,0,nullptr);
  if(bytes)vkCmdPushConstants(cmd,p.layout,VK_SHADER_STAGE_COMPUTE_BIT,0,bytes,push);
  const auto count=std::min(tile,groups-first);
  if(first)vkCmdDispatchBase(cmd,first,0,0,count,groupsY,1);else vkCmdDispatch(cmd,count,groupsY,1);
  dependency(cmd);
  if(tile<groups || (policies_ && (i==7||i==26||i==30||i==32||i==33)))flushSegment(cmd);else split(cmd);
 }
}
void VulkanRegionalWorldgen::runIndirect(VkCommandBuffer& cmd,size_t i,uint32_t index,const void* push,uint32_t bytes){
 auto& p=passes_[i];vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,p.pipeline);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,p.layout,0,1,&p.set,0,nullptr);
 if(bytes)vkCmdPushConstants(cmd,p.layout,VK_SHADER_STAGE_COMPUTE_BIT,0,bytes,push);
 vkCmdDispatchIndirect(cmd,buffers_[VIndirect].buffer(),uint64_t(index)*12);dependency(cmd);split(cmd);
}
void VulkanRegionalWorldgen::recordVillages(VkCommandBuffer& cmd,int rx,int rz,int cx,int cz,uint32_t seed,int sea,int low,int high){
 // Preserve the current column's cached hydrology while neighbouring watershed
 // regions answer GPU-generated site probes. No graph samples cross the host.
 auto preserve=[&](){dependency(cmd);
  for(auto pair:{std::pair{Graph,SavedGraph},std::pair{River,SavedRiver},std::pair{FloodState,SavedFlood},std::pair{Height,SavedHeight}}){VkBufferCopy copy{0,0,buffers_[pair.first].size()};vkCmdCopyBuffer(cmd,buffers_[pair.first].buffer(),buffers_[pair.second].buffer(),1,&copy);}
  dependency(cmd);};
 if(!policies_)preserve();
 vkCmdFillBuffer(cmd,buffers_[VStatus].buffer(),0,4,0);dependency(cmd);
 struct CellsPush{int32_t x,z,sea;uint32_t seed;} cells{cx,cz,sea,seed};run(cmd,17,1,&cells,16);
 uint32_t phase[]{4,0};run(cmd,18,1,phase,8);
 int32_t plan[]{cx,cz,rx,rz,sea};run(cmd,19,1,plan,20);
 if(policies_){
  VkBufferCopy c{0,0,81*4};vkCmdCopyBuffer(cmd,buffers_[VIndirect].buffer(),buffers_[PlanReadback].buffer(),1,&c);hostRead(cmd);dependency(cmd);
  policy_.plan=true;flushSegment(cmd);policy_.plan=false;
  policy_.neighborCopy=true;preserve();flushSegment(cmd);policy_.neighborCopy=false;
 }
 int32_t currentProbe[]{rx,rz,rx-320,rz-320};run(cmd,20,1,currentProbe,16);
 vkCmdFillBuffer(cmd,buffers_[DecorRivers].buffer(),0,VK_WHOLE_SIZE,0x80000000u);dependency(cmd);
 int32_t currentRivers[]{rx,rz,cx,cz};run(cmd,31,36,currentRivers,16);
 VkMemoryBarrier indirect{VK_STRUCTURE_TYPE_MEMORY_BARRIER};indirect.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;indirect.dstAccessMask=VK_ACCESS_INDIRECT_COMMAND_READ_BIT;
 vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,0,1,&indirect,0,nullptr,0,nullptr);
 for(int z=-1;z<=1;++z)for(int x=-1;x<=1;++x){
  if(x==0&&z==0)continue;
  const uint32_t index=uint32_t((z+1)*3+x+1)*3;int32_t px=rx+x*256,pz=rz+z*256;
  if(policies_){flushSegment(cmd);policy_.region=int(index/3);}
  // The fenced GPU plan gates all production segments for this region.
  auto planned=[&](size_t pass,uint32_t type,const void* push,uint32_t bytes){
   if(reusableFlood_ && policies_)run(cmd,pass,type==0?(193*193+63)/64:type==1?N/64:1,push,bytes);
   else runIndirect(cmd,pass,index+type,push,bytes);
  };
  int32_t coarse[]{px-256,pz-256,4,193,low,high,0,0,0,0};planned(0,0,coarse,sizeof(coarse));planned(1,1,nullptr,0);
  for(uint32_t axis=0;axis<2;++axis)planned(2,1,&axis,4);
  struct Flood{int32_t width,sea;uint32_t budget,reset;} flood{768,sea,Budget,1};planned(3,1,&flood,16);flood.reset=7;planned(3,1,&flood,16);flood.reset=0;
  if(policies_){flushSegment(cmd);policy_.flood=int(index/3);}
  constexpr uint32_t iterations=RegionalFloodSchedule::maxDispatches;
  if(reusableFlood_ && policies_){policy_.repeats=iterations;planned(3,2,&flood,16);flushSegment(cmd);policy_.repeats=1;}
  else for(uint32_t n=0;n<iterations;++n)planned(3,2,&flood,16);
  if(policies_){if(dispatches_)flushSegment(cmd);policy_.flood=-1;}
  for(uint32_t mode=2;mode<=5;++mode){flood.reset=mode;planned(3,mode==5?2:1,&flood,16);}
  planned(4,1,&sea,4);
  int32_t probe[]{px,pz,rx-320,rz-320};run(cmd,20,1,probe,16);
  int32_t haloRivers[]{px,pz,cx,cz};run(cmd,31,36,haloRivers,16);
  if(policies_){flushSegment(cmd);policy_.region=-1;}
 }
 phase[1]=1;run(cmd,18,1,phase,8);
 phase[1]=0;run(cmd,21,8,phase,8,4);
 int32_t atlas[]{rx-320,rz-320};run(cmd,22,(4*477*5+63)/64,atlas,8);
 phase[1]=1;run(cmd,21,8,phase,8,4);
 int32_t origin[]{cx,cz};run(cmd,23,1,origin,8);
 if(policies_){flushSegment(cmd);policy_.neighborCopy=true;}
 dependency(cmd);
 for(auto pair:{std::pair{Graph,SavedGraph},std::pair{River,SavedRiver},std::pair{FloodState,SavedFlood},std::pair{Height,SavedHeight}}){VkBufferCopy copy{0,0,buffers_[pair.first].size()};vkCmdCopyBuffer(cmd,buffers_[pair.second].buffer(),buffers_[pair.first].buffer(),1,&copy);}
 dependency(cmd);
 if(policies_){flushSegment(cmd);policy_.neighborCopy=false;}
}
void VulkanRegionalWorldgen::invalidateRegionCache() noexcept {
 cached_=false;pendingSave_=-1;
 for(auto& slot:archives_)slot.valid=false;
}
int VulkanRegionalWorldgen::findRegionArchive(const RegionKey& key,uint32_t seed) const noexcept {
 for(size_t i=0;i<archives_.size();++i)if(archives_[i].valid&&archives_[i].key==key&&archives_[i].seed==seed)return int(i);
 return -1;
}
void VulkanRegionalWorldgen::archiveCopy(VkCommandBuffer& cmd,RegionArchive& slot,bool save){
 dependency(cmd);
 VkDeviceSize offset=0;
 for(auto b:archiveBuffers_){
  auto& active=buffers_[b];
  VkBufferCopy copy{save?0:offset,save?offset:0,active.size()};
  vkCmdCopyBuffer(cmd,save?active.buffer():slot.data.buffer(),save?slot.data.buffer():active.buffer(),1,&copy);
  offset+=active.size();
 }
 dependency(cmd);
 if(policies_)flushSegment(cmd);
}
void VulkanRegionalWorldgen::preserveActiveRegion(VkCommandBuffer& cmd,int exclude){
 if(!cached_)return;
 int existing=findRegionArchive(cachedKey_,cachedSeed_);
 if(existing>=0){archives_[existing].touch=++cacheClock_;return;}
 int target=-1;
 for(size_t i=0;i<archives_.size();++i){
  if(int(i)==exclude)continue;
  if(target<0||!archives_[i].valid||(archives_[target].valid&&archives_[i].touch<archives_[target].touch))target=int(i);
 }
 if(target<0)return;
 auto& slot=archives_[target];
 if(!slot.data){
  VkDeviceSize bytes=0;for(auto b:archiveBuffers_)bytes+=buffers_[b].size();
  try{slot.data.create(physical_,device_,bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);}
  catch(const VulkanBufferError& e){if(e.result==VK_ERROR_OUT_OF_DEVICE_MEMORY||e.result==VK_ERROR_OUT_OF_HOST_MEMORY){++cacheStats_.allocationMisses;return;}throw;}
 }
 if(slot.valid)++cacheStats_.evictions;
 // Invalidate before recording the overwrite. On a failed/canceled recording
 // the previous archive must never be mistaken for valid data.
 slot.valid=false;slot.key=cachedKey_;slot.seed=cachedSeed_;
 pendingSave_=target;
 archiveCopy(cmd,slot,true);
}
void VulkanRegionalWorldgen::recordHeightAtlas(VkCommandBuffer& cmd,int rx,int rz,int low,int high,uint32_t seed){
 constexpr int W=896;
 // The height function uses absolute coordinates and immutable seed tables.
 int best=-1,bestArea=0,bx=0,bz=0,ex=0,ez=0;
 for(size_t i=0;i<archives_.size();++i){
  const auto& slot=archives_[i];
  if((!slot.valid&&int(i)!=pendingSave_)||slot.seed!=seed||slot.key[3]!=low||slot.key[4]!=high)continue;
  const int dx=slot.key[0]-rx,dz=slot.key[1]-rz;
  const int x0=std::max(0,dx),z0=std::max(0,dz),x1=std::min(W,W+dx),z1=std::min(W,W+dz);
  if(x1<=x0||z1<=z0)continue;
  const int area=(x1-x0)*(z1-z0);
  if(area>bestArea){best=int(i);bestArea=area;bx=x0;bz=z0;ex=x1;ez=z1;}
 }
 auto rect=[&](int x,int z,int w,int h){
  if(w<=0||h<=0)return;
  int32_t push[]{rx-320,rz-320,1,W,low,high,x,z,w,h};
  run(cmd,6,uint32_t((w*h+63)/64),push,sizeof(push));
 };
 if(best<0){rect(0,0,W,W);return;}
 auto& slot=archives_[best];
 VkDeviceSize atlasOffset=0;for(auto b:archiveBuffers_){if(b==Atlas)break;atlasOffset+=buffers_[b].size();}
 const int dx=slot.key[0]-rx,dz=slot.key[1]-rz;
 std::vector<VkBufferCopy> rows;rows.reserve(ez-bz);
 for(int z=bz;z<ez;++z)rows.push_back({atlasOffset+VkDeviceSize((z-dz)*W+bx-dx)*4,VkDeviceSize(z*W+bx)*4,VkDeviceSize(ex-bx)*4});
 dependency(cmd);vkCmdCopyBuffer(cmd,slot.data.buffer(),buffers_[Atlas].buffer(),uint32_t(rows.size()),rows.data());dependency(cmd);
 if(policies_)flushSegment(cmd);
 cacheStats_.atlasReusedSamples+=bestArea;
 // Four disjoint strips cover the complement, no stale pixels.
 rect(0,0,W,bz);rect(0,ez,W,W-ez);rect(0,bz,bx,ez-bz);rect(ex,bz,W-ex,ez-bz);
}
bool VulkanRegionalWorldgen::record(VkCommandBuffer& cmd,int rx,int rz,int cx,int cz,uint32_t seed,int sea,int low,int high,uint32_t worldSeed){
 if(!device_||!cmd||busy_||rx%256||rz%256||cx%32||cz%32||int64_t(rx)<-10000000||int64_t(rx)>10000000||int64_t(rz)<-10000000||int64_t(rz)>10000000||int64_t(cx)<rx||int64_t(cx)>int64_t(rx)+224||int64_t(cz)<rz||int64_t(cz)>int64_t(rz)+224||low<-32768||high>32767||low>=high||sea<low||sea>high)return false;
 dispatches_=0;policy_={};pendingSave_=-1;vkCmdFillBuffer(cmd,buffers_[Readback].buffer(),52,8,0);dependency(cmd);
 pendingKey_={rx,rz,sea,low,high};
 if(!dimension_.ground){
  cached_=false;
  for(auto b:{Readback,Layers,FloraRecords,OceanRecords,GlowRecords,VOutput,SkyDecorRecords})vkCmdFillBuffer(cmd,buffers_[b].buffer(),0,VK_WHOLE_SIZE,0);
  vkCmdFillBuffer(cmd,buffers_[GroundRecords].buffer(),0,VK_WHOLE_SIZE,0xffffffffu);
  vkCmdFillBuffer(cmd,buffers_[Readback].buffer(),28,4,1);dependency(cmd);
  pendingCommand_=cmd;chunkX_=cx;chunkZ_=cz;worldSeed_=worldSeed;busy_=true;ready_=false;return true;
 }

 const bool activeHit=cached_&&cachedKey_==pendingKey_&&cachedSeed_==worldSeed;
 const int archiveHit=activeHit?-1:findRegionArchive(pendingKey_,worldSeed);
 if(!activeHit)preserveActiveRegion(cmd,archiveHit);
 // The active buffers may be modified by neighbor probes even on a hit.
 // Publish their identity again only after the final certificate succeeds.
 cached_=false;
 if(activeHit)++cacheStats_.activeHits;
 else if(archiveHit>=0){
  auto& slot=archives_[archiveHit];archiveCopy(cmd,slot,false);
  slot.touch=++cacheClock_;++cacheStats_.restores;
 }else{
 ++cacheStats_.builds;
 int32_t coarse[]{rx-256,rz-256,4,193,low,high,0,0,0,0};run(cmd,0,(193*193+63)/64,coarse,sizeof(coarse));run(cmd,1,N/64,nullptr,0);
 for(uint32_t axis=0;axis<2;++axis)run(cmd,2,N/64,&axis,4);
 struct Flood {int32_t width,sea;uint32_t budget,reset;} flood{768,sea,Budget,1};run(cmd,3,N/64,&flood,sizeof(flood));flood.reset=7;run(cmd,3,N/64,&flood,sizeof(flood));flood.reset=0;
 if(policies_){flushSegment(cmd);policy_.flood=4;}
 constexpr uint32_t iterations=RegionalFloodSchedule::maxDispatches;
 if(reusableFlood_ && policies_){policy_.repeats=iterations;run(cmd,3,1,&flood,sizeof(flood));flushSegment(cmd);policy_.repeats=1;}
 else for(uint32_t i=0;i<iterations;++i)run(cmd,3,1,&flood,sizeof(flood));
 if(policies_){if(dispatches_)flushSegment(cmd);policy_.flood=-1;}
 for(uint32_t mode=2;mode<=5;++mode){flood.reset=mode;run(cmd,3,mode==5?1:N/64,&flood,sizeof(flood));}
 run(cmd,4,N/64,&sea,4);run(cmd,5,1024,nullptr,0);
 recordHeightAtlas(cmd,rx,rz,low,high,worldSeed);
 }
 vkCmdFillBuffer(cmd,buffers_[CaveState].buffer(),0,8,0);dependency(cmd);
 struct Cave {int32_t rx,rz,cx,cz;uint32_t seed,capacity;} cave{rx,rz,cx,cz,seed,Capacity};run(cmd,7,8,&cave,sizeof(cave));
 int32_t origin[]{cx,cz};run(cmd,11,18,origin,8);int32_t limits[]{low,high};run(cmd,12,16,limits,8);
 struct LayerPush{int32_t x,z;uint32_t seed,single,biome;} layer{cx,cz,worldSeed,uint32_t(dimension_.single_biome),biome_};run(cmd,13,16,&layer,20);
 int32_t offset[]{cx-(rx-320),cz-(rz-320)};run(cmd,8,19,offset,8);
 vkCmdFillBuffer(cmd,buffers_[Masks].buffer(),0,VK_WHOLE_SIZE,0);dependency(cmd);
 VkMemoryBarrier indirect{VK_STRUCTURE_TYPE_MEMORY_BARRIER};indirect.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;indirect.dstAccessMask=VK_ACCESS_INDIRECT_COMMAND_READ_BIT;
 vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,0,1,&indirect,0,nullptr,0,nullptr);
 struct Carve{int32_t x,z,sea;uint32_t count;} carve{cx,cz,sea,0};auto& pass=passes_[9];
 vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pass.pipeline);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pass.layout,0,1,&pass.set,0,nullptr);vkCmdPushConstants(cmd,pass.layout,VK_SHADER_STAGE_COMPUTE_BIT,0,16,&carve);vkCmdDispatchIndirect(cmd,buffers_[Dispatch].buffer(),0);dependency(cmd);if(policies_)flushSegment(cmd);
 run(cmd,10,562,&carve,16);
 // The decoration halo covers the original 48x48 anchor traversal. Its
 // source-cell reach is still strictly inside the immutable 896x896 atlas.
 vkCmdFillBuffer(cmd,buffers_[DecorState].buffer(),0,8,0);dependency(cmd);
 Cave decorCave{rx,rz,cx-8,cz-8,seed,Capacity};run(cmd,26,8,&decorCave,sizeof(decorCave));
 int32_t decorOffset[]{cx-8-(rx-320),cz-8-(rz-320)};run(cmd,27,40,decorOffset,8);
 vkCmdFillBuffer(cmd,buffers_[DecorMasks].buffer(),0,VK_WHOLE_SIZE,0);dependency(cmd);
 Carve decorCarve{cx-8,cz-8,sea,0};auto& decorPass=passes_[28];
 vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,decorPass.pipeline);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,decorPass.layout,0,1,&decorPass.set,0,nullptr);vkCmdPushConstants(cmd,decorPass.layout,VK_SHADER_STAGE_COMPUTE_BIT,0,16,&decorCarve);vkCmdDispatchIndirect(cmd,buffers_[DecorDispatch].buffer(),0);dependency(cmd);if(policies_)flushSegment(cmd);
 run(cmd,29,1265,&decorCarve,16);
 if(!dimension_.caves){vkCmdFillBuffer(cmd,buffers_[Kinds].buffer(),0,VK_WHOLE_SIZE,0);vkCmdFillBuffer(cmd,buffers_[DecorKinds].buffer(),0,VK_WHOLE_SIZE,0);dependency(cmd);}
 struct FloraPush{int32_t x,z,ox,oz,low,high;uint32_t seed;} flora{cx,cz,cx-rx,cz-rz,low,high,worldSeed};run(cmd,16,16,&flora,28);
 struct OceanPush{int32_t x,z,low,high;uint32_t seed,single,biome;} ocean{cx,cz,low,high,worldSeed,uint32_t(dimension_.single_biome),biome_};run(cmd,24,21,&ocean,28);
 struct DecorPush{int32_t x,z,low,high;uint32_t seed;int32_t first,last;uint32_t single,biome;} decoration{cx,cz,low,high,worldSeed,decorMinY_,decorMaxY_,uint32_t(dimension_.single_biome),biome_};run(cmd,30,36,&decoration,36);
 recordVillages(cmd,rx,rz,cx,cz,worldSeed,sea,low,high);
 struct TreePush{int32_t x,z;uint32_t seed;} treePush{cx,cz,worldSeed};run(cmd,32,36,&treePush,12);run(cmd,33,36,&treePush,12);

 VkBufferCopy decorStatus{0,44,8};vkCmdCopyBuffer(cmd,buffers_[DecorState].buffer(),buffers_[Readback].buffer(),1,&decorStatus);
 VkBufferCopy villageStatus{0,40,4};vkCmdCopyBuffer(cmd,buffers_[VStatus].buffer(),buffers_[Readback].buffer(),1,&villageStatus);
 VkBufferCopy a{0,0,32},b{0,32,8};vkCmdCopyBuffer(cmd,buffers_[FloodState].buffer(),buffers_[Readback].buffer(),1,&a);vkCmdCopyBuffer(cmd,buffers_[CaveState].buffer(),buffers_[Readback].buffer(),1,&b);
 VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};host.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;host.dstAccessMask=VK_ACCESS_HOST_READ_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,nullptr,0,nullptr);
 pendingCommand_=cmd;chunkX_=cx;chunkZ_=cz;worldSeed_=worldSeed;busy_=true;ready_=false;return true;
}
bool VulkanRegionalWorldgen::recordBase(VkCommandBuffer& cmd,VulkanColumnMaterialRuntime& material,
    std::span<const int32_t> levels,const std::array<uint32_t,10>& ids,uint32_t water,uint32_t floor,
    uint64_t oreNodes,const VulkanColumnMaterialRuntime::Sources& oreTables){
 if(!busy_||cmd!=pendingCommand_||material.busy())return false;
 using R=VulkanColumnMaterialRuntime;using Res=R::Resource;
 R::Sources sources{};
 for(auto r:{Res::OrePermutation,Res::OreGradients,Res::OreLattice,Res::OreOctants})sources[size_t(r)]=oreTables[size_t(r)];
 sources[size_t(Res::Layers)]={layers(),0,1024*16,1024*16};
 sources[size_t(Res::RiverProfiles)]={riverProfiles(),0,256*256*24,256*256*24};
 sources[size_t(Res::CaveKinds)]={caveKinds(),0,35968*4,35968*4};
 std::array<Gpu_Cave_Dispatch::BatchColumn,1> column{{{chunkX_,chunkZ_,pendingKey_[2],0,0}}};
 R::Request r{};r.x=chunkX_/32;r.z=chunkZ_/32;r.sea=pendingKey_[2];r.minY=pendingKey_[3];r.maxY=pendingKey_[4];r.water=water;r.floor=floor;r.sky=false;r.levels=levels;r.oreIds=ids;r.oreNodes=oreNodes;r.river=R::Plan::Input::Region{pendingKey_[0]/256,pendingKey_[1]/256};r.cave=dimension_.ground?std::span<const Gpu_Cave_Dispatch::BatchColumn>(column):std::span<const Gpu_Cave_Dispatch::BatchColumn>{};if(!dimension_.ground)r.river.reset();r.algorithm=4;r.seed=worldSeed_;
 if(!dimension_.ground){sources[size_t(Res::RiverProfiles)]={};sources[size_t(Res::CaveKinds)]={};}
 if(!material.record(cmd,r,sources))return false;
 if(!dimension_.ground){
  const auto output=material.result();vkCmdFillBuffer(cmd,output.buffer,output.offset,output.bytes,0);
  for(size_t i=0;i<levels.size();++i)if(levels[i]==pendingKey_[3]/32){uint32_t packed=floor|(floor<<16u);vkCmdFillBuffer(cmd,output.buffer,output.offset+i*65536,2048,packed);}
  dependency(cmd);
 }
 vkCmdFillBuffer(cmd,buffers_[SkyDecorRecords].buffer(),0,VK_WHOLE_SIZE,0);dependency(cmd);
 if(dimension_.sky_islands&&std::any_of(levels.begin(),levels.end(),[](int y){return y>=6;})){
  buffers_[SkyLevels].write(0,levels.data(),levels.size()*4);
  struct SkyPush{int32_t x,z,low,high;uint32_t seed,ground;} sky{chunkX_,chunkZ_,pendingKey_[3],pendingKey_[4],worldSeed_,uint32_t(dimension_.ground)};
  run(cmd,14,16,&sky,24);
  run(cmd,25,36,&sky,24);
  const auto output=material.result();
  const std::array<VkDescriptorBufferInfo,3> info{{{buffers_[SkyRanges].buffer(),0,buffers_[SkyRanges].size()},{output.buffer,output.offset,output.bytes},{buffers_[SkyLevels].buffer(),0,buffers_[SkyLevels].size()}}};
  std::array<VkWriteDescriptorSet,3> writes{};for(uint32_t i=0;i<3;++i){auto& w=writes[i];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;w.dstSet=passes_[15].set;w.dstBinding=i;w.descriptorCount=1;w.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w.pBufferInfo=&info[i];}
  vkUpdateDescriptorSets(device_,3,writes.data(),0,nullptr);
  struct Apply{uint32_t count,grass,cloud;int32_t high;} apply{uint32_t(levels.size()),1u,48u,pendingKey_[4]};
  run(cmd,15,uint32_t(levels.size())*256,&apply,16);
 }
 int32_t sceneWindow[]{decorMinY_,decorMaxY_};run(cmd,34,1,sceneWindow,8);
 VkBufferCopy sceneStatus{0,52,8};vkCmdCopyBuffer(cmd,buffers_[SceneRecords].buffer(),buffers_[Readback].buffer(),1,&sceneStatus);
 VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};host.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;host.dstAccessMask=VK_ACCESS_HOST_READ_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,nullptr,0,nullptr);
 return true;
}
bool VulkanRegionalWorldgen::complete(){if(!busy_)return false;std::array<uint32_t,15> state{};buffers_[Readback].read(0,state.data(),60);ready_=(!dimension_.ground || state[0]==7) && state[6]==0 && state[7]==1 && state[8]<=Capacity && state[9]==0 && state[10]==0 && state[11]<=Capacity && state[12]==0 && state[13]<=2304 && state[14]==0;stampCount_=ready_?state[8]:0;cached_=ready_&&dimension_.ground;if(cached_){cachedKey_=pendingKey_;cachedSeed_=worldSeed_;}
 if(ready_&&pendingSave_>=0){auto& slot=archives_[pendingSave_];slot.valid=true;slot.touch=++cacheClock_;++cacheStats_.saves;}
 pendingSave_=-1;return ready_;}
void VulkanRegionalWorldgen::shutdown()noexcept{
 if(device_){for(auto& p:passes_){if(p.pipeline)vkDestroyPipeline(device_,p.pipeline,nullptr);if(p.layout)vkDestroyPipelineLayout(device_,p.layout,nullptr);}if(pool_)vkDestroyDescriptorPool(device_,pool_,nullptr);for(auto& p:passes_){if(p.setLayout)vkDestroyDescriptorSetLayout(device_,p.setLayout,nullptr);p={};}}
 for(auto& b:buffers_)b.destroy();for(auto& slot:archives_)slot.data.destroy();invalidateRegionCache();cacheClock_=0;cacheStats_={};pool_=VK_NULL_HANDLE;device_=VK_NULL_HANDLE;physical_=VK_NULL_HANDLE;cached_=false;retire();
}
}
