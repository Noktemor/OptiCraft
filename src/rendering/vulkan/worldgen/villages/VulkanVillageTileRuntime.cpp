#include "rendering/vulkan/worldgen/villages/VulkanVillageTileRuntime.h"
#include "rendering/vulkan/worldgen/villages/VulkanVillageTileSynchronization.h"
#include "world/generation/Gpu_Climate_Data.h"
#include "world/generation/Gpu_River_Data.h"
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
    const auto bytes=f.tellg();
    if(!f||bytes<20||bytes%4)throw std::runtime_error("Invalid village tile SPIR-V: "+path.string());
    std::vector<uint32_t> spv(size_t(bytes)/4);f.seekg(0);
    if(!f.read(reinterpret_cast<char*>(spv.data()),std::streamsize(bytes))||spv[0]!=0x07230203u)
        throw std::runtime_error("Invalid village tile SPIR-V: "+path.string());
    return spv;
}
}
void VulkanVillageTileRuntime::initialize(VkPhysicalDevice physical,VkDevice device,
                                          const std::filesystem::path& shaders,uint32_t capacity){
    if(device_||!device||!physical||capacity!=coordinator_.capacity())
        throw std::invalid_argument("Village tile Vulkan device/capacity");
    VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(physical,&props);
    const VkDeviceSize tileBytes=VkDeviceSize(capacity)*Gpu_Village_Terrain_Bridge::tile_pixels*sizeof(Gpu_Village_Terrain_Bridge::Sample);
    if(props.limits.maxStorageBufferRange<tileBytes ||
       props.limits.maxComputeWorkGroupCount[0]<16 || props.limits.maxComputeWorkGroupSize[0]<64 ||
       props.limits.maxComputeWorkGroupInvocations<64 ||
       props.limits.maxPerStageDescriptorStorageBuffers<4 || props.limits.maxDescriptorSetStorageBuffers<4 ||
       props.limits.maxPushConstantsSize<sizeof(Gpu_Village_Terrain_Bridge::PackPush))
        throw std::runtime_error("Vulkan village tile compute limits");
    device_=device;
    try{
        // Stage167: 128 x 16B sorted tile descriptors. Per-reader host write
        // is tiny and avoids copying a full 1MiB device-local atlas.
        readerMetadata_.create(physical,device,capacity*sizeof(Gpu_Village_Terrain_Bridge::Tile),
                               VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                               VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                               VK_MEMORY_PROPERTY_HOST_COHERENT_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
        atlas_.create(physical,device,tileBytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        status_.create(physical,device,4,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|
                       VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        readback_.create(physical,device,4,VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT|
                         VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
        std::array<VkDescriptorSetLayoutBinding,4> b{};
        for(uint32_t i=0;i<4;++i)b[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dl.bindingCount=uint32_t(b.size());dl.pBindings=b.data();
        check(vkCreateDescriptorSetLayout(device,&dl,nullptr,&layout_),"Village tile layout");
        VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,4};
        VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pool.maxSets=1;pool.poolSizeCount=1;pool.pPoolSizes=&ps;
        check(vkCreateDescriptorPool(device,&pool,nullptr,&descriptors_),"Village tile descriptor pool");
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool=descriptors_;alloc.descriptorSetCount=1;alloc.pSetLayouts=&layout_;
        check(vkAllocateDescriptorSets(device,&alloc,&set_),"Village tile descriptor set");
        VkPushConstantRange pc{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(Gpu_Village_Terrain_Bridge::PackPush)};
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pl.setLayoutCount=1;pl.pSetLayouts=&layout_;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&pc;
        check(vkCreatePipelineLayout(device,&pl,nullptr,&pipelineLayout_),"Village tile pipeline layout");
        const auto spv=load(shaders/"worldgen_village_tile_pack.comp.spv");
        VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        sm.codeSize=spv.size()*4;sm.pCode=spv.data();
        VkShaderModule module=VK_NULL_HANDLE;
        check(vkCreateShaderModule(device,&sm,nullptr,&module),"Village tile shader module");
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.layout=pipelineLayout_;ci.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        ci.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;ci.stage.module=module;ci.stage.pName="main";
        const auto result=vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&ci,nullptr,&pipeline_);
        vkDestroyShaderModule(device,module,nullptr);
        check(result,"Village tile pipeline");
    }catch(...){shutdown();throw;}
}
bool VulkanVillageTileRuntime::record(VkCommandBuffer cmd,int32_t chunk_x,int32_t chunk_z,
                                      VkBuffer terrain,VkBuffer river){
    if(!device_||!cmd||!pipeline_||!terrain||!river)return false;
    if(!coordinator_.begin(chunk_x,chunk_z))return false;
    const auto ticket=coordinator_.recording();
    if(!ticket)return false;
    Gpu_Village_Terrain_Bridge::PackPush push{};
    if(!Gpu_Village_Terrain_Bridge::pack(ticket->slot,coordinator_.capacity(),push)){
        coordinator_.cancel();return false;
    }
    std::array<VkDescriptorBufferInfo,4> infos{{
        {terrain,0,Gpu_Climate_Dispatch::columns*sizeof(Gpu_Climate_Dispatch::Terrain)},
        {river,0,Gpu_River_Dispatch::column_resolved_cells*16ull},
        {atlas_.buffer(),0,atlas_.size()},
        {status_.buffer(),0,4}
    }};
    std::array<VkWriteDescriptorSet,4> writes{};
    for(uint32_t i=0;i<4;++i){
        writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet=set_;writes[i].dstBinding=i;writes[i].descriptorCount=1;
        writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[i].pBufferInfo=&infos[i];
    }
    vkUpdateDescriptorSets(device_,uint32_t(writes.size()),writes.data(),0,nullptr);
    VulkanVillageTileSynchronization::record(cmd,VulkanVillageTileSynchronization::Edge::TerrainRiverToPack);
    vkCmdFillBuffer(cmd,status_.buffer(),0,4,0);
    VulkanVillageTileSynchronization::record(cmd,VulkanVillageTileSynchronization::Edge::StatusClearToCompute);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline_);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout_,0,1,&set_,0,nullptr);
    vkCmdPushConstants(cmd,pipelineLayout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(push),&push);
    vkCmdDispatch(cmd,16,1,1);
    VkMemoryBarrier after{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    after.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;after.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0,1,&after,0,nullptr,0,nullptr);
    const VkBufferCopy copy{0,0,4};vkCmdCopyBuffer(cmd,status_.buffer(),readback_.buffer(),1,&copy);
    after.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;after.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                         0,1,&after,0,nullptr,0,nullptr);
    return true;
}
bool VulkanVillageTileRuntime::submitted(uint64_t fence_epoch) noexcept {
    if(pendingEpoch_ || !coordinator_.submitted(fence_epoch))return false;
    pendingEpoch_=fence_epoch;
    return true;
}
bool VulkanVillageTileRuntime::completed(uint64_t fence_epoch,bool source_match) noexcept {
    // Do not even read mapped memory before the owner has confirmed the exact
    // fence epoch of the queued pack. Reusing a stale epoch is rejected.
    if(!pendingEpoch_ || pendingEpoch_!=fence_epoch)return false;
    uint32_t flags=Gpu_Village_Terrain_Bridge::source_invalid;
    try{readback_.read(0,&flags,sizeof(flags));}catch(...){flags=Gpu_Village_Terrain_Bridge::source_invalid;}
    const bool valid=flags==0 && source_match;
    const bool processed=coordinator_.completed(fence_epoch,flags==0,source_match);
    pendingEpoch_=0;
    return processed && valid;
}
std::optional<VulkanVillageTileRuntime::ReaderView> VulkanVillageTileRuntime::beginReader(uint64_t epoch){
    if(!device_ || !readerMetadata_ || pendingEpoch_)return std::nullopt;
    auto snapshot=coordinator_.begin_reader(epoch);
    if(!snapshot)return std::nullopt;
    try{
        // No other reader or writer can mutate this metadata or its atlas
        // slots before completedReader(). A failed write rolls back the lease.
        readerMetadata_.write(0,snapshot->tiles.data(),
                              snapshot->tiles.size()*sizeof(Gpu_Village_Terrain_Bridge::Tile));
    }catch(...){coordinator_.cancel_reader();return std::nullopt;}
    return ReaderView{readerMetadata_.buffer(),atlas_.buffer(),
                      static_cast<uint32_t>(snapshot->tiles.size()),snapshot->atlas_capacity,epoch};
}
void VulkanVillageTileRuntime::recordReaderBarriers(VkCommandBuffer cmd)const noexcept {
    if(!device_||!cmd||!coordinator_.has_reader())return;
    // Metadata was written on HOST; atlas was written by a previous COMPUTE
    // submission. Both dependencies are required on Vulkan 1.2.
    VulkanVillageTileSynchronization::record(cmd,VulkanVillageTileSynchronization::Edge::HostMetadataToRead);
    VulkanVillageTileSynchronization::record(cmd,VulkanVillageTileSynchronization::Edge::PackToSampling);
}
bool VulkanVillageTileRuntime::submittedReader(uint64_t epoch)noexcept {
    return coordinator_.submit_reader(epoch);
}
bool VulkanVillageTileRuntime::completedReader(uint64_t epoch)noexcept {
    return coordinator_.complete_reader(epoch);
}
bool VulkanVillageTileRuntime::cancelReader()noexcept {
    return coordinator_.cancel_reader();
}
void VulkanVillageTileRuntime::shutdown() noexcept {
    if(!device_)return;
    if(pipeline_)vkDestroyPipeline(device_,pipeline_,nullptr);
    if(pipelineLayout_)vkDestroyPipelineLayout(device_,pipelineLayout_,nullptr);
    if(descriptors_)vkDestroyDescriptorPool(device_,descriptors_,nullptr);
    if(layout_)vkDestroyDescriptorSetLayout(device_,layout_,nullptr);
    atlas_.destroy();status_.destroy();readback_.destroy();readerMetadata_.destroy();
    pendingEpoch_=0;
    pipeline_=VK_NULL_HANDLE;pipelineLayout_=VK_NULL_HANDLE;
    descriptors_=VK_NULL_HANDLE;layout_=VK_NULL_HANDLE;set_=VK_NULL_HANDLE;device_=VK_NULL_HANDLE;
}
}
