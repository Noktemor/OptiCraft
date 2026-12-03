#include "rendering/vulkan/worldgen/villages/VulkanVillageOverlayRuntime.h"
#include "rendering/vulkan/streaming/OverlaySnapshot.h"
#include "world/generation/Gpu_Village_Change_Propagation.h"
#include <array>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
namespace OptiCraft::Vulkan {
namespace {
void check(VkResult r,const char* action){if(r!=VK_SUCCESS)throw std::runtime_error(std::string(action)+": "+std::to_string(r));}
std::vector<uint32_t> load(const std::filesystem::path& path){
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    if(!f)throw std::runtime_error("Village overlay SPIR-V missing");
    const auto len=f.tellg();
    if(len<20||len%4)throw std::runtime_error("Village overlay bad SPIR-V size");
    std::vector<uint32_t> words(size_t(len)/4);f.seekg(0);
    if(!f.read(reinterpret_cast<char*>(words.data()),len)||words[0]!=0x07230203u)
        throw std::runtime_error("Village overlay invalid SPIR-V");
    return words;
}
}
void VulkanVillageOverlayRuntime::initialize(VkPhysicalDevice physical,VkDevice device,
                                             const std::filesystem::path& shaders,
                                             const Gpu_Village_Overlay_Catalog::Pack& pack){
    namespace D=Gpu_Village_Overlay_Catalog;
    if(device_||!physical||!device||!pack.ready())throw std::invalid_argument("Village overlay lifecycle/catalog");
    VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(physical,&props);
    const auto& lim=props.limits;
    if(lim.maxPerStageDescriptorStorageBuffers<8||lim.maxDescriptorSetStorageBuffers<8||
       lim.maxComputeWorkGroupCount[0]<128||lim.maxComputeWorkGroupSize[0]<64||
       lim.maxComputeWorkGroupInvocations<64||lim.maxPushConstantsSize<sizeof(Push)||
       lim.maxStorageBufferRange<OverlaySnapshot::blockBytes+OverlaySnapshot::metaBytes||
       lim.maxStorageBufferRange<pack.words.size()*sizeof(D::Vec4)||
       lim.maxStorageBufferRange<(64ull+64ull*D::max_filtered_commands)*4ull)
        throw std::runtime_error("Village overlay Vulkan compute limits");
    device_=device;
    try{
        VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,23};
        VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pi.maxSets=4;pi.poolSizeCount=1;pi.pPoolSizes=&ps;
        check(vkCreateDescriptorPool(device_,&pi,nullptr,&pool_),"Village overlay pool");
        constexpr std::array<const char*,4> files{
            "worldgen_village_overlay_filter.comp.spv",
            "worldgen_village_overlay_tile_bins.comp.spv",
            "worldgen_village_overlay_apply.comp.spv",
            "worldgen_village_snapshot_audit.comp.spv"};
        for(uint32_t pass=0;pass<4;++pass){
            auto& p=pass_[pass];
            const uint32_t bindings=pass==0?6:(pass==1?5:(pass==2?8:4));
            std::array<VkDescriptorSetLayoutBinding,8> b{};
            for(uint32_t i=0;i<bindings;++i)b[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
            VkDescriptorSetLayoutCreateInfo d{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
            d.bindingCount=bindings;d.pBindings=b.data();
            check(vkCreateDescriptorSetLayout(device_,&d,nullptr,&p.layout),"Village overlay set layout");
            VkDescriptorSetAllocateInfo a{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            a.descriptorPool=pool_;a.descriptorSetCount=1;a.pSetLayouts=&p.layout;
            check(vkAllocateDescriptorSets(device_,&a,&p.set),"Village overlay descriptor set");
            VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(Push)};
            VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
            pli.setLayoutCount=1;pli.pSetLayouts=&p.layout;pli.pushConstantRangeCount=1;pli.pPushConstantRanges=&range;
            check(vkCreatePipelineLayout(device_,&pli,nullptr,&p.pipelineLayout),"Village overlay pipeline layout");
            const auto spirv=load(shaders/files[pass]);
            VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            smi.codeSize=spirv.size()*4;smi.pCode=spirv.data();VkShaderModule sm=VK_NULL_HANDLE;
            check(vkCreateShaderModule(device_,&smi,nullptr,&sm),"Village overlay shader");
            VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
            ci.layout=p.pipelineLayout;ci.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
            ci.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;ci.stage.module=sm;ci.stage.pName="main";
            const auto r=vkCreateComputePipelines(device_,VK_NULL_HANDLE,1,&ci,nullptr,&p.pipeline);
            vkDestroyShaderModule(device_,sm,nullptr);check(r,"Village overlay compute pipeline");
        }
        constexpr auto local=VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,host=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
        constexpr auto storage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        catalog_.create(physical,device_,pack.words.size()*sizeof(D::Vec4),storage,host,
                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
        catalog_.write(0,pack.words.data(),catalog_.size());
        indices_.create(physical,device_,D::max_filtered_commands*4ull,storage,local);
        tileBins_.create(physical,device_,(64ull+64ull*D::max_filtered_commands)*4ull,storage,local);
        filter_.create(physical,device_,sizeof(D::FilterStats),storage|VK_BUFFER_USAGE_TRANSFER_SRC_BIT,local);
        changes_.create(physical,device_,8192*4ull,storage,local);
        readback_.create(physical,device_,sizeof(D::FilterStats),VK_BUFFER_USAGE_TRANSFER_DST_BIT,host,
                         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
        differences_.create(physical,device_,52,storage|VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT,local);
        differenceReadback_.create(physical,device_,52,VK_BUFFER_USAGE_TRANSFER_DST_BIT,host,
                                   VK_MEMORY_PROPERTY_HOST_COHERENT_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    }catch(...){shutdown();throw;}
}
bool VulkanVillageOverlayRuntime::record(VkCommandBuffer cmd,
        const VulkanVillageExecutionRuntime::Output& output,
        const VulkanVillageExecutionRuntime::Certificate& certificate,
        int32_t cx,int32_t cy,int32_t cz,VkBuffer source,VkBuffer target,
        VkBuffer cpuExpected) noexcept{
    if(!ready()||!cmd||!source||!target||source==target||recorded_||inFlight_||
       !certificate.valid||!certificate.epoch||certificate.epoch!=output.epoch||
       output.capacity!=VulkanVillageExecutionRuntime::batch_capacity||
       certificate.emitted_commands>Gpu_Village_Result_Commands::max_commands||
       !output.ordered_commands||!output.command_summary||!output.site_offsets)return false;
    const int64_t x=int64_t(cx)*32,y=int64_t(cy)*32,z=int64_t(cz)*32;
    constexpr int64_t hi=std::numeric_limits<int32_t>::max()-31,lo=std::numeric_limits<int32_t>::min();
    if(x<lo||y<lo||z<lo||x>hi||y>hi||z>hi)return false;
    const Push push{int32_t(x),int32_t(y),int32_t(z),Gpu_Village_Overlay_Catalog::max_filtered_commands};
    // Copy before writing: the original certified snapshot stays immutable.
    const VkBufferCopy copy{0,0,OverlaySnapshot::blockBytes+OverlaySnapshot::metaBytes};
    vkCmdCopyBuffer(cmd,source,target,1,&copy);
    VkMemoryBarrier transfer{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    transfer.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    transfer.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         0,1,&transfer,0,nullptr,0,nullptr);
    const std::array<VkDescriptorBufferInfo,6> filterInfo{{
        {output.ordered_commands,0,VkDeviceSize(Gpu_Village_Result_Commands::max_commands)*16},
        {output.command_summary,0,16},
        {output.site_offsets,0,VkDeviceSize(output.capacity)*4},
        {catalog_.buffer(),0,catalog_.size()},{indices_.buffer(),0,indices_.size()},
        {filter_.buffer(),0,filter_.size()}}};
    const std::array<VkDescriptorBufferInfo,5> tileInfo{{
        filterInfo[0],filterInfo[4],filterInfo[5],filterInfo[3],
        {tileBins_.buffer(),0,tileBins_.size()}}};
    const std::array<VkDescriptorBufferInfo,8> applyInfo{{
        tileInfo[4],
        {target,0,OverlaySnapshot::blockBytes},
        {target,OverlaySnapshot::blockBytes,OverlaySnapshot::metaBytes},
        filterInfo[0],filterInfo[4],filterInfo[5],filterInfo[3],
        {changes_.buffer(),0,changes_.size()}}};
    const auto bind=[&](uint32_t which,const auto& infos){
        auto& p=pass_[which];std::array<VkWriteDescriptorSet,8> writes{};
        for(uint32_t i=0;i<infos.size();++i){
            auto& w=writes[i];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w.dstSet=p.set;w.dstBinding=i;w.descriptorCount=1;
            w.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w.pBufferInfo=&infos[i];
        }
        vkUpdateDescriptorSets(device_,uint32_t(infos.size()),writes.data(),0,nullptr);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,p.pipeline);
        vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,p.pipelineLayout,0,1,&p.set,0,nullptr);
        vkCmdPushConstants(cmd,p.pipelineLayout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(push),&push);
    };
    bind(0,filterInfo);vkCmdDispatch(cmd,1,1,1);
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
    barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         0,1,&barrier,0,nullptr,0,nullptr);
    // One group per 8x8x8 tile. Stable subsequences of the filtered list
    // avoid scanning all buildings for each of 8192 voxel groups.
    bind(1,tileInfo);vkCmdDispatch(cmd,64,1,1);
    barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
    barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         0,1,&barrier,0,nullptr,0,nullptr);
    bind(2,applyInfo);vkCmdDispatch(cmd,128,1,1);
    // Initialize the independent parity certificate in TRANSFER, then wait
    // for both the prior apply shader and the initialization before comparing.
    vkCmdFillBuffer(cmd,differences_.buffer(),0,52,0u);
    vkCmdFillBuffer(cmd,differences_.buffer(),4,4,UINT32_MAX);
    vkCmdFillBuffer(cmd,differences_.buffer(),20,4,UINT32_MAX);
    barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&barrier,0,nullptr,0,nullptr);
    const std::array<VkDescriptorBufferInfo,4> comparison{{
        {source,0,OverlaySnapshot::blockBytes+OverlaySnapshot::metaBytes},
        {target,0,OverlaySnapshot::blockBytes+OverlaySnapshot::metaBytes},
        {cpuExpected ? cpuExpected : source,0,OverlaySnapshot::blockBytes+OverlaySnapshot::metaBytes},
        {differences_.buffer(),0,52}}};
    bind(3,comparison);vkCmdDispatch(cmd,96,1,1);
    barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
    barrier.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0,1,&barrier,0,nullptr,0,nullptr);
    const VkBufferCopy certificateCopy{0,0,sizeof(Gpu_Village_Overlay_Catalog::FilterStats)};
    vkCmdCopyBuffer(cmd,filter_.buffer(),readback_.buffer(),1,&certificateCopy);
    const VkBufferCopy auditCopy{0,0,52};
    vkCmdCopyBuffer(cmd,differences_.buffer(),differenceReadback_.buffer(),1,&auditCopy);
    barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                         0,1,&barrier,0,nullptr,0,nullptr);
    epoch_=certificate.epoch;sourceSites_=certificate.accepted_villages;
    sourceCommands_=certificate.emitted_commands;hasCpuReference_=cpuExpected!=VK_NULL_HANDLE;
    recorded_=true;return true;
}
bool VulkanVillageOverlayRuntime::submitted(uint64_t epoch)noexcept{
    if(!recorded_||inFlight_||epoch!=epoch_)return false;
    inFlight_=true;return true;
}
VulkanVillageOverlayRuntime::Certificate VulkanVillageOverlayRuntime::completed(uint64_t epoch)noexcept{
    if(!inFlight_||epoch_!=epoch)return {};
    Certificate c{};c.epoch=epoch;
    Gpu_Village_Overlay_Catalog::FilterStats s{};
    std::array<uint32_t,13> parity{};
    try{
        readback_.read(0,&s,sizeof(s));
        differenceReadback_.read(0,parity.data(),sizeof(parity));
        c.selected=s.count;c.flags=s.flags;c.sites=s.sites;c.source_commands=s.source_count;
        c.command_valid=!s.flags && s.count<=Gpu_Village_Overlay_Catalog::max_filtered_commands &&
            s.sites==sourceSites_&&s.source_count==sourceCommands_;
        c.changed_words=parity[0];c.first_changed_word=parity[1];
        c.block_words=parity[2];c.metadata_words=parity[3];
        c.mismatch_words=parity[4];c.first_mismatch_word=parity[5];
        c.mismatch_blocks=parity[6];c.mismatch_metadata=parity[7];
        c.dirty_faces=parity[8];c.changed_block_ids=parity[9];
        c.changed_meta_bytes=parity[10];c.changed_y_layers=parity[11];
        c.light_halo_faces=parity[12];
        c.has_cpu_reference=hasCpuReference_;
        c.matches_cpu=parity[4]==0 && parity[5]==UINT32_MAX &&
                      parity[6]==0 && parity[7]==0;
        // No CPU witness, no authoritative parity. A correct village normally
        // has nonzero changed_words, so comparing only to the input was wrong.
        const Gpu_Village_Change_Propagation::Footprint footprint{
            c.changed_words,c.block_words,c.metadata_words,
            c.changed_block_ids,c.changed_meta_bytes,c.dirty_faces,
            c.light_halo_faces,c.changed_y_layers};
        c.valid=c.command_valid&&c.has_cpu_reference&&c.matches_cpu&&footprint.coherent();
    }catch(...){c.flags=Gpu_Village_Overlay_Catalog::filter_flags_invalid;}
    recorded_=false;inFlight_=false;hasCpuReference_=false;epoch_=0;sourceSites_=sourceCommands_=0;
    return c;
}
bool VulkanVillageOverlayRuntime::cancel(uint64_t epoch)noexcept{
    if(!recorded_||inFlight_||epoch!=epoch_)return false;
    recorded_=false;hasCpuReference_=false;epoch_=0;sourceSites_=sourceCommands_=0;return true;
}
void VulkanVillageOverlayRuntime::shutdown()noexcept{
    if(!device_)return;
    for(auto& p:pass_){
        if(p.pipeline)vkDestroyPipeline(device_,p.pipeline,nullptr);
        if(p.pipelineLayout)vkDestroyPipelineLayout(device_,p.pipelineLayout,nullptr);
        if(p.layout)vkDestroyDescriptorSetLayout(device_,p.layout,nullptr);
        p={};
    }
    if(pool_)vkDestroyDescriptorPool(device_,pool_,nullptr);
    pool_=VK_NULL_HANDLE;
    catalog_.destroy();indices_.destroy();filter_.destroy();tileBins_.destroy();changes_.destroy();readback_.destroy();
    differences_.destroy();differenceReadback_.destroy();
    device_=VK_NULL_HANDLE;recorded_=inFlight_=false;epoch_=0;sourceSites_=sourceCommands_=0;
}
}
