#include "rendering/vulkan/worldgen/villages/VulkanVillageSamplerRuntime.h"
#include "rendering/vulkan/worldgen/villages/VulkanVillageTileSynchronization.h"
#include "world/generation/Gpu_Village_Sites.h"
#include "world/generation/Gpu_Village_Layout.h"
#include "world/generation/Gpu_Village_Compact.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace OptiCraft::Vulkan {
namespace {
void check(VkResult r,const char* action){
    if(r!=VK_SUCCESS)throw std::runtime_error(std::string(action)+": "+std::to_string(r));
}
std::vector<uint32_t> load(const std::filesystem::path& path){
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    const auto n=f.tellg();
    if(!f||n<20||n%4)throw std::runtime_error("Invalid village sampler SPIR-V: "+path.string());
    std::vector<uint32_t> words(size_t(n)/4);f.seekg(0);
    if(!f.read(reinterpret_cast<char*>(words.data()),std::streamsize(n))||words[0]!=0x07230203u)
        throw std::runtime_error("Invalid village sampler SPIR-V: "+path.string());
    return words;
}
}
void VulkanVillageSamplerRuntime::initialize(VkPhysicalDevice physical,VkDevice device,
                                             const std::filesystem::path& shaders){
    if(device_||!physical||!device)throw std::invalid_argument("Village sampler lifetime");
    VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(physical,&props);
    const auto& lim=props.limits;
    constexpr VkDeviceSize maxQueryBytes=VkDeviceSize(Gpu_Village_Layout::max_sites)*Gpu_Village_Layout::slots*sizeof(Gpu_Village_Layout::Query);
    constexpr VkDeviceSize maxHeightBytes=VkDeviceSize(Gpu_Village_Layout::max_sites)*Gpu_Village_Layout::slots*sizeof(Gpu_Village_Layout::Heights);
    if(lim.maxStorageBufferRange<std::max(maxQueryBytes,maxHeightBytes) ||
       lim.maxComputeWorkGroupCount[0]<Gpu_Village_Layout::groups_x ||
       lim.maxComputeWorkGroupCount[1]<Gpu_Village_Layout::max_sites ||
       lim.maxComputeWorkGroupSize[0]<64 || lim.maxComputeWorkGroupInvocations<64 ||
       lim.maxPerStageDescriptorStorageBuffers<6 || lim.maxDescriptorSetStorageBuffers<6 ||
       lim.maxPushConstantsSize<sizeof(Gpu_Village_Terrain_Bridge::SamplePush))
        throw std::runtime_error("Vulkan village sampler device limits");
    alignment_=std::max<VkDeviceSize>(1,lim.minStorageBufferOffsetAlignment);
    storageRange_=lim.maxStorageBufferRange;
    device_=device;
    try{
        const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,11};
        VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pi.poolSizeCount=1;pi.pPoolSizes=&size;pi.maxSets=2;
        check(vkCreateDescriptorPool(device,&pi,nullptr,&pool_),"Village sampler pool");
        const std::array<const char*,2> files{"worldgen_village_sites_sample.comp.spv",
                                               "worldgen_village_layout_sample.comp.spv"};
        for(uint32_t pass=0;pass<2;++pass){
            const uint32_t n=pass==0?6:5;
            std::array<VkDescriptorSetLayoutBinding,6> bindings{};
            for(uint32_t i=0;i<n;++i)bindings[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
            VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
            dl.bindingCount=n;dl.pBindings=bindings.data();
            check(vkCreateDescriptorSetLayout(device,&dl,nullptr,&layout_[pass]),"Village sampler set layout");
            VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            alloc.descriptorPool=pool_;alloc.descriptorSetCount=1;alloc.pSetLayouts=&layout_[pass];
            check(vkAllocateDescriptorSets(device,&alloc,&sets_[pass]),"Village sampler set");
            VkPushConstantRange pc{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(Gpu_Village_Terrain_Bridge::SamplePush)};
            VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
            pli.setLayoutCount=1;pli.pSetLayouts=&layout_[pass];pli.pushConstantRangeCount=1;pli.pPushConstantRanges=&pc;
            check(vkCreatePipelineLayout(device,&pli,nullptr,&pipelineLayout_[pass]),"Village sampler pipeline layout");
            const auto spirv=load(shaders/files[pass]);
            VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            smi.codeSize=spirv.size()*4;smi.pCode=spirv.data();
            VkShaderModule module=VK_NULL_HANDLE;
            check(vkCreateShaderModule(device,&smi,nullptr,&module),"Village sampler shader module");
            VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
            ci.layout=pipelineLayout_[pass];ci.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
            ci.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;ci.stage.module=module;ci.stage.pName="main";
            const VkResult result=vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&ci,nullptr,&pipeline_[pass]);
            vkDestroyShaderModule(device,module,nullptr);
            check(result,"Village sampler pipeline");
        }
    }catch(...){shutdown();throw;}
}
void VulkanVillageSamplerRuntime::beginLease(const VulkanVillageTileRuntime::ReaderView& view)noexcept{
    if(!ready()||activeEpoch_||!view.epoch || !view.metadata || !view.atlas)return;
    activeEpoch_=view.epoch;heldView_=view;sitesRecorded_=false;layoutRecorded_=false;status_={};
}
void VulkanVillageSamplerRuntime::endLease(uint64_t epoch)noexcept{
    if(epoch!=activeEpoch_)return;
    activeEpoch_=0;heldView_={};sitesRecorded_=false;layoutRecorded_=false;status_={};
}
bool VulkanVillageSamplerRuntime::valid(Buffer b,VkDeviceSize need)const noexcept{
    return b.handle!=VK_NULL_HANDLE && b.offset%alignment_==0 && b.bytes>=need &&
           need<=storageRange_ && b.offset<=UINT64_MAX-need;
}
bool VulkanVillageSamplerRuntime::validView(const VulkanVillageTileRuntime::ReaderView& view)const noexcept{
    return ready() && activeEpoch_ && view.epoch==activeEpoch_ &&
           view.metadata==heldView_.metadata && view.atlas==heldView_.atlas &&
           view.tile_count==heldView_.tile_count && view.atlas_capacity==heldView_.atlas_capacity &&
           view.metadata && view.atlas && view.atlas_capacity>0 &&
           view.atlas_capacity<=Gpu_Village_Terrain_Bridge::max_tiles &&
           view.tile_count<=view.atlas_capacity &&
           VkDeviceSize(view.atlas_capacity)*Gpu_Village_Terrain_Bridge::tile_pixels*
               sizeof(Gpu_Village_Terrain_Bridge::Sample)<=storageRange_;
}
void VulkanVillageSamplerRuntime::bind(uint32_t pass,VkCommandBuffer cmd,
             std::span<const VkDescriptorBufferInfo> infos,
             const Gpu_Village_Terrain_Bridge::SamplePush& push,
             uint32_t gx,uint32_t gy,VkBuffer indirect,VkDeviceSize indirectOffset)noexcept{
    std::array<VkWriteDescriptorSet,6> writes{};
    for(uint32_t i=0;i<infos.size();++i){
        auto& w=writes[i];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet=sets_[pass];w.dstBinding=i;w.descriptorCount=1;
        w.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w.pBufferInfo=&infos[i];
    }
    vkUpdateDescriptorSets(device_,uint32_t(infos.size()),writes.data(),0,nullptr);
    VulkanVillageTileSynchronization::record(cmd,VulkanVillageTileSynchronization::Edge::QueryToSampling);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline_[pass]);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout_[pass],0,1,&sets_[pass],0,nullptr);
    vkCmdPushConstants(cmd,pipelineLayout_[pass],VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(push),&push);
    if(indirect){
        VulkanVillageTileSynchronization::record(cmd,VulkanVillageTileSynchronization::Edge::CompactToIndirect);
        vkCmdDispatchIndirect(cmd,indirect,indirectOffset);
    }else vkCmdDispatch(cmd,gx,gy,1);
    // Responses + status flags are now available to subsequent compute passes.
    VulkanVillageTileSynchronization::record(cmd,VulkanVillageTileSynchronization::Edge::SampleToResolve);
}
bool VulkanVillageSamplerRuntime::recordSites(VkCommandBuffer cmd,
        const VulkanVillageTileRuntime::ReaderView& view,uint32_t count,
        const SiteBuffers& b)noexcept{
    Gpu_Village_Terrain_Bridge::SamplePush push{};
    if(!cmd||!validView(view)||sitesRecorded_||layoutRecorded_||
       !Gpu_Village_Terrain_Bridge::sample(count,view.tile_count,view.atlas_capacity,push)||
       !valid(b.queries,VkDeviceSize(count)*9*sizeof(Gpu_Village_Sites::Query))||
       !valid(b.candidates,VkDeviceSize(count)*sizeof(Gpu_Village_Sites::Candidate))||
       !valid(b.responses,VkDeviceSize(count)*9*sizeof(Gpu_Village_Sites::Response))||
       !valid(b.status,4))return false;
    const VkDeviceSize metadataBytes=std::max<VkDeviceSize>(16,VkDeviceSize(view.tile_count)*sizeof(Gpu_Village_Terrain_Bridge::Tile));
    const VkDeviceSize atlasBytes=VkDeviceSize(view.atlas_capacity)*Gpu_Village_Terrain_Bridge::tile_pixels*sizeof(Gpu_Village_Terrain_Bridge::Sample);
    std::array<VkDescriptorBufferInfo,6> infos{{
        {b.queries.handle,b.queries.offset,VkDeviceSize(count)*9*sizeof(Gpu_Village_Sites::Query)},
        {b.candidates.handle,b.candidates.offset,VkDeviceSize(count)*sizeof(Gpu_Village_Sites::Candidate)},
        {view.metadata,0,metadataBytes},{view.atlas,0,atlasBytes},
        {b.responses.handle,b.responses.offset,VkDeviceSize(count)*9*sizeof(Gpu_Village_Sites::Response)},
        {b.status.handle,b.status.offset,4}
    }};
    vkCmdFillBuffer(cmd,b.status.handle,b.status.offset,4,0);
    VulkanVillageTileSynchronization::record(cmd,VulkanVillageTileSynchronization::Edge::StatusClearToCompute);
    bind(0,cmd,infos,push,(count*9+63)/64,1);
    sitesRecorded_=true;status_=b.status;return true;
}
bool VulkanVillageSamplerRuntime::recordLayout(VkCommandBuffer cmd,
        const VulkanVillageTileRuntime::ReaderView& view,uint32_t count,
        const LayoutBuffers& b)noexcept{
    return recordLayoutImpl(cmd,view,count,b,VK_NULL_HANDLE,0);
}
bool VulkanVillageSamplerRuntime::recordLayoutIndirect(VkCommandBuffer cmd,
        const VulkanVillageTileRuntime::ReaderView& view,const LayoutBuffers& b,
        VkBuffer indirect,VkDeviceSize offset,uint32_t capacity)noexcept{
    if(!indirect || offset%4!=0 || offset>UINT64_MAX-sizeof(Gpu_Village_Compact::Dispatch) ||
       !capacity || capacity>Gpu_Village_Layout::max_sites)return false;
    return recordLayoutImpl(cmd,view,capacity,b,indirect,offset);
}
bool VulkanVillageSamplerRuntime::recordLayoutImpl(VkCommandBuffer cmd,
        const VulkanVillageTileRuntime::ReaderView& view,uint32_t count,
        const LayoutBuffers& b,VkBuffer indirect,VkDeviceSize indirectOffset)noexcept{
    Gpu_Village_Terrain_Bridge::SamplePush push{};
    if(!cmd||!validView(view)||layoutRecorded_||
       !Gpu_Village_Terrain_Bridge::sample(count,view.tile_count,view.atlas_capacity,push)||
       !valid(b.queries,VkDeviceSize(count)*Gpu_Village_Layout::slots*sizeof(Gpu_Village_Layout::Query))||
       !valid(b.heights,VkDeviceSize(count)*Gpu_Village_Layout::slots*sizeof(Gpu_Village_Layout::Heights))||
       !valid(b.status,4))return false;
    if(sitesRecorded_ && (status_.handle!=b.status.handle || status_.offset!=b.status.offset))return false;
    const VkDeviceSize metadataBytes=std::max<VkDeviceSize>(16,VkDeviceSize(view.tile_count)*sizeof(Gpu_Village_Terrain_Bridge::Tile));
    const VkDeviceSize atlasBytes=VkDeviceSize(view.atlas_capacity)*Gpu_Village_Terrain_Bridge::tile_pixels*sizeof(Gpu_Village_Terrain_Bridge::Sample);
    std::array<VkDescriptorBufferInfo,5> infos{{
        {b.queries.handle,b.queries.offset,VkDeviceSize(count)*Gpu_Village_Layout::slots*sizeof(Gpu_Village_Layout::Query)},
        {view.metadata,0,metadataBytes},{view.atlas,0,atlasBytes},
        {b.heights.handle,b.heights.offset,VkDeviceSize(count)*Gpu_Village_Layout::slots*sizeof(Gpu_Village_Layout::Heights)},
        {b.status.handle,b.status.offset,4}
    }};
    if(!sitesRecorded_){
        vkCmdFillBuffer(cmd,b.status.handle,b.status.offset,4,0);
        VulkanVillageTileSynchronization::record(cmd,VulkanVillageTileSynchronization::Edge::StatusClearToCompute);
    }else{
        // Preserve site_missing flag alongside layout_missing from second pass.
        VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mb.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
        mb.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             0,1,&mb,0,nullptr,0,nullptr);
    }
    bind(1,cmd,infos,push,Gpu_Village_Layout::groups_x,count,indirect,indirectOffset);
    layoutRecorded_=true;status_=b.status;return true;
}
void VulkanVillageSamplerRuntime::shutdown()noexcept{
    if(!device_)return;
    for(uint32_t i=0;i<2;++i){
        if(pipeline_[i])vkDestroyPipeline(device_,pipeline_[i],nullptr);
        if(pipelineLayout_[i])vkDestroyPipelineLayout(device_,pipelineLayout_[i],nullptr);
        if(layout_[i])vkDestroyDescriptorSetLayout(device_,layout_[i],nullptr);
    }
    if(pool_)vkDestroyDescriptorPool(device_,pool_,nullptr);
    layout_={};pipeline_={};pipelineLayout_={};sets_={};pool_=VK_NULL_HANDLE;
    device_=VK_NULL_HANDLE;activeEpoch_=0;sitesRecorded_=false;layoutRecorded_=false;status_={};
}
}
