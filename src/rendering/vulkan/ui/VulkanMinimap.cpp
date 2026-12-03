#include "rendering/vulkan/ui/VulkanMinimap.h"
#include "utils/configs/Config_World.h"
#include <algorithm>
#include <stdexcept>
namespace OptiCraft::Vulkan {
namespace {void check(VkResult r){if(r!=VK_SUCCESS)throw std::runtime_error("Vulkan minimap pipeline creation failed");}}
bool VulkanMinimap::same(const StreamResident&a,const StreamResident&b){return a.key==b.key&&a.slot==b.slot&&a.generation==b.generation&&a.instance==b.instance&&a.blocksVersion==b.blocksVersion;}
void VulkanMinimap::initialize(VkPhysicalDevice physical,VkDevice device,std::span<const uint32_t> code,std::span<const uint32_t> visibility){
    device_=device;VkShaderModule module=VK_NULL_HANDLE;
    try{
        std::array<VkDescriptorSetLayoutBinding,3> bindings{};
        for(uint32_t i=0;i<bindings.size();++i)bindings[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};dl.bindingCount=bindings.size();dl.pBindings=bindings.data();check(vkCreateDescriptorSetLayout(device_,&dl,nullptr,&setLayout_));
        VkPushConstantRange push{VK_SHADER_STAGE_COMPUTE_BIT,0,24};VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&setLayout_;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&push;check(vkCreatePipelineLayout(device_,&pl,nullptr,&layout_));
        VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=code.size_bytes();sm.pCode=code.data();check(vkCreateShaderModule(device_,&sm,nullptr,&module));
        VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};cp.layout=layout_;cp.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_COMPUTE_BIT,module,"main",nullptr};check(vkCreateComputePipelines(device_,VK_NULL_HANDLE,1,&cp,nullptr,&pipeline_));
        vkDestroyShaderModule(device_,module,nullptr);module=VK_NULL_HANDLE;
        VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,uint32_t(frames_.size()*3)};VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};dp.maxSets=frames_.size();dp.poolSizeCount=1;dp.pPoolSizes=&ps;check(vkCreateDescriptorPool(device_,&dp,nullptr,&pool_));
        visibility_.create(physical,device_,visibility.size_bytes(),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);visibility_.write(0,visibility.data(),visibility.size_bytes());
        for(auto& frame:frames_){VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};ai.descriptorPool=pool_;ai.descriptorSetCount=1;ai.pSetLayouts=&setLayout_;check(vkAllocateDescriptorSets(device_,&ai,&frame.set));frame.output.create(physical,device_,jobsPerFrame*64*sizeof(uint32_t),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_CACHED_BIT);}
    }catch(...){if(module)vkDestroyShaderModule(device_,module,nullptr);shutdown();throw;}
}
void VulkanMinimap::resetIdle(){pending_.clear();summaries_.clear();caveSummaries_.clear();for(auto& f:frames_)f.jobs.clear();}
void VulkanMinimap::shutdown()noexcept{resetIdle();if(!device_)return;for(auto& f:frames_){f.output.destroy();f.set=VK_NULL_HANDLE;}visibility_.destroy();if(pipeline_)vkDestroyPipeline(device_,pipeline_,nullptr);if(layout_)vkDestroyPipelineLayout(device_,layout_,nullptr);if(pool_)vkDestroyDescriptorPool(device_,pool_,nullptr);if(setLayout_)vkDestroyDescriptorSetLayout(device_,setLayout_,nullptr);pipeline_=VK_NULL_HANDLE;layout_=VK_NULL_HANDLE;pool_=VK_NULL_HANDLE;setLayout_=VK_NULL_HANDLE;device_=VK_NULL_HANDLE;}
bool VulkanMinimap::sameJob(const Job&a,const Job&b){return same(a.source,b.source)&&a.top==b.top&&a.bottom==b.bottom&&a.cave==b.cave&&a.wall==b.wall;}
void VulkanMinimap::enqueue(const Job& job){if(job.cave)std::erase_if(pending_,[&](const Job& a){return a.cave&&a.source.slot==job.source.slot&&!sameJob(a,job);});if(pending_.size()>=128)return;bool queued=std::any_of(pending_.begin(),pending_.end(),[&](const auto& a){return sameJob(a,job);});for(auto& f:frames_)queued|=std::any_of(f.jobs.begin(),f.jobs.end(),[&](const auto& a){return sameJob(a,job);});if(!queued)pending_.push_back(job);}
bool VulkanMinimap::tile(const VulkanChunkStreamGpu& stream,int dimension,int cx,int cz,std::array<uint32_t,64>& out){
    out.fill(0);if(!pipeline_)return false;bool ready=false;
    for(int cy=Config::world_max_chunk_y;cy>=Config::world_min_chunk_y;--cy){
        ChunkKey key{dimension,cx,cy,cz};auto owner=stream.ownedStateAt(key);if(!owner||*owner!=VulkanChunkStreamGpu::OwnershipState::Resident)continue;
        auto r=stream.plan().lookup(key);if(!r)continue;Job job{*r,std::min(31,Config::world_max_y-cy*32)};
        auto it=summaries_.find(r->slot);
        if(it!=summaries_.end()&&sameJob(it->second.job,job)){
            ready=true;for(size_t i=0;i<out.size();++i){if(out[i])continue;uint32_t value=it->second.cells[i];if(!value)continue;int y=cy*32+int(value>>16)-1;if(y>Config::world_max_y)continue;out[i]=(uint32_t(y-Config::world_min_y+1)<<16)|(value&65535u);}
        }else enqueue(job);
    }return ready;
}
bool VulkanMinimap::caveTile(const VulkanChunkStreamGpu& stream,int dim,int cx,int cz,int y,std::array<uint32_t,64>& out){
    out.fill(0);if(!pipeline_)return false;y=std::clamp(y,Config::world_min_y,Config::world_max_y);
    auto div=[](int a){return a/32-(a%32<0);};int lo=std::max(Config::world_min_y,y-12),high=div(y);bool ready=true,any=false;
    for(int cy=high;cy>=div(lo);--cy){ChunkKey key{dim,cx,cy,cz};auto owner=stream.ownedStateAt(key);if(!owner||*owner!=VulkanChunkStreamGpu::OwnershipState::Resident){if(cy==high)return false;break;}auto r=stream.plan().lookup(key);if(!r){if(cy==high)return false;break;}
        Job job{*r,std::min(31,y-cy*32),std::max(0,lo-cy*32),true,cy==high};auto it=caveSummaries_.find(r->slot);
        if(it==caveSummaries_.end()||!sameJob(it->second.job,job)){enqueue(job);ready=false;continue;}any=true;
        for(size_t i=0;i<out.size();++i){if(out[i])continue;auto v=it->second.cells[i];if(v==0xffffffffu){out[i]=v;continue;}if(v)out[i]=(uint32_t(cy*32+int(v>>16)-1-Config::world_min_y+1)<<16)|(v&65535u);}
    }return ready&&any;
}
void VulkanMinimap::record(VulkanChunkStreamGpu& stream,VkCommandBuffer cmd,uint32_t slot){
    if(!pipeline_)return;auto& frame=frames_.at(slot);
    for(size_t j=0;j<frame.jobs.size();++j){auto& job=frame.jobs[j];auto r=stream.plan().slotInfo(job.source.slot);if(!r||!same(*r,job.source))continue;Summary s;s.job=job;frame.output.read(j*64*sizeof(uint32_t),s.cells.data(),64*sizeof(uint32_t));(job.cave?caveSummaries_:summaries_)[job.source.slot]=s;}
    frame.jobs.clear();if(pending_.empty())return;
    struct Push{uint32_t base,uniformPage,outBase,top,bottom,wall;};std::array<Push,jobsPerFrame> pushes{};
    while(!pending_.empty()&&frame.jobs.size()<jobsPerFrame){auto job=pending_.front();pending_.pop_front();auto r=stream.plan().slotInfo(job.source.slot);if(!r||!same(*r,job.source))continue;auto page=stream.minimapBlockPage(job.source.slot);if(!page.active)continue;uint32_t j=frame.jobs.size();pushes[j]={page.value,uint32_t(page.uniform),j*64,uint32_t(job.top),uint32_t(job.bottom),uint32_t(job.wall)};frame.jobs.push_back(job);}
    if(frame.jobs.empty())return;
    std::array<VkDescriptorBufferInfo,3> info{{{stream.blocks(),0,stream.voxelSizes()[0]},{visibility_.buffer(),0,visibility_.size()},{frame.output.buffer(),0,frame.output.size()}}};std::array<VkWriteDescriptorSet,3> writes{};
    for(uint32_t i=0;i<3;++i){writes[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};writes[i].dstSet=frame.set;writes[i].dstBinding=i;writes[i].descriptorCount=1;writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[i].pBufferInfo=&info[i];}vkUpdateDescriptorSets(device_,writes.size(),writes.data(),0,nullptr);
    VkMemoryBarrier before{VK_STRUCTURE_TYPE_MEMORY_BARRIER};before.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_SHADER_WRITE_BIT;before.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&before,0,nullptr,0,nullptr);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline_);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout_,0,1,&frame.set,0,nullptr);
    for(size_t j=0;j<frame.jobs.size();++j){vkCmdPushConstants(cmd,layout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(Push),&pushes[j]);vkCmdDispatch(cmd,1,1,1);}
    VkMemoryBarrier after{VK_STRUCTURE_TYPE_MEMORY_BARRIER};after.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;after.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&after,0,nullptr,0,nullptr);
}
}
