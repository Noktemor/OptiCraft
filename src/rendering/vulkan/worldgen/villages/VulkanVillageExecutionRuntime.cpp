#include "rendering/vulkan/worldgen/villages/VulkanVillageExecutionRuntime.h"
#include "rendering/vulkan/worldgen/villages/VulkanVillageTileSynchronization.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace OptiCraft::Vulkan {
namespace {
void check(VkResult result,const char* action){
    if(result!=VK_SUCCESS)throw std::runtime_error(std::string(action)+": "+std::to_string(result));
}
std::vector<uint32_t> load(const std::filesystem::path& path){
    std::ifstream input(path,std::ios::binary|std::ios::ate);
    if(!input)throw std::runtime_error("Village scheduler shader missing: "+path.string());
    const std::streamsize n=input.tellg();
    if(n<20 || n%4)throw std::runtime_error("Village scheduler invalid SPIR-V: "+path.string());
    std::vector<uint32_t> words(size_t(n)/4);input.seekg(0);
    if(!input.read(reinterpret_cast<char*>(words.data()),n)||words[0]!=0x07230203u)
        throw std::runtime_error("Village scheduler bad SPIR-V: "+path.string());
    return words;
}
}
void VulkanVillageExecutionRuntime::initialize(VkPhysicalDevice physical,VkDevice device,
                                                const std::filesystem::path& dir){
    if(device_ || !physical || !device)throw std::invalid_argument("Village scheduler lifetime");
    VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(physical,&props);
    constexpr uint32_t C=batch_capacity;
    constexpr VkDeviceSize layoutBytes=VkDeviceSize(C)*Gpu_Village_Layout::slots*sizeof(Gpu_Village_Layout::Query);
    if(props.limits.maxStorageBufferRange<layoutBytes ||
       props.limits.maxComputeWorkGroupCount[0]<Gpu_Village_Layout::groups_x ||
       props.limits.maxComputeWorkGroupCount[1]<C ||
       props.limits.maxComputeWorkGroupSize[0]<256 || props.limits.maxComputeWorkGroupInvocations<256 ||
       props.limits.maxPerStageDescriptorStorageBuffers<5 || props.limits.maxDescriptorSetStorageBuffers<5 ||
       props.limits.maxPushConstantsSize<sizeof(Gpu_Village_Sites::Push))
        throw std::runtime_error("Village scheduler device limits");
    physical_=physical;device_=device;
    try {
        const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,25};
        VkDescriptorPoolCreateInfo pc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pc.maxSets=6;pc.poolSizeCount=1;pc.pPoolSizes=&size;
        check(vkCreateDescriptorPool(device_,&pc,nullptr,&pool_),"Village scheduler pool");
        const std::array<const char*,6> files{
            "worldgen_village_sites.comp.spv","worldgen_village_compact.comp.spv",
            "worldgen_village_layout.comp.spv","worldgen_village_result_count.comp.spv",
            "worldgen_village_result_offsets.comp.spv","worldgen_village_result_emit.comp.spv"};
        for(uint32_t pass=0;pass<6;++pass){
            auto& p=pipeline_[pass];
            const uint32_t n=(pass==0||pass==4)?5:(pass==3?3:4);
            std::array<VkDescriptorSetLayoutBinding,5> bindings{};
            for(uint32_t i=0;i<n;++i)
                bindings[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
            VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
            li.bindingCount=n;li.pBindings=bindings.data();
            check(vkCreateDescriptorSetLayout(device_,&li,nullptr,&p.layout),"Village scheduler set layout");
            VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            ai.descriptorPool=pool_;ai.descriptorSetCount=1;ai.pSetLayouts=&p.layout;
            check(vkAllocateDescriptorSets(device_,&ai,&p.set),"Village scheduler set");
            VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,
                 pass==1||pass>=3?uint32_t(sizeof(Gpu_Village_Compact::Push)):uint32_t(sizeof(Gpu_Village_Sites::Push))};
            VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
            pli.setLayoutCount=1;pli.pSetLayouts=&p.layout;
            pli.pushConstantRangeCount=1;pli.pPushConstantRanges=&range;
            check(vkCreatePipelineLayout(device_,&pli,nullptr,&p.pipelineLayout),"Village scheduler pipeline layout");
            const auto spirv=load(dir/files[pass]);
            VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            smi.codeSize=spirv.size()*4;smi.pCode=spirv.data();
            VkShaderModule sm=VK_NULL_HANDLE;
            check(vkCreateShaderModule(device_,&smi,nullptr,&sm),"Village scheduler shader");
            VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
            ci.layout=p.pipelineLayout;ci.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
            ci.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;ci.stage.module=sm;ci.stage.pName="main";
            const VkResult result=vkCreateComputePipelines(device_,VK_NULL_HANDLE,1,&ci,nullptr,&p.pipeline);
            vkDestroyShaderModule(device_,sm,nullptr);check(result,"Village scheduler pipeline");
        }
        constexpr auto gpu=VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        constexpr auto storage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        const auto make=[&](VulkanDeviceBuffer& b,VkDeviceSize bytes,VkBufferUsageFlags usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                            VkMemoryPropertyFlags memory=VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT){
            b.create(physical_,device_,bytes,usage,memory,
                     memory==gpu?0:VK_MEMORY_PROPERTY_HOST_COHERENT_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
        };
        make(cells_,C*sizeof(Gpu_Village_Sites::Cell),storage,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        make(candidates_,C*sizeof(Gpu_Village_Sites::Candidate));
        make(siteQueries_,C*9ull*sizeof(Gpu_Village_Sites::Query));
        make(siteResponses_,C*9ull*sizeof(Gpu_Village_Sites::Response));
        make(accepted_,C*sizeof(Gpu_Village_Layout::Site));
        make(compact_,C*sizeof(Gpu_Village_Layout::Site));
        make(dispatch_,sizeof(Gpu_Village_Compact::DispatchPair),storage|VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
        make(stats_,sizeof(Gpu_Village_Compact::Statistics),storage|VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        make(layoutQueries_,C*Gpu_Village_Layout::slots*sizeof(Gpu_Village_Layout::Query));
        make(layoutHeights_,C*Gpu_Village_Layout::slots*sizeof(Gpu_Village_Layout::Heights));
        make(layoutResults_,C*Gpu_Village_Layout::slots*sizeof(Gpu_Village_Layout::Result));
        make(siteCounts_,batch_capacity*4ull);
        make(siteOffsets_,batch_capacity*4ull);
        make(commandStats_,sizeof(Gpu_Village_Result_Commands::Summary),storage|VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        make(orderedCommands_,VkDeviceSize(Gpu_Village_Result_Commands::max_commands)*sizeof(Gpu_Village_Result_Commands::Command));
        make(status_,4,storage|VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        // 4B status + 16B compact statistics + 16B ordered-command stats.
        make(certificateReadback_,36,VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
    }catch(...){shutdown();throw;}
}
void VulkanVillageExecutionRuntime::computeBarrier(VkCommandBuffer cmd)const noexcept{
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
    mb.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&mb,0,nullptr,0,nullptr);
}
void VulkanVillageExecutionRuntime::bind(uint32_t pass,VkCommandBuffer cmd,uint32_t phase,
                uint32_t count,std::span<const VkDescriptorBufferInfo> buffers){
    auto& p=pipeline_[pass];
    std::array<VkWriteDescriptorSet,5> writes{};
    for(uint32_t i=0;i<buffers.size();++i){
        auto& w=writes[i];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet=p.set;w.dstBinding=i;w.descriptorCount=1;
        w.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w.pBufferInfo=&buffers[i];
    }
    // Each set is updated exactly once per submitted transaction; subsequent
    // phase dispatches reuse it without rewriting descriptors.
    if(phase==0)vkUpdateDescriptorSets(device_,uint32_t(buffers.size()),writes.data(),0,nullptr);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,p.pipeline);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,p.pipelineLayout,0,1,&p.set,0,nullptr);
    if(pass==1||pass>=3){const Gpu_Village_Compact::Push push{count};
        vkCmdPushConstants(cmd,p.pipelineLayout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(push),&push);
    }else {const Gpu_Village_Layout::Push push{count,phase};
        vkCmdPushConstants(cmd,p.pipelineLayout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(push),&push);
    }
}
bool VulkanVillageExecutionRuntime::record(VkCommandBuffer cmd,
                const VulkanVillageTileRuntime::ReaderView& view,
                std::span<const Gpu_Village_Sites::Cell> cells,
                VulkanVillageSamplerRuntime& samplers){
    if(!ready()||!samplers.leaseReady(view)||!cmd||recorded_||inFlight_||!view.epoch||
       !view.atlas||!view.metadata||!view.tile_count||
       cells.empty()||cells.size()>batch_capacity)return false;
    Gpu_Village_Sites::Push validated{};
    if(!Gpu_Village_Sites::prepare(cells,Gpu_Village_Sites::query_phase,validated))return false;
    try{cells_.write(0,cells.data(),cells.size_bytes());}
    catch(...){return false;}
    const uint32_t n=validated.count;
    const auto info=[](const VulkanDeviceBuffer& b)->VkDescriptorBufferInfo{return {b.buffer(),0,b.size()};};
    const std::array<VkDescriptorBufferInfo,5> siteInfo{
        info(cells_),info(candidates_),info(siteQueries_),info(siteResponses_),info(accepted_)};
    const std::array<VkDescriptorBufferInfo,4> compactInfo{
        info(accepted_),info(compact_),info(dispatch_),info(stats_)};
    const std::array<VkDescriptorBufferInfo,4> layoutInfo{
        info(compact_),info(layoutQueries_),info(layoutHeights_),info(layoutResults_)};
    VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    host.srcAccessMask=VK_ACCESS_HOST_WRITE_BIT;host.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         0,1,&host,0,nullptr,0,nullptr);
    bind(0,cmd,0,n,siteInfo);vkCmdDispatch(cmd,Gpu_Village_Sites::groups(n),1,1);
    computeBarrier(cmd);
    const auto b=[](const VulkanDeviceBuffer& v)->VulkanVillageSamplerRuntime::Buffer{
        return {v.buffer(),0,v.size()};};
    if(!samplers.recordSites(cmd,view,n,{b(siteQueries_),b(candidates_),b(siteResponses_),b(status_)}))return false;
    computeBarrier(cmd);
    bind(0,cmd,1,n,siteInfo);vkCmdDispatch(cmd,Gpu_Village_Sites::groups(n),1,1);
    computeBarrier(cmd);
    bind(1,cmd,0,n,compactInfo);vkCmdDispatch(cmd,1,1,1);
    // Compact supplies both stable contiguous sites and VkDispatchIndirectCommand.
    computeBarrier(cmd);
    VulkanVillageTileSynchronization::record(cmd,VulkanVillageTileSynchronization::Edge::CompactToIndirect);
    bind(2,cmd,0,batch_capacity,layoutInfo);
    vkCmdDispatchIndirect(cmd,dispatch_.buffer(),0);
    computeBarrier(cmd);
    if(!samplers.recordLayoutIndirect(cmd,view,{b(layoutQueries_),b(layoutHeights_),b(status_)},
                                      dispatch_.buffer(),0,batch_capacity))return false;
    computeBarrier(cmd);
    bind(2,cmd,1,batch_capacity,layoutInfo);
    VulkanVillageTileSynchronization::record(cmd,VulkanVillageTileSynchronization::Edge::CompactToIndirect);
    vkCmdDispatchIndirect(cmd,dispatch_.buffer(),sizeof(Gpu_Village_Compact::Dispatch));
    // Stage171: stable GPU-only result packing; no CPU readback or atomic
    // append. Slot order is road-major, followed by ordered house candidates.
    computeBarrier(cmd);
    const std::array<VkDescriptorBufferInfo,3> countInfo{info(layoutResults_),info(stats_),info(siteCounts_)};
    const std::array<VkDescriptorBufferInfo,5> offsetInfo{
        info(siteCounts_),info(siteOffsets_),info(commandStats_),info(stats_),info(status_)};
    const std::array<VkDescriptorBufferInfo,4> emitInfo{
        info(layoutResults_),info(stats_),info(siteOffsets_),info(orderedCommands_)};
    bind(3,cmd,0,batch_capacity,countInfo);vkCmdDispatch(cmd,1,batch_capacity,1);
    computeBarrier(cmd);
    bind(4,cmd,0,batch_capacity,offsetInfo);vkCmdDispatch(cmd,1,1,1);
    computeBarrier(cmd);
    bind(5,cmd,0,batch_capacity,emitInfo);vkCmdDispatch(cmd,1,batch_capacity,1);
    computeBarrier(cmd);
    // Results remain GPU resident for future structure/overlay consumption.
    VkMemoryBarrier toCopy{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    toCopy.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
    toCopy.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0,1,&toCopy,0,nullptr,0,nullptr);
    const VkBufferCopy statusCopy{0,0,4},statCopy{0,4,sizeof(Gpu_Village_Compact::Statistics)},
        commandsCopy{0,20,sizeof(Gpu_Village_Result_Commands::Summary)};
    vkCmdCopyBuffer(cmd,status_.buffer(),certificateReadback_.buffer(),1,&statusCopy);
    vkCmdCopyBuffer(cmd,stats_.buffer(),certificateReadback_.buffer(),1,&statCopy);
    vkCmdCopyBuffer(cmd,commandStats_.buffer(),certificateReadback_.buffer(),1,&commandsCopy);
    VkMemoryBarrier toHost{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    toHost.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    toHost.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                         0,1,&toHost,0,nullptr,0,nullptr);
    epoch_=view.epoch;count_=n;recorded_=true;last_={};return true;
}
bool VulkanVillageExecutionRuntime::submitted(uint64_t epoch)noexcept{
    if(!recorded_||inFlight_||epoch!=epoch_)return false;
    inFlight_=true;return true;
}
VulkanVillageExecutionRuntime::Certificate VulkanVillageExecutionRuntime::completed(uint64_t epoch)noexcept{
    if(!inFlight_||epoch!=epoch_)return {};
    Certificate c{};c.epoch=epoch;c.submitted_cells=count_;
    try {
        struct Snapshot{uint32_t flags,accepted,input_count,unused0,unused1;
            uint32_t commands,sites,overflow,reserved;};
        Snapshot s{};static_assert(sizeof(s)==36);
        certificateReadback_.read(0,&s,sizeof(s));
        c.status_flags=s.flags;
        c.accepted_villages=s.accepted;
        c.emitted_commands=s.commands;
        c.valid=s.flags==0 && s.input_count==count_ && s.accepted<=count_ &&
            s.sites==s.accepted && s.overflow==0 &&
            s.commands<=s.accepted*Gpu_Village_Layout::slots;
    }catch(...){c.status_flags=Gpu_Village_Terrain_Bridge::source_invalid;c.valid=false;}
    last_=c;recorded_=false;inFlight_=false;epoch_=0;count_=0;return c;
}
bool VulkanVillageExecutionRuntime::cancel(uint64_t epoch)noexcept{
    if(!recorded_||inFlight_||epoch!=epoch_)return false;
    recorded_=false;epoch_=0;count_=0;return true;
}
VulkanVillageExecutionRuntime::Output VulkanVillageExecutionRuntime::output()const noexcept{
    if(!ready() || (!recorded_&&!inFlight_&& !last_.valid))return {};
    return {compact_.buffer(),layoutResults_.buffer(),stats_.buffer(),orderedCommands_.buffer(),
            commandStats_.buffer(),siteOffsets_.buffer(),batch_capacity,epoch_?epoch_:last_.epoch};
}
void VulkanVillageExecutionRuntime::shutdown()noexcept{
    if(!device_)return;
    for(auto& p:pipeline_){
        if(p.pipeline)vkDestroyPipeline(device_,p.pipeline,nullptr);
        if(p.pipelineLayout)vkDestroyPipelineLayout(device_,p.pipelineLayout,nullptr);
        if(p.layout)vkDestroyDescriptorSetLayout(device_,p.layout,nullptr);
        p={};
    }
    if(pool_)vkDestroyDescriptorPool(device_,pool_,nullptr);
    pool_=VK_NULL_HANDLE;
    cells_.destroy();candidates_.destroy();siteQueries_.destroy();siteResponses_.destroy();
    accepted_.destroy();compact_.destroy();dispatch_.destroy();stats_.destroy();
    layoutQueries_.destroy();layoutHeights_.destroy();layoutResults_.destroy();
    siteCounts_.destroy();siteOffsets_.destroy();commandStats_.destroy();orderedCommands_.destroy();
    status_.destroy();certificateReadback_.destroy();
    device_=VK_NULL_HANDLE;physical_=VK_NULL_HANDLE;
    epoch_=0;count_=0;recorded_=false;inFlight_=false;last_={};
}
}
