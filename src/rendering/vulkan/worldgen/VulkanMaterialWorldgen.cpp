#include "rendering/vulkan/worldgen/WorldgenParityAudit.h"
#include "rendering/vulkan/worldgen/VulkanMaterialWorldgen.h"
#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#include "world/generation/World_Generator.h"
#include "world/generation/Gpu_Village_Batch_Plan.h"
#include "world/generation/Structure_Pack.h"
#include "world/generation/Gpu_Tree_Overlay_Catalog.h"
#include "world/blocks/Block_Types.h"
#include "world/generation/Gpu_Fp32_Material.h"
#include "utils/configs/Config_World.h"
#include "utils/logging/Logger.h"
#include <filesystem>
#include <atomic>
#include <cstdlib>
#include <string_view>
#include <fstream>
#include <stdexcept>
#include <string>
#include <limits>
#include <cmath>
#include <cstdio>
#include <thread>
namespace OptiCraft::Vulkan {
namespace {
constexpr size_t voxels=Config::chunk_size*Config::chunk_size*Config::chunk_height;
static_assert(voxels==32768 && Config::chunk_size==32);
struct Push {int32_t x,z,count,minY,maxY;uint32_t ids[10];uint32_t certify;uint32_t seed;uint32_t algorithm;};
static_assert(sizeof(Push)==72);
// Unique across runtime recreation/backend switches; zero means no reuse.
uint64_t nextBaseTicket() noexcept {
    static std::atomic<uint64_t> serial{0};
    return ++serial;
}
}
void VulkanMaterialWorldgen::check(VkResult r,const char* msg) const {
    runtime_.observeResult(r);
    throwIfDeviceLost(r);
    if(r!=VK_SUCCESS)throw std::runtime_error(std::string(msg)+": "+std::to_string(r));
}
VkResult VulkanMaterialWorldgen::pollFence() const noexcept {
    if(runtime_.deviceLost())return VK_ERROR_DEVICE_LOST;
    const bool alreadyTimedOut=submissionFence_.timedOut();
    const auto result=submissionFence_.observe(runtime_.observeResult(vkGetFenceStatus(runtime_.device(),fence_)),
                                               VulkanSubmissionFence::Clock::now());
    if(result==VK_TIMEOUT && !alreadyTimedOut)
        std::fprintf(stderr,"[Vulkan] worldgen submission exceeded 10 s; rejecting output, retaining GPU resources\n");
    return result;
}
VkResult VulkanMaterialWorldgen::resetFenceForSubmit() noexcept {
    if(submissionFence_.pending())return VK_NOT_READY;
    return runtime_.observeResult(vkResetFences(runtime_.device(),1,&fence_));
}
void VulkanMaterialWorldgen::retireSubmission() noexcept {
    if(!submissionFence_.pending())return;
    auto nextLog=VulkanSubmissionFence::Clock::now()+std::chrono::seconds(2);
    // A logical cancellation or synthetic device-loss latch is NOT proof of
    // physical completion. Only the actual driver result can retire the fence.
    while(submissionFence_.pending()){
        const auto result=runtime_.observeResult(vkWaitForFences(runtime_.device(),1,&fence_,VK_TRUE,
                                                                VulkanSubmissionFence::retireSliceNs));
        const auto now=VulkanSubmissionFence::Clock::now();
        submissionFence_.observe(result,now);
        if(!submissionFence_.pending())break;
        if(now>=nextLog){
            std::fprintf(stderr,"[Vulkan] waiting to retire worldgen GPU resources (VkResult=%d); no unsafe destruction\n",int(result));
            nextLog=now+std::chrono::seconds(2);
        }
        // An unexpected driver error must not cause a hot spin or authorize frees.
        if(result!=VK_TIMEOUT)std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}
VulkanMaterialWorldgen::~VulkanMaterialWorldgen(){
    auto d=runtime_.device();
    if(baseRecording_.valid())baseRecording_.wait();
    retireSubmission();
    if(propagationPipeline_)vkDestroyPipeline(d,propagationPipeline_,nullptr);
    if(overlayPipeline_)vkDestroyPipeline(d,overlayPipeline_,nullptr);
    if(overlayPipelineLayout_)vkDestroyPipelineLayout(d,overlayPipelineLayout_,nullptr);
    if(overlayPool_)vkDestroyDescriptorPool(d,overlayPool_,nullptr);
    if(overlayLayout_)vkDestroyDescriptorSetLayout(d,overlayLayout_,nullptr);
    if(batchTimestamps_)vkDestroyQueryPool(d,batchTimestamps_,nullptr);
    if(timestamps_)vkDestroyQueryPool(d,timestamps_,nullptr);
    if(workTimeline_)vkDestroySemaphore(d,workTimeline_,nullptr);
    if(fence_)vkDestroyFence(d,fence_,nullptr);
    if(pool_)vkDestroyCommandPool(d,pool_,nullptr);
    if(pipeline_)vkDestroyPipeline(d,pipeline_,nullptr);
    if(pipelineLayout_)vkDestroyPipelineLayout(d,pipelineLayout_,nullptr);
    if(descriptors_)vkDestroyDescriptorPool(d,descriptors_,nullptr);
    if(layout_)vkDestroyDescriptorSetLayout(d,layout_,nullptr);
}
void VulkanMaterialWorldgen::initialize(const World_Generator& gen){
    auto d=runtime_.device();auto p=runtime_.physicalDevice();
    VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(p,&props);
    if(props.limits.maxPerStageDescriptorStorageBuffers<7 || props.limits.maxDescriptorSetStorageBuffers<7)
        throw std::runtime_error("insufficient worldgen SSBO bindings");
    Gpu_Noise_Tables tables;
    if(!gen.export_gpu_noise_tables(tables)||tables.nodes.empty())throw std::runtime_error("worldgen noise tables unavailable");
    // All Vulkan material shaders consume the same FP32 std430 ABI.
    std::array<Gpu_Fp32_Material::Gradient,2048> gradients32{};
    std::vector<Gpu_Fp32_Material::Node> nodes32;
    if(!Gpu_Fp32_Material::encode(tables,gradients32,nodes32))
        throw std::runtime_error("worldgen FP32 table conversion failed");
    const std::array<VkDeviceSize,7> sizes{
        sizeof(tables.permutation),sizeof(gradients32),
        nodes32.size()*sizeof(Gpu_Fp32_Material::Node),
        sizeof(tables.starts),
        1024*sizeof(Gpu_Fp32_Material::Column),
        (Gpu_Base_Region::levels_reserved+Gpu_Base_Region::words(9))*sizeof(uint32_t),
        (9*(voxels/2)+9)*sizeof(uint32_t)};
    std::array<VkDescriptorSetLayoutBinding,7> bindings{};
    for(uint32_t i=0;i<7;++i){
        if(sizes[i]>props.limits.maxStorageBufferRange)throw std::runtime_error("worldgen SSBO exceeds device limit");
        buffers_[i].create(p,d,sizes[i],VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|(i==6?(VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT):0u),VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
        bindings[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
    }
    buffers_[0].write(0,tables.permutation.data(),sizes[0]);
    buffers_[1].write(0,gradients32.data(),sizes[1]);
    buffers_[2].write(0,nodes32.data(),sizes[2]);
    buffers_[3].write(0,tables.starts.data(),sizes[3]);
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};li.bindingCount=7;li.pBindings=bindings.data();check(vkCreateDescriptorSetLayout(d,&li,nullptr,&layout_),"worldgen descriptor layout");
    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,7};VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pi.maxSets=1;pi.poolSizeCount=1;pi.pPoolSizes=&ps;check(vkCreateDescriptorPool(d,&pi,nullptr,&descriptors_),"worldgen pool");
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};ai.descriptorPool=descriptors_;ai.descriptorSetCount=1;ai.pSetLayouts=&layout_;check(vkAllocateDescriptorSets(d,&ai,&set_),"worldgen descriptor set");
    std::array<VkDescriptorBufferInfo,7> info{};std::array<VkWriteDescriptorSet,7> writes{};
    for(uint32_t i=0;i<7;++i){info[i]={buffers_[i].buffer(),0,sizes[i]};writes[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};writes[i].dstSet=set_;writes[i].dstBinding=i;writes[i].descriptorCount=1;writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[i].pBufferInfo=&info[i];}
    vkUpdateDescriptorSets(d,7,writes.data(),0,nullptr);
    VkPushConstantRange pc{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(Push)};VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&layout_;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&pc;check(vkCreatePipelineLayout(d,&pl,nullptr,&pipelineLayout_),"worldgen pipeline layout");
    const char* materialName="worldgen_material.comp.spv";
    std::filesystem::path path=std::filesystem::path("assets/vulkan_shaders")/materialName;
#ifdef OPTICRAFT_VULKAN_SHADER_DIR
    if(!std::filesystem::exists(path))path=std::filesystem::path(OPTICRAFT_VULKAN_SHADER_DIR)/materialName;
#endif
    std::ifstream in(path,std::ios::binary|std::ios::ate);auto len=in.tellg();if(!in||len<=0||static_cast<size_t>(len)%4)throw std::runtime_error("worldgen SPIR-V missing");
    std::vector<uint32_t> spv(static_cast<size_t>(len)/4);in.seekg(0);if(!in.read(reinterpret_cast<char*>(spv.data()),static_cast<std::streamsize>(len)))throw std::runtime_error("worldgen SPIR-V read failed");
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=spv.size()*4;sm.pCode=spv.data();VkShaderModule module=VK_NULL_HANDLE;check(vkCreateShaderModule(d,&sm,nullptr,&module),"worldgen shader");
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};ci.layout=pipelineLayout_;ci.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};ci.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;ci.stage.module=module;ci.stage.pName="main";auto result=vkCreateComputePipelines(d,VK_NULL_HANDLE,1,&ci,nullptr,&pipeline_);vkDestroyShaderModule(d,module,nullptr);check(result,"worldgen compute pipeline");
    initialize_commands();
    LOG_INFO("Vulkan worldgen: unified FP32 material stage initialized");
}
void VulkanMaterialWorldgen::initialize_commands(){
    if(pool_){
        if(!cmd_||!fence_)throw std::runtime_error("incomplete worldgen command resources");
        return;
    }
    auto d=runtime_.device();auto p=runtime_.physicalDevice();
    VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(p,&props);
    VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};cp.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;cp.queueFamilyIndex=runtime_.graphicsQueueFamily();check(vkCreateCommandPool(d,&cp,nullptr,&pool_),"worldgen command pool");
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=pool_;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;check(vkAllocateCommandBuffers(d,&ca,&cmd_),"worldgen command buffer");
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};check(vkCreateFence(d,&fi,nullptr,&fence_),"worldgen fence");
    if(runtime_.separateWorldgenQueue()){
        VkSemaphoreTypeCreateInfo type{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};type.semaphoreType=VK_SEMAPHORE_TYPE_TIMELINE;
        VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};info.pNext=&type;
        check(vkCreateSemaphore(d,&info,nullptr,&workTimeline_),"worldgen timeline semaphore");
    }
    uint32_t n=0;vkGetPhysicalDeviceQueueFamilyProperties(p,&n,nullptr);std::vector<VkQueueFamilyProperties> families(n);vkGetPhysicalDeviceQueueFamilyProperties(p,&n,families.data());timestampBits_=families.at(runtime_.graphicsQueueFamily()).timestampValidBits;timestampNs_=props.limits.timestampPeriod;
    if(timestampBits_&&props.limits.timestampComputeAndGraphics){VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};qi.queryType=VK_QUERY_TYPE_TIMESTAMP;qi.queryCount=2;check(vkCreateQueryPool(d,&qi,nullptr,&timestamps_),"worldgen timestamps");
        // Two tiny primary buffers bracket each actual submission, rather than
        // measuring frame-poll latency (which makes a 60 Hz frame look like 16 ms of compute).
        if(runtime_.observeResult(vkCreateQueryPool(d,&qi,nullptr,&batchTimestamps_))==VK_SUCCESS){
            ca.commandBufferCount=2;
            if(runtime_.observeResult(vkAllocateCommandBuffers(d,&ca,batchTimingCommands_.data()))!=VK_SUCCESS){vkDestroyQueryPool(d,batchTimestamps_,nullptr);batchTimestamps_=VK_NULL_HANDLE;}
        }else batchTimestamps_=VK_NULL_HANDLE;
    }
}
bool VulkanMaterialWorldgen::start(const World_Generator& gen,int x,int z,const std::array<Gpu_Material_Column,1024>& columns,const std::vector<int>& ys, const Gpu_Base_Region& region){
    if(recordingPending())return false;
    return start_impl(gen,x,z,columns,ys,region,false);
}
bool VulkanMaterialWorldgen::start_base_certificate(const World_Generator& gen,int x,int z,const std::array<Gpu_Material_Column,1024>& columns,const std::vector<int>& ys,const Gpu_Base_Region& region,const Gpu_Cave_Dispatch::Packet* cave,bool cpuPreparedRegion){
    if(recordingPending()||region.data.empty()||ys.empty()||ys.size()>9)return false;
    for(size_t i=0;i<ys.size();++i)
        for(size_t j=0;j<i;++j)if(ys[i]==ys[j])return false;
    return start_impl(gen,x,z,columns,ys,region,true,cave,cpuPreparedRegion);
}
bool VulkanMaterialWorldgen::start_base_certificate_async(std::shared_ptr<const World_Generator> gen,int x,int z,const std::array<Gpu_Material_Column,1024>& columns,const std::vector<int>& ys,const Gpu_Base_Region& region,const Gpu_Cave_Dispatch::Packet* cave,bool cpuPreparedRegion){
    if(runtime_.deviceLost() || !gen || !cpuPreparedRegion || recordingPending() || disabled_ || submitted_ || region.data.empty() || ys.empty() || ys.size()>9)return false;
    for(size_t i=0;i<ys.size();++i)
        for(size_t j=0;j<i;++j)if(ys[i]==ys[j])return false;
    auto caveCopy=cave?std::make_shared<Gpu_Cave_Dispatch::Packet>(*cave):nullptr;
    baseRecording_=std::async(std::launch::async,[this,gen=std::move(gen),x,z,columns,ys,region,caveCopy,cpuPreparedRegion]{
        // Do not access the owner's future from its own worker.
        return start_impl(*gen,x,z,columns,ys,region,true,caveCopy.get(),cpuPreparedRegion);
    });
    return true;
}
VkResult VulkanMaterialWorldgen::submitWork(VkQueue queue,uint32_t count,const VkCommandBuffer* commands){
    if(runtime_.deviceLost())return VK_ERROR_DEVICE_LOST;
    if(submissionFence_.pending())return VK_NOT_READY;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=count;submit.pCommandBuffers=commands;
    VkTimelineSemaphoreSubmitInfo timeline{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
    const uint64_t previous=workTimelineValue_,next=previous+1;
    const VkPipelineStageFlags stages=VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    if(workTimeline_){
        if(previous){timeline.waitSemaphoreValueCount=1;timeline.pWaitSemaphoreValues=&previous;submit.waitSemaphoreCount=1;submit.pWaitSemaphores=&workTimeline_;submit.pWaitDstStageMask=&stages;}
        timeline.signalSemaphoreValueCount=1;timeline.pSignalSemaphoreValues=&next;
        submit.signalSemaphoreCount=1;submit.pSignalSemaphores=&workTimeline_;submit.pNext=&timeline;
    }
    const auto result=runtime_.observeResult(vkQueueSubmit(queue,1,&submit,fence_));
    if(result==VK_SUCCESS){
        submissionFence_.submitted(VulkanSubmissionFence::Clock::now());
        if(workTimeline_)workTimelineValue_=next;
    }
    return result;
}
VkResult VulkanMaterialWorldgen::pumpBaseSubmission(){
    if(runtime_.deviceLost())return VK_ERROR_DEVICE_LOST;
    if(!basePending_)return pollFence();
    baseSliceBudget_.setRenderingLoad(frameGpuMs_,baseWorkGrant_);
    auto d=runtime_.device();
    const size_t total=regionalSegments_.size()+1;
    if(baseInFlight_){
        const auto status=pollFence();
        if(status!=VK_SUCCESS)return status;
        baseInFlight_=false;
        if(baseNext_<=segmentPolicies_.size()){
            const auto policy=segmentPolicies_[baseNext_-1];
            if(policy.plan){probePlan_=regional_.readProbePlan();probePlanReady_=true;}
            if(policy.flood>=0){const auto progress=regional_.readFloodProgress();floodFinished_[policy.flood]=progress[0]!=0 || progress[1]!=0;}
        }
        const double observedPollMs=std::chrono::duration<double,std::milli>(
            std::chrono::steady_clock::now()-baseBatchStarted_).count();
        double measuredGpuMs=std::numeric_limits<double>::quiet_NaN();
        uint64_t ticks[2]{};
        if(batchTimestamps_ && runtime_.observeResult(vkGetQueryPoolResults(d,batchTimestamps_,0,2,sizeof(ticks),ticks,
                                      sizeof(uint64_t),VK_QUERY_RESULT_64_BIT))==VK_SUCCESS){
            const uint64_t mask=timestampBits_==64?UINT64_MAX:((uint64_t(1)<<timestampBits_)-1);
            measuredGpuMs=double((ticks[1]-ticks[0])&mask)*timestampNs_/1e6;
        }
        if(runtime_.deviceLost())return VK_ERROR_DEVICE_LOST;
        // A fence may have signalled many frames before the owner polls it.
        // Never mistake that CPU delay for time spent by the GPU.
        baseSliceBudget_.completed(baseBatchStarted_,measuredGpuMs,baseInFlightSegments_);
        ++baseSubmitCount_;
        if(std::isfinite(measuredGpuMs) && measuredGpuMs>0.0){
            baseMeasuredGpuMs_+=measuredGpuMs;
            ++baseMeasuredBatches_;
        }
        const auto now=std::chrono::steady_clock::now();
        if(now>=nextProgressLog_){
            LOG_INFO("Vulkan base progress: "+std::to_string(baseNext_)+"/"+std::to_string(total)+
                " segments (skipped "+std::to_string(skippedSegments_)+"), gpu batch "+
                (std::isfinite(measuredGpuMs)?std::to_string(measuredGpuMs):std::string("unavailable"))+
                " ms, CPU poll "+std::to_string(observedPollMs)+" ms, submits "+
                std::to_string(baseSubmitCount_)+", last segments "+
                std::to_string(baseInFlightSegments_)+" next limit "+
                std::to_string(baseSliceBudget_.batchLimit())+" est/segment "+
                std::to_string(baseSliceBudget_.estimatedSegmentGpuMs())+" ms");
            nextProgressLog_=now+std::chrono::seconds(2);
        }
        if(std::getenv("OPTICRAFT_GPU_WORLDGEN_TIMING") && std::isfinite(measuredGpuMs) && measuredGpuMs>8.0)
            LOG_INFO("Vulkan worldgen slow GPU batch ms="+std::to_string(measuredGpuMs)+
                " segment="+std::to_string(baseNext_-1));
        if(baseNext_==total){
            basePending_=false;
            if(std::getenv("OPTICRAFT_GPU_WORLDGEN_TIMING") || (baseCompletedLogCounter_++ & 31u)==0u)
                LOG_INFO("Vulkan base complete (column sample): submitted batches="+std::to_string(baseSubmitCount_)+
                    " measured_gpu_ms="+std::to_string(baseMeasuredGpuMs_)+
                    " timed_batches="+std::to_string(baseMeasuredBatches_)+
                    " skipped inert segments="+std::to_string(skippedSegments_));
            return VK_SUCCESS;
        }
    }
    const auto sliceNow=std::chrono::steady_clock::now();
    if(!baseSliceBudget_.maySubmit(sliceNow))return VK_NOT_READY;
    const bool forcedSlice=baseSliceBudget_.forced(sliceNow);
    // Skip only segments proved inert by the GPU-produced indirect plan or
    // by the shader's own done/error condition. Preserve all probe/resolve work.
    bool needsNeighbor=false;
    if(probePlanReady_)for(size_t i=0;i<9;++i)if(i!=4 && probePlan_[i*9])needsNeighbor=true;
    while(baseNext_<segmentPolicies_.size()){
        const auto policy=segmentPolicies_[baseNext_];
        if((policy.neighborCopy && probePlanReady_ && !needsNeighbor) ||
           (policy.region>=0 && probePlanReady_ && probePlan_[size_t(policy.region)*9]==0) ||
           (policy.flood>=0 && floodFinished_[policy.flood])){++baseNext_;++skippedSegments_;}
        else break;
    }
    // At most one fenced batch outstanding, and one submit per pump.
    std::array<VkCommandBuffer,ResumableWorldgenBudget::maxBatchSegments+2> buffers{};
    size_t count=std::min(baseSliceBudget_.batchLimit(),total-baseNext_);
    if(forcedSlice)count=1;
    // Do not batch across policy boundaries: each readback must be fenced
    // before the subsequent optional/flood region is considered.
    if(baseNext_<segmentPolicies_.size()){
        const auto first=segmentPolicies_[baseNext_];
        if(first.plan)count=1;
        else for(size_t i=1;i<count;++i){
            if(baseNext_+i>=segmentPolicies_.size()){count=i;break;}
            const auto next=segmentPolicies_[baseNext_+i];
            if(next.plan || next.region!=first.region || next.flood!=first.flood || next.neighborCopy!=first.neighborCopy){count=i;break;}
        }
    }
    uint32_t submittedCount=0;
    if(batchTimestamps_){
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        for(uint32_t i=0;i<2;++i){
            auto timing=batchTimingCommands_[i];check(vkResetCommandBuffer(timing,0),"worldgen timing reset");check(vkBeginCommandBuffer(timing,&begin),"worldgen timing begin");
            if(!i)vkCmdResetQueryPool(timing,batchTimestamps_,0,2);
            vkCmdWriteTimestamp(timing,i?VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT:VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,batchTimestamps_,i);
            check(vkEndCommandBuffer(timing),"worldgen timing end");
        }
        buffers[submittedCount++]=batchTimingCommands_[0];
    }
    for(size_t i=0;i<count;++i){const size_t index=baseNext_+i;buffers[submittedCount++]=index<regionalSegments_.size()?regionalSegments_[index]:cmd_;}
    if(batchTimestamps_)buffers[submittedCount++]=batchTimingCommands_[1];
    auto result=resetFenceForSubmit();if(result!=VK_SUCCESS)return result;
    result=submitWork(runtime_.worldgenQueue(),submittedCount,buffers.data());
    if(result!=VK_SUCCESS)return result;
    baseNext_+=count;baseInFlight_=true;baseInFlightSegments_=count;baseBatchStarted_=std::chrono::steady_clock::now();
    baseSliceBudget_.dispatched(baseBatchStarted_,forcedSlice);
    return VK_NOT_READY;
}
bool VulkanMaterialWorldgen::start_impl(const World_Generator& gen,int x,int z,const std::array<Gpu_Material_Column,1024>& columns,const std::vector<int>& ys,const Gpu_Base_Region& region,bool certify,const Gpu_Cave_Dispatch::Packet* cave,bool cpuPreparedRegion){
    if(runtime_.deviceLost()||disabled_||submitted_||villagePreviewSubmitted_||ys.empty()||ys.size()>9)return false;
    overlayCount_=0; overlaySky_=false; overlaySeeds_=false; overlayPropagated_=false;
    const bool base = !region.data.empty();
    if(base && region.data.size()!=Gpu_Base_Region::words(ys.size()))return false;
    for(const auto& c:columns) if(bool(c.padding & Gpu_Base_Region::enabled)!=base)return false;
    // No overlay submission may be active here (submitted_ guard above).
    // Retire the old native page only after its last consumer fence drained.
    if(nativeColumn_.busy())nativeColumn_.retire();
    regional_.retire();autonomousBase_=false;specializedBase_=false;
    nativeBase_=false;
    baseTicket_=0; // a new dispatch may overwrite the retained material output
    baseMode_=base;
    certifiedLevels_={};certifying_=false;fixedVersionCertified_=false;
    try{
        if(!pipeline_)initialize(gen);
        if(!regionalSegments_.empty()){
            const auto end=std::unique(regionalSegments_.begin(),regionalSegments_.end());
            vkFreeCommandBuffers(runtime_.device(),pool_,uint32_t(end-regionalSegments_.begin()),regionalSegments_.data());
            regionalSegments_.clear();segmentPolicies_.clear();
        }
        {
            std::array<Gpu_Fp32_Material::Column,1024> compact{};
            if(!Gpu_Fp32_Material::safeOrigin(x,z) ||
               !Gpu_Fp32_Material::encode(columns,compact))return false;
            buffers_[4].write(0,compact.data(),sizeof(compact));
        }
        buffers_[5].write(0,ys.data(),ys.size()*sizeof(int));
        if(base)buffers_[5].write(Gpu_Base_Region::levels_reserved*sizeof(uint32_t),region.data.data(),region.data.size()*sizeof(uint32_t));
        Push push{x,z,static_cast<int32_t>(ys.size()),Config::world_min_y,Config::world_max_y,{uint32_t(Block_Types::Stone),uint32_t(Block_Types::Deep_Stone),uint32_t(Block_Types::Rare_Mineral),uint32_t(Block_Types::Diamond_Ore),uint32_t(Block_Types::Gold_Ore),uint32_t(Block_Types::Copper_Ore),uint32_t(Block_Types::Lapis_Ore),uint32_t(Block_Types::Coal_Ore),uint32_t(Block_Types::Iron_Ore),uint32_t(Block_Types::Mossy_Stone)},uint32_t(certify),gen.get_seed(),gen.get_generation_algorithm()};
        if(certify){
            for(size_t i=0;i<ys.size();++i)certifiedLevels_[i]={0,uint32_t(i),x,ys[i],z};
        }
        auto d=runtime_.device();check(vkResetCommandBuffer(cmd_,0),"worldgen reset command");VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};bi.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;check(vkBeginCommandBuffer(cmd_,&bi),"worldgen begin");
        if(timestamps_){vkCmdResetQueryPool(cmd_,timestamps_,0,2);vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,timestamps_,0);}
        autonomousBase_=certify && !cpuPreparedRegion && gen.autonomous_base_supported(ys);
        if(autonomousBase_){
            if(!recordAutonomousBase(gen,x,z,ys,push.ids))throw std::runtime_error("Autonomous base recording failed");
            nativeBase_=true;
        }else nativeBase_=certify && gen.get_generation_algorithm()!=2 && gen.get_generation_algorithm()!=4 &&
                    recordPreparedBase(gen,x,z,ys,push.ids,cave);
        if(nativeBase_){
            // The CPU oracle always checks the SAME bytes that Overlay will
            // consume. Native device-local output is copied to the stable
            // host-visible material page before the fence; no stale Base data.
            const auto source=nativeColumn_.result();
            const VkDeviceSize bytes=VkDeviceSize(ys.size())*(voxels/2)*sizeof(uint32_t);
            if(!source.buffer||source.bytes<bytes)throw std::runtime_error("native FP32 output size");
            VkMemoryBarrier toTransfer{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            toTransfer.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
            toTransfer.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&toTransfer,0,nullptr,0,nullptr);
            VkBufferCopy copy{0,0,bytes};
            vkCmdCopyBuffer(cmd_,source.buffer,buffers_[6].buffer(),1,&copy);
            VkMemoryBarrier toHost{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            toHost.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            toHost.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_HOST_BIT,0,1,&toHost,0,nullptr,0,nullptr);
        }
        if(!nativeBase_){
            if(certify){
                // Only the legacy path needs a host certificate clear. Native
                // clears its own device-local certificate via vkCmdFillBuffer.
                const std::array<uint32_t,9> zero{};
                buffers_[6].write(ys.size()*(voxels/2)*4,zero.data(),ys.size()*4);
            }
            // Legacy material kernel: each dispatch starts at its ORIGINAL
            // global invocation index. A bounded primary command buffer ends
            // after 128 workgroups (8192 voxels). Fence boundaries preserve
            // shader coordinates and the final output bit-for-bit.
            constexpr uint32_t groupsPerSlice=128u;
            const uint32_t groups=static_cast<uint32_t>((ys.size()*voxels+63)/64);
            const uint32_t budgetedGroups=certify?groupsPerSlice:groups;
            for(uint32_t first=0;first<groups;first+=budgetedGroups){
                vkCmdBindPipeline(cmd_,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline_);
                vkCmdBindDescriptorSets(cmd_,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout_,0,1,&set_,0,nullptr);
                vkCmdPushConstants(cmd_,pipelineLayout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(push),&push);
                vkCmdDispatchBase(cmd_,first,0,0,std::min(budgetedGroups,groups-first),1,1);
                if(first+budgetedGroups<groups)cmd_=submitMaterialSlice(cmd_);
            }
            VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,nullptr,0,nullptr);
        }
        if(timestamps_)vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,timestamps_,1);
        check(vkEndCommandBuffer(cmd_),"worldgen end");started_=std::chrono::steady_clock::now();
        if(certify){
            basePending_=true;baseInFlight_=false;baseNext_=0;baseBudgetInitialized_=false;nextProgressLog_={};probePlanReady_=false;floodFinished_.fill(false);skippedSegments_=0;
            baseSubmitCount_=baseMeasuredBatches_=0;baseMeasuredGpuMs_=0.0;
            if(std::getenv("OPTICRAFT_GPU_WORLDGEN_TIMING") || (baseRecordedLogCounter_++ & 31u)==0u)
                LOG_INFO("Vulkan base recorded (column sample): "+std::to_string(regionalSegments_.size()+1)+
                    " bounded segments, mode="+(cpuPreparedRegion?"CPU-regional / GPU-voxel":"autonomous GPU"));
        }else{
            check(resetFenceForSubmit(),"worldgen reset fence");VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.commandBufferCount=1;si.pCommandBuffers=&cmd_;
            check(submitWork(runtime_.graphicsQueue(),si.commandBufferCount,si.pCommandBuffers),"worldgen submit");
        }
        // Record -> queue submit -> fence: only successful submissions may
        // change a village tile from Reserved to Uploading.
        if(nativeBase_)nativeColumn_.submitVillageTile();
        submitted_=true;count_=ys.size();certifying_=certify;fixedVersionCertified_=certify && (gen.get_generation_algorithm()==2 || gen.get_generation_algorithm()==4);return true;
    }catch(const std::exception& e){
        // A failure can occur even after submission. The fence lifetime remains
        // tracked independently until the driver proves retirement.
        // Do not publish a partial material result; the CPU fallback owns the chunk.
        LOG_WARN(std::string("Vulkan worldgen CPU fallback: ")+e.what());disabled_=true;return false;}
}
VkCommandBuffer VulkanMaterialWorldgen::submitRegionalSegment(VkCommandBuffer current){
    auto device=runtime_.device();
    // Allocate before submitting so allocation refusal leaves no untracked job.
    VkCommandBuffer next{};VkCommandBufferAllocateInfo allocation{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    allocation.commandPool=pool_;allocation.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;allocation.commandBufferCount=1;
    check(vkAllocateCommandBuffers(device,&allocation,&next),"worldgen segment allocation");
    const auto policy=regional_.segmentPolicy();
    for(uint32_t i=0;i<policy.repeats;++i){regionalSegments_.push_back(current);segmentPolicies_.push_back(policy);}
    check(vkEndCommandBuffer(current),"worldgen segment end");
    // Retain the closed command buffer for budgeted submission.
    cmd_=next;VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};begin.flags=VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT;
    check(vkBeginCommandBuffer(next,&begin),"worldgen segment begin");
    return next;
}
VkCommandBuffer VulkanMaterialWorldgen::submitMaterialSlice(VkCommandBuffer current){
    auto device=runtime_.device();
    VkCommandBuffer next{};
    VkCommandBufferAllocateInfo allocation{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    allocation.commandPool=pool_;
    allocation.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocation.commandBufferCount=1;
    check(vkAllocateCommandBuffers(device,&allocation,&next),"worldgen material slice allocation");
    // The material slices are independent; do not inherit conditional regional
    // flood/probe policies. Never reissue a finished slice on resume.
    regionalSegments_.push_back(current);
    segmentPolicies_.push_back({});
    check(vkEndCommandBuffer(current),"worldgen material slice end");
    cmd_=next;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(next,&begin),"worldgen material slice begin");
    return next;
}
bool VulkanMaterialWorldgen::recordAutonomousBase(const World_Generator& gen,int x,int z,std::span<const int32_t> levels,std::span<const uint32_t,10> ids){
    std::filesystem::path dir="assets/vulkan_shaders";
#ifdef OPTICRAFT_VULKAN_SHADER_DIR
    if(!std::filesystem::exists(dir/"worldgen_material.comp.spv"))dir=OPTICRAFT_VULKAN_SHADER_DIR;
#endif
    if(!nativeInitialized_){nativeColumn_.initialize(runtime_.physicalDevice(),runtime_.device(),dir);nativeInitialized_=true;}
    if(gen.get_dimension().terrain!=Terrain_Mode::Noise){
        Gpu_Dimension_Data data;if(!gen.export_gpu_dimension_tables(data))return false;
        specializedBase_=true;
        return nativeColumn_.recordDimension(cmd_,dir,data,x,z,levels,gen.get_dimension(),gen.get_seed());
    }
    if(!regionalInitialized_){
        auto climate=std::make_unique<Gpu_Climate_Tables>();Gpu_Noise_Tables cave;Gpu_Cave_Dispatch::Tables cave2D;
        if(!gen.export_gpu_climate_tables(*climate)||!gen.export_gpu_cave_seed_tables(cave,cave2D))return false;
        regional_.initialize(runtime_.physicalDevice(),runtime_.device(),dir,*climate,cave,cave2D);regionalInitialized_=true;
    }
    regional_.configure(gen.get_dimension(),uint32_t(gen.get_biome()));
    regional_.enableSegmentPolicies();
    regional_.enableReusableFloodSegments();
    regional_.setSubmissionBoundary([this](VkCommandBuffer current){return submitRegionalSegment(current);});
    const auto [first,last]=std::minmax_element(levels.begin(),levels.end());regional_.setDecorationInterval(*first*32,*last*32+31);
    auto region=[](int c){int q=c/8;return (q-(c<0&&c%8!=0?1:0))*256;};
    if(!regional_.record(cmd_,region(x),region(z),x*32,z*32,gen.get_seed(),63,Config::world_min_y,Config::world_max_y,gen.get_seed()))return false;
    using R=VulkanColumnMaterialRuntime;R::Sources sources{};
    const R::Resource resources[]{R::Resource::OrePermutation,R::Resource::OreGradients,R::Resource::OreLattice,R::Resource::OreOctants};
    for(size_t i=0;i<4;++i)sources[size_t(resources[i])]={buffers_[i].buffer(),0,buffers_[i].size(),buffers_[i].size()};
    std::array<uint32_t,10> blocks;std::copy(ids.begin(),ids.end(),blocks.begin());
    if(worldgenParityAuditEnabled())LOG_INFO("Worldgen autonomous GPU dispatch column="+std::to_string(x)+","+std::to_string(z)+" levels="+std::to_string(levels.size()));
    return regional_.recordBase(cmd_,nativeColumn_,levels,blocks,uint32_t(Block_Types::Water),uint32_t(Block_Types::Mantle_Stone),buffers_[2].size()/sizeof(Gpu_Fp32_Material::Node),sources);
}

bool VulkanMaterialWorldgen::recordPreparedBase(const World_Generator& gen,int x,int z,std::span<const int32_t> levels,
                                                std::span<const uint32_t,10> ids,const Gpu_Cave_Dispatch::Packet* cave){
    // Unified FP32 native path; unsupported passes fall back to prepared inputs.
    if(nativeUnavailable_)return false;
    try {
        if(!nativeInitialized_){
            std::filesystem::path dir="assets/vulkan_shaders";
#ifdef OPTICRAFT_VULKAN_SHADER_DIR
            if(!std::filesystem::exists(dir/"worldgen_material.comp.spv"))dir=OPTICRAFT_VULKAN_SHADER_DIR;
#endif
            nativeColumn_.initialize(runtime_.physicalDevice(),runtime_.device(),dir);
            nativeInitialized_=true;
        }
        using R=VulkanColumnMaterialRuntime;using Resource=R::Resource;
        R::Sources sources{};
        auto bind=[&](Resource r,size_t i,VkDeviceSize bytes){
            sources[size_t(r)]={buffers_[i].buffer(),0,bytes,buffers_[i].size()};
        };
        bind(Resource::OrePermutation,0,buffers_[0].size());
        bind(Resource::OreGradients,1,buffers_[1].size());
        bind(Resource::OreLattice,2,buffers_[2].size());
        bind(Resource::OreOctants,3,buffers_[3].size());
        bind(Resource::Columns,4,1024*sizeof(Gpu_Fp32_Material::Column));
        bind(Resource::InputWords,5,(Gpu_Base_Region::levels_reserved+Gpu_Base_Region::words(levels.size()))*4);
        // Climate is a separately optional producer. Failure before recording
        // must not disable the established Base-only device-local path.
        if(!climateUnavailable_){
            try{
                Gpu_Layer_Dispatch::Push layer{};
                if(gen.export_gpu_layer_push(x,z,layer)){
                    if(!climateInitialized_){
                        Gpu_Climate_Tables tables;
                        if(!gen.export_gpu_climate_tables(tables))throw std::runtime_error("Climate tables unavailable");
                        std::filesystem::path dir="assets/vulkan_shaders";
#ifdef OPTICRAFT_VULKAN_SHADER_DIR
                        if(!std::filesystem::exists(dir/"worldgen_material.comp.spv"))dir=OPTICRAFT_VULKAN_SHADER_DIR;
#endif
                        nativeColumn_.initializeClimate(tables,dir);climateInitialized_=true;
                    }
                    if(cave&&!caveUnavailable_&&!caveInitialized_){
                        try {
                            std::filesystem::path dir="assets/vulkan_shaders";
#ifdef OPTICRAFT_VULKAN_SHADER_DIR
                            if(!std::filesystem::exists(dir/"worldgen_material.comp.spv"))dir=OPTICRAFT_VULKAN_SHADER_DIR;
#endif
                            nativeColumn_.initializeCave(dir);caveInitialized_=true;
                        }catch(const std::exception& e){caveUnavailable_=true;LOG_WARN(std::string("Vulkan cave fallback: ")+e.what());}
                    }
                    const auto* caveSource=caveInitialized_&&!caveUnavailable_?cave:nullptr;
                    if(!riverUnavailable_){
                        try {
                            using D=Gpu_River_Dispatch;
                            // CPU preparation has already touched the region. Never
                            // start a new priority-flood on the render thread.
                            auto packet=gen.gpu_compact_river_region(D::region_of_chunk(x),D::region_of_chunk(z),true);
                            if(packet){
                                std::filesystem::path dir="assets/vulkan_shaders";
#ifdef OPTICRAFT_VULKAN_SHADER_DIR
                                if(!std::filesystem::exists(dir/"worldgen_material.comp.spv"))dir=OPTICRAFT_VULKAN_SHADER_DIR;
#endif
                                if(!riverInitialized_){
                                    nativeColumn_.initializeRiver(dir);riverInitialized_=true;
                                }
                                // Optional Stage166 atlas producer, enabled by default.
                                // Unavailable SPIR-V/device limits must NOT
                                // disable the existing river worldgen path.
                                if(!villageTileUnavailable_&&!villageTileInitialized_){
                                    try{nativeColumn_.initializeVillageTiles(dir);villageTileInitialized_=true;}
                                    catch(const std::exception& e){villageTileUnavailable_=true;LOG_WARN(std::string("Vulkan village tile bridge unavailable: ")+e.what());}
                                }
                                if(nativeColumn_.recordClimateRiverPrepared(cmd_,x,z,levels,Config::world_min_y,Config::world_max_y,ids,
                                      buffers_[2].size()/sizeof(Gpu_Fp32_Material::Node),sources,layer,std::move(packet),caveSource))return true;
                            }
                        }catch(const std::exception& e){riverUnavailable_=true;LOG_WARN(std::string("Vulkan river fallback: ")+e.what());}
                    }
                    if(nativeColumn_.recordClimatePrepared(cmd_,x,z,levels,Config::world_min_y,Config::world_max_y,ids,
                           buffers_[2].size()/sizeof(Gpu_Fp32_Material::Node),sources,layer,caveSource))return true;
                }
            }catch(const std::exception& e){climateUnavailable_=true;LOG_WARN(std::string("Vulkan climate fallback: ")+e.what());}
        }
        return nativeColumn_.recordPrepared(cmd_,x,z,levels,Config::world_min_y,Config::world_max_y,ids,
                                            buffers_[2].size()/sizeof(Gpu_Fp32_Material::Node),sources);
    }catch(const std::exception& e){
        // All throwing resource creation happens before any native commands.
        // A failing queue submission is handled by start_impl, never retried.
        nativeColumn_.shutdown();nativeInitialized_=false;nativeUnavailable_=true;
        LOG_WARN(std::string("Vulkan native column fallback: ")+e.what());return false;
    }
}
bool VulkanMaterialWorldgen::start_village_near(const World_Generator& generator,int32_t chunkX,int32_t chunkZ){
    const auto batch=Gpu_Village_Batch_Plan::near_chunk(chunkX,chunkZ,generator.get_seed(),
                                                        World_Generator::sea_level());
    return !batch.view().empty() && start_village_batch(batch.view());
}
bool VulkanMaterialWorldgen::start_village_batch(std::span<const Gpu_Village_Sites::Cell> cells){
    if(recordingPending() || runtime_.deviceLost() || disabled_ || submitted_ || villageBatchSubmitted_ || villagePreviewSubmitted_ || !nativeInitialized_ ||
       !nativeColumn_.villageExecutionReady() || nativeColumn_.villageTileCount()==0 ||
       cells.empty() || cells.size()>VulkanVillageExecutionRuntime::batch_capacity)return false;
    Gpu_Village_Sites::Push checkPush{};
    if(!Gpu_Village_Sites::prepare(cells,0,checkPush))return false;
    // Previous Base/Overlay fences have been polled before submitted_ becomes
    // false. Retiring its scratch result is safe only when the caller no longer
    // leases any associated certified snapshot.
    if(nativeColumn_.busy())nativeColumn_.retire();
    auto d=runtime_.device();
    bool reader=false,queueSubmitted=false;
    try{
        initialize_commands();
        check(vkResetCommandBuffer(cmd_,0),"village reset command buffer");
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(cmd_,&bi),"village begin command buffer");
        const auto view=nativeColumn_.beginVillageTileRead(cmd_);
        if(!view)return false;
        reader=true;
        if(!nativeColumn_.recordVillageBatch(cmd_,*view,cells)){
            nativeColumn_.cancelVillageTileRead();return false;
        }
        check(vkEndCommandBuffer(cmd_),"village end command buffer");
        check(resetFenceForSubmit(),"village reset fence");
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount=1;si.pCommandBuffers=&cmd_;
        check(submitWork(runtime_.graphicsQueue(),si.commandBufferCount,si.pCommandBuffers),"village submit");
        queueSubmitted=true;
        submitted_=true;
        if(!nativeColumn_.submitVillageTileRead()){
            // Exact queue submission succeeded; defer all resource destruction
            // until the known fence signals, even if the lease API rejects.
            disabled_=true;return false;
        }
        villageBatchSubmitted_=true;
        return true;
    }catch(const std::exception& e){
        if(reader&&!queueSubmitted)nativeColumn_.cancelVillageTileRead();
        if(queueSubmitted){submitted_=true;disabled_=true;}
        LOG_WARN(std::string("Vulkan village scheduler unavailable: ")+e.what());
        return false;
    }
}
VulkanMaterialWorldgen::SnapshotPoll VulkanMaterialWorldgen::poll_village_batch(
        VulkanVillageExecutionRuntime::Certificate& certificate){
    if(recordingPending())return SnapshotPoll::Idle;
    if(!villageBatchSubmitted_)return SnapshotPoll::Idle;
    if(disabled_||!submitted_)return SnapshotPoll::Failed;
    auto result=pollFence();
    if(result==VK_NOT_READY)return SnapshotPoll::Pending;
    if(result!=VK_SUCCESS){disabled_=true;return SnapshotPoll::Failed;}
    // This fence corresponds to the reader epoch recorded in start_village_batch.
    submitted_=false;villageBatchSubmitted_=false;
    if(!nativeColumn_.completeVillageTileRead())return SnapshotPoll::Failed;
    certificate=nativeColumn_.villageBatchCertificate();
    return certificate.valid?SnapshotPoll::Ready:SnapshotPoll::Failed;
}

bool VulkanMaterialWorldgen::start_village_overlay_preview(
        const std::shared_ptr<OverlaySnapshot>& authoritative,
        int32_t x,int32_t y,int32_t z,
        const Gpu_Village_Parity_Reference::Reference* cpuExpected){
    // Only a completed and matching Stage170 certificate may be rasterized.
    // Keep the old buffer leased throughout queue submission and readback.
    if(recordingPending()||runtime_.deviceLost()||disabled_||submitted_||villageBatchSubmitted_||villagePreviewSubmitted_||
       !authoritative||!authoritative->ready||!authoritative->ticket||
       authoritative->device!=runtime_.device()||
       authoritative->buffer.size()!=OverlaySnapshot::blockBytes+OverlaySnapshot::metaBytes||
       !nativeColumn_.villageExecutionReady())return false;
    const auto cert=nativeColumn_.villageBatchCertificate();
    if(cpuExpected && (!authoritative->villageWorldEpoch ||
       authoritative->villageChunk!=Gpu_Village_Parity_Reference::ChunkKey{x,y,z} ||
       !cpuExpected->validFor({x,y,z},authoritative->ticket,
                              authoritative->villageWorldEpoch)))return false;
    const auto output=nativeColumn_.villageBatchOutput();
    if(!cert.valid||!cert.epoch||cert.epoch!=output.epoch||!output.ordered_commands)
        return false;
    // An empty village is a cheap no-op, not a reason to allocate a new GPU
    // chunk. All other jobs are low priority and must be explicitly requested.
    if(cert.accepted_villages==0)return false;
    try{
        if(!villageOverlay_){
            Gpu_Village_Overlay_Catalog::Pack catalog;
            if(!Gpu_Village_Overlay_Catalog::build(Structure_Pack::instance(),catalog))return false;
            auto fresh=std::make_unique<VulkanVillageOverlayRuntime>();
            std::filesystem::path shaders="assets/vulkan_shaders";
#ifdef OPTICRAFT_VULKAN_SHADER_DIR
            if(!std::filesystem::exists(shaders/"worldgen_village_overlay_filter.comp.spv"))
                shaders=OPTICRAFT_VULKAN_SHADER_DIR;
#endif
            fresh->initialize(runtime_.physicalDevice(),runtime_.device(),shaders,catalog);
            villageOverlay_=std::move(fresh);
        }
        auto fresh=std::make_shared<OverlaySnapshot>();
        fresh->device=runtime_.device();
        fresh->villagePreviewOnly=true;
        fresh->buffer.create(runtime_.physicalDevice(),fresh->device,
            OverlaySnapshot::blockBytes+OverlaySnapshot::metaBytes,
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT|
              VK_BUFFER_USAGE_TRANSFER_SRC_BIT,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        initialize_commands();
        if(cpuExpected){
            // Do not mutate host memory bound to an already submitted GPU read.
            // A new preview cannot begin until the shared worldgen fence retires.
            if(!villageCpuExpected_){
                villageCpuExpected_.create(runtime_.physicalDevice(),runtime_.device(),
                    OverlaySnapshot::blockBytes+OverlaySnapshot::metaBytes,
                    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
            }
            villageCpuExpected_.write(0,cpuExpected->packed.data(),
                OverlaySnapshot::blockBytes+OverlaySnapshot::metaBytes);
        }
        check(vkResetCommandBuffer(cmd_,0),"village preview reset");
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(cmd_,&bi),"village preview begin");
        if(cpuExpected){
            VkMemoryBarrier cpuReady{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            cpuReady.srcAccessMask=VK_ACCESS_HOST_WRITE_BIT;
            cpuReady.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                0,1,&cpuReady,0,nullptr,0,nullptr);
        }
        if(!villageOverlay_->record(cmd_,output,cert,x,y,z,
                authoritative->buffer.buffer(),fresh->buffer.buffer(),
                cpuExpected?villageCpuExpected_.buffer():VK_NULL_HANDLE))return false;
        if(cpuExpected){
            // A SECOND, host-side parity check reads actual private GPU output
            // after the same fence. This transfer cannot publish the snapshot.
            if(!villageOutputReadback_)
                villageOutputReadback_.create(runtime_.physicalDevice(),runtime_.device(),
                    OverlaySnapshot::blockBytes+OverlaySnapshot::metaBytes,
                    VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                    VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
            VkMemoryBarrier toCopy{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            toCopy.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
            toCopy.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&toCopy,0,nullptr,0,nullptr);
            const VkBufferCopy full{0,0,OverlaySnapshot::blockBytes+OverlaySnapshot::metaBytes};
            vkCmdCopyBuffer(cmd_,fresh->buffer.buffer(),villageOutputReadback_.buffer(),1,&full);
            VkMemoryBarrier toHost{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            toHost.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            toHost.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                0,1,&toHost,0,nullptr,0,nullptr);
        }
        check(vkEndCommandBuffer(cmd_),"village preview end");
        check(resetFenceForSubmit(),"village preview fence reset");
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount=1;si.pCommandBuffers=&cmd_;
        check(submitWork(runtime_.graphicsQueue(),si.commandBufferCount,si.pCommandBuffers),"village preview submit");
        // Only after successful submission can the source lease become active.
        submitted_=true;villagePreviewSubmitted_=true;
        villagePreviewEpoch_=cert.epoch;
        villagePreviewOriginalTicket_=authoritative->ticket;
        villageCpuWorldEpoch_=cpuExpected?cpuExpected->worldEpoch:0;
        villagePreviewSource_=authoritative;villagePreviewTarget_=std::move(fresh);
        if(!villageOverlay_->submitted(cert.epoch)){
            disabled_=true;return false; // submitted resources remain fenced
        }
        return true;
    }catch(const std::exception& e){
        // A Vulkan failure after queue submission is fatal for this backend.
        // No GPU-owned data is modified or published here.
        LOG_WARN(std::string("Vulkan village preview fallback: ")+e.what());
        if(!submitted_){
            if(villageOverlay_ && villageOverlay_->inFlight()==false)
                villageOverlay_->cancel(cert.epoch);
            villagePreviewSource_.reset();villagePreviewTarget_.reset();
            villagePreviewOriginalTicket_=0;villageCpuWorldEpoch_=0;
        }else disabled_=true;
        return false;
    }
}
VulkanMaterialWorldgen::SnapshotPoll VulkanMaterialWorldgen::poll_village_overlay_preview(
        std::shared_ptr<OverlaySnapshot>& unchanged,
        VulkanVillageOverlayRuntime::Certificate& certificate){
    unchanged.reset();
    if(recordingPending())return SnapshotPoll::Idle;
    if(!villagePreviewSubmitted_)return SnapshotPoll::Idle;
    if(disabled_||!submitted_)return SnapshotPoll::Failed;
    const auto status=pollFence();
    if(status==VK_NOT_READY)return SnapshotPoll::Pending;
    if(status!=VK_SUCCESS){disabled_=true;return SnapshotPoll::Failed;}
    submitted_=false;villagePreviewSubmitted_=false;
    certificate=villageOverlay_->completed(villagePreviewEpoch_);
    villagePreviewEpoch_=0;
    // A negative parity certificate MUST NOT be promoted or reused as a
    // normal chunk source. The original authoritative snapshot is unchanged.
    if(certificate.valid && villagePreviewSource_ && villagePreviewTarget_ &&
       villagePreviewOriginalTicket_ && villagePreviewSource_->ready &&
       villageCpuWorldEpoch_ && villagePreviewSource_->villageWorldEpoch==villageCpuWorldEpoch_ &&
       villagePreviewSource_->ticket==villagePreviewOriginalTicket_){
        villagePreviewTarget_->skyRoof=villagePreviewSource_->skyRoof;
        villagePreviewTarget_->villageChunk=villagePreviewSource_->villageChunk;
        villagePreviewTarget_->villageWorldEpoch=villagePreviewSource_->villageWorldEpoch;
        villagePreviewTarget_->ticket=nextBaseTicket();
        // A GPU-side equality certificate is necessary, but host-side
        // word-for-word verification is mandatory before retaining a proof.
        try{
            Gpu_Village_Parity_Reference::Packed actual{},expected{};
            villageOutputReadback_.read(0,actual.data(),sizeof(actual));
            villageCpuExpected_.read(0,expected.data(),sizeof(expected));
            Gpu_Village_Parity_Reference::Reference reference;
            reference.chunk=villagePreviewTarget_->villageChunk;
            reference.sourceTicket=villagePreviewOriginalTicket_;
            reference.worldEpoch=villageCpuWorldEpoch_;
            reference.cpuFinalized=true;
            reference.packed=expected;
            villagePreviewTarget_->villageReadbackProof=Gpu_Village_Readback_Proof::verify(
                reference,villagePreviewTarget_->ticket,actual);
        }catch(...){villagePreviewTarget_->villageReadbackProof.reset();}
        villagePreviewTarget_->ready=bool(villagePreviewTarget_->ticket &&
                                             villagePreviewTarget_->villageReadbackProof);
        if(!villagePreviewTarget_->ready){
            certificate.valid=false;
            certificate.matches_cpu=false;
        }else unchanged=villagePreviewTarget_;
    }
    villagePreviewTarget_.reset();villagePreviewSource_.reset();
    villagePreviewOriginalTicket_=0;villageCpuWorldEpoch_=0;
    return unchanged?SnapshotPoll::Ready:SnapshotPoll::Failed;
}

bool VulkanMaterialWorldgen::reserveOverlaySnapshot(bool required) {
    // Required snapshot mode is independent of the optional mirror cache toggle.
    const char* mode=std::getenv("OPTICRAFT_VULKAN_WORLDGEN_RESIDENT_REUSE");
    if(!required && mode && std::string_view(mode)=="0")return false;
    auto choice=overlaySnapshots_.end();
    for(auto it=overlaySnapshots_.begin();it!=overlaySnapshots_.end();++it){
        if(!*it){choice=it;break;}
        if(it->use_count()==1 && (choice==overlaySnapshots_.end() || (*it)->ticket<(*choice)->ticket))choice=it;
    }
    if(choice==overlaySnapshots_.end())return false;
    auto& entry=*choice;
    try {
        if(!entry){
            auto fresh=std::make_shared<OverlaySnapshot>();
            fresh->device=runtime_.device();
            fresh->buffer.create(runtime_.physicalDevice(),fresh->device,
                OverlaySnapshot::blockBytes+OverlaySnapshot::metaBytes,
                VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            entry=std::move(fresh);
        }
    } catch(const std::exception&) {return false;}
    entry->ready=false;
    entry->skyRoof={};
    entry->villagePreviewOnly=false;
    entry->villageChunk={};entry->villageWorldEpoch=0;
    entry->ticket=nextBaseTicket();
    if(!entry->ticket)return false;
    pendingOverlaySnapshot_=entry;
    return true;
}
void VulkanMaterialWorldgen::recordOverlaySnapshot() {
    if(!pendingOverlaySnapshot_)return;
    // Some untouched words were written by the host or the base reuse copy.
    VkMemoryBarrier before{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    before.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_HOST_WRITE_BIT;
    before.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT|VK_PIPELINE_STAGE_HOST_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&before,0,nullptr,0,nullptr);
    const VkBufferCopy blocks{0,0,OverlaySnapshot::blockBytes};
    const VkBufferCopy meta{0,OverlaySnapshot::blockBytes,OverlaySnapshot::metaBytes};
    vkCmdCopyBuffer(cmd_,overlayBuffers_[0].buffer(),pendingOverlaySnapshot_->buffer.buffer(),1,&blocks);
    vkCmdCopyBuffer(cmd_,overlayBuffers_[1].buffer(),pendingOverlaySnapshot_->buffer.buffer(),1,&meta);
}
void VulkanMaterialWorldgen::initialize_overlay() {
    auto d=runtime_.device(); auto p=runtime_.physicalDevice();
    VkPhysicalDeviceProperties props{}; vkGetPhysicalDeviceProperties(p,&props);
    std::array<VkDeviceSize,5> sizes{
        Gpu_Overlay_Work::block_words*4, Gpu_Overlay_Work::meta_words*4,
        Generation_Overlay_Packet::group_count*sizeof(Generation_Overlay_Packet::Task),
        (Gpu_Overlay_Work::max_commands+Generation_Sky::seed_input_words)*4,
        (SkyRoofPalette::resultOffset+SkyRoofPalette::resultWords)*4};
    const auto catalog=Gpu_Tree_Overlay::catalog_words();
    static_assert(VulkanRegionalWorldgen::villageWords==7652u); // shared overlay tail ABI
    const VkDeviceSize nativeVillageBytes=VulkanRegionalWorldgen::villageWords*4ull;
    const VkDeviceSize floraBytes=1024*16+nativeVillageBytes+1296*16+2304*64+2304*16+2304*32*16+(4+2304*2)*4;
    const auto plainCommandBytes=sizes[3]+floraBytes;
    sizes[3]=plainCommandBytes;
    const VkDeviceSize catalogBytes=(Gpu_Tree_Overlay::range_offset+catalog.size())*4ull+Gpu_Tree_Overlay::max_instances*sizeof(Gpu_Tree_Overlay::Selection);
    if(!catalog.empty() && catalogBytes+floraBytes<=props.limits.maxStorageBufferRange)sizes[3]=catalogBytes+floraBytes;
    std::array<VkDescriptorSetLayoutBinding,5> bindings{};
    for(uint32_t i=0;i<5;++i){
        if(sizes[i]>props.limits.maxStorageBufferRange) throw std::runtime_error("overlay SSBO limit");
        const auto allocate=[&]{overlayBuffers_[i].create(p,d,sizes[i],VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|((i==0||i==3)?VK_BUFFER_USAGE_TRANSFER_DST_BIT:0u)|(i<2?VK_BUFFER_USAGE_TRANSFER_SRC_BIT:0u),
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT);};
        try {allocate();}
        catch(const std::exception&){
            if(i!=3||sizes[3]==plainCommandBytes)throw;
            sizes[3]=plainCommandBytes;allocate(); // ordinary overlay remains available
        }
        if(i==3 && sizes[3]!=plainCommandBytes){
            overlayBuffers_[3].write(Gpu_Tree_Overlay::range_offset*4ull,catalog.data(),catalog.size_bytes());
            treeCatalogReady_=true;
        }
        if(i==3){nativeFloraOffset_=uint32_t((sizes[3]-floraBytes)/4);nativeVillageOffset_=nativeFloraOffset_+4096u;}
        bindings[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
    }
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};li.bindingCount=5;li.pBindings=bindings.data();
    check(vkCreateDescriptorSetLayout(d,&li,nullptr,&overlayLayout_),"overlay descriptor layout");
    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,5};VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pi.maxSets=1;pi.poolSizeCount=1;pi.pPoolSizes=&ps;
    check(vkCreateDescriptorPool(d,&pi,nullptr,&overlayPool_),"overlay descriptor pool");
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};ai.descriptorPool=overlayPool_;ai.descriptorSetCount=1;ai.pSetLayouts=&overlayLayout_;
    check(vkAllocateDescriptorSets(d,&ai,&overlaySet_),"overlay descriptor set");
    std::array<VkDescriptorBufferInfo,5> info{};std::array<VkWriteDescriptorSet,5> writes{};
    for(uint32_t i=0;i<5;++i){info[i]={overlayBuffers_[i].buffer(),0,sizes[i]};writes[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};writes[i].dstSet=overlaySet_;writes[i].dstBinding=i;writes[i].descriptorCount=1;writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[i].pBufferInfo=&info[i];}
    vkUpdateDescriptorSets(d,5,writes.data(),0,nullptr);
    VkPushConstantRange pc{VK_SHADER_STAGE_COMPUTE_BIT,0,32};VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&overlayLayout_;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&pc;
    check(vkCreatePipelineLayout(d,&pl,nullptr,&overlayPipelineLayout_),"overlay pipeline layout");
    std::filesystem::path path="assets/vulkan_shaders/worldgen_overlay.comp.spv";
#ifdef OPTICRAFT_VULKAN_SHADER_DIR
    if(!std::filesystem::exists(path))path=std::filesystem::path(OPTICRAFT_VULKAN_SHADER_DIR)/"worldgen_overlay.comp.spv";
#endif
    std::ifstream in(path,std::ios::binary|std::ios::ate);auto len=in.tellg();if(!in||len<=0||static_cast<size_t>(len)%4)throw std::runtime_error("overlay SPIR-V missing");
    std::vector<uint32_t> spv(static_cast<size_t>(len)/4);in.seekg(0);if(!in.read(reinterpret_cast<char*>(spv.data()),static_cast<std::streamsize>(len)))throw std::runtime_error("overlay SPIR-V read failed");
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=spv.size()*4;sm.pCode=spv.data();VkShaderModule module=VK_NULL_HANDLE;check(vkCreateShaderModule(d,&sm,nullptr,&module),"overlay shader");
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};ci.layout=overlayPipelineLayout_;ci.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};ci.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;ci.stage.module=module;ci.stage.pName="main";
    auto result=vkCreateComputePipelines(d,VK_NULL_HANDLE,1,&ci,nullptr,&overlayPipeline_);vkDestroyShaderModule(d,module,nullptr);check(result,"overlay pipeline");
}
void VulkanMaterialWorldgen::initialize_propagation() {
    auto d=runtime_.device();
    std::filesystem::path path="assets/vulkan_shaders/worldgen_light_propagate.comp.spv";
#ifdef OPTICRAFT_VULKAN_SHADER_DIR
    if(!std::filesystem::exists(path))path=std::filesystem::path(OPTICRAFT_VULKAN_SHADER_DIR)/"worldgen_light_propagate.comp.spv";
#endif
    std::ifstream in(path,std::ios::binary|std::ios::ate);auto len=in.tellg();if(!in||len<=0||static_cast<size_t>(len)%4)throw std::runtime_error("overlay SPIR-V missing");
    std::vector<uint32_t> spv(static_cast<size_t>(len)/4);in.seekg(0);if(!in.read(reinterpret_cast<char*>(spv.data()),static_cast<std::streamsize>(len)))throw std::runtime_error("overlay SPIR-V read failed");
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=spv.size()*4;sm.pCode=spv.data();VkShaderModule module=VK_NULL_HANDLE;check(vkCreateShaderModule(d,&sm,nullptr,&module),"overlay shader");
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};ci.layout=overlayPipelineLayout_;ci.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};ci.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;ci.stage.module=module;ci.stage.pName="main";
    auto result=vkCreateComputePipelines(d,VK_NULL_HANDLE,1,&ci,nullptr,&propagationPipeline_);vkDestroyShaderModule(d,module,nullptr);check(result,"overlay pipeline");
}
bool VulkanMaterialWorldgen::start_overlay(const Gpu_Overlay_Work& work) {
    return start_overlay_impl(work,false);
}
bool VulkanMaterialWorldgen::start_overlay_snapshot(const Gpu_Overlay_Work& work) {
    if(!work.valid_snapshot_input())return false;
    return start_overlay_impl(work,true);
}
bool VulkanMaterialWorldgen::start_overlay_certified(const Gpu_Overlay_Work& work,const Gpu_Certified_Base& certified) {
    if(recordingPending() || !certified.ticket || certified.level>=count_ || certified.level>=certifiedLevels_.size() ||
       certifiedLevels_[certified.level]!=certified || work.level!=certified.level ||
       !work.valid_certified_snapshot_input())return false;
    return start_overlay_impl(work,true,&certified);
}
bool VulkanMaterialWorldgen::start_overlay_impl(const Gpu_Overlay_Work& work,bool snapshotOnly,const Gpu_Certified_Base* certified) {
    if(recordingPending()||runtime_.deviceLost()||disabled_||overlayDisabled_||submitted_||(!snapshotOnly&&!pipeline_)||(!certified && work.base.size()!=Gpu_Overlay_Work::block_words)||
       (!snapshotOnly && (work.packet.tasks.empty()||work.packet.commands.empty()))||
       work.packet.tasks.size()>Generation_Overlay_Packet::group_count||work.packet.commands.size()>Gpu_Overlay_Work::max_commands ||
       (!work.tree_selections.empty() && (!certified || !Gpu_Tree_Overlay::valid_selections(work.tree_selections,work.trees))) ||
       !Generation_Sky::valid_input(work.sky_input.size()) ||
       (work.propagate && (!Generation_Sky::has_seeds(work.sky_input.size()) ||
                           work.propagation_passes==0 || work.propagation_passes>Generation_Light_Propagation::max_block_passes))) return false;
    try {
        lastOverlayReference_={};
        pendingOverlaySnapshot_.reset();
        // Reserve before recording or submitting work. A required snapshot
        // cannot silently turn into a host readback when all leases are busy.
        if(!reserveOverlaySnapshot(snapshotOnly) && snapshotOnly)return false;
        if(snapshotOnly)initialize_commands();
        if(!overlayPipeline_)initialize_overlay();
        if(!work.trees.empty()){
            if(!certified){pendingOverlaySnapshot_.reset();return false;}
            if(!treeCatalogReady_){
                pendingOverlaySnapshot_.reset();
                Gpu_Overlay_Work expanded;
                if(!work.expand_tree_snapshot(Gpu_Tree_Overlay::catalog_words(),expanded))return false;
                return start_overlay_impl(expanded,true,certified);
            }
            overlayBuffers_[3].write(Gpu_Tree_Overlay::instance_offset*4ull,work.trees.data(),work.trees.size()*sizeof(Gpu_Tree_Overlay::Instance));
        }
        treeReportCount_=0;
        const uint32_t selectionOffset=work.tree_selections.empty()?0u:uint32_t(Gpu_Tree_Overlay::range_offset+Gpu_Tree_Overlay::catalog_words().size());
        if(!work.tree_selections.empty())overlayBuffers_[3].write(selectionOffset*4ull,work.tree_selections.data(),work.tree_selections.size()*sizeof(Gpu_Tree_Overlay::Selection));
        if(work.propagate && !propagationPipeline_)initialize_propagation();
        static const std::array<uint32_t,Gpu_Overlay_Work::meta_words> zero{};
        const bool reuse=certified || (!snapshotOnly && work.reuse.matches(baseTicket_,count_));
        if(!reuse)overlayBuffers_[0].write(0,work.base.data(),work.base.size()*4);
        overlayBuffers_[1].write(0,zero.data(),sizeof(zero));
        if(!work.packet.tasks.empty()){
            overlayBuffers_[2].write(0,work.packet.tasks.data(),work.packet.tasks.size()*sizeof(Generation_Overlay_Packet::Task));
            overlayBuffers_[3].write(0,work.packet.commands.data(),work.packet.commands.size()*4);
        }
        const bool sky = !work.sky_input.empty();
        const bool seeds = Generation_Sky::has_seeds(work.sky_input.size());
        if(sky) overlayBuffers_[3].write(Gpu_Overlay_Work::max_commands*4,work.sky_input.data(),work.sky_input.size()*4);
        const bool nativeFlora=std::any_of(work.packet.commands.begin(),work.packet.commands.end(),Gpu_Native_Flora::marker);
        if(nativeFlora&&(!certified||!autonomousBase_||!regional_.ready()||!treeCatalogReady_))throw std::runtime_error("Native flora missing regional input");
        const uint32_t push[8]{static_cast<uint32_t>(work.packet.tasks.size()),0,0,nativeFloraOffset_,uint32_t(certified?certified->y*32:0),autonomousBase_?nativeVillageOffset_:0u,uint32_t(certified?certified->x*32:0),uint32_t(certified?certified->z*32:0)};
        auto d=runtime_.device();check(vkResetCommandBuffer(cmd_,0),"overlay reset command");
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};bi.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;check(vkBeginCommandBuffer(cmd_,&bi),"overlay begin");
        if(timestamps_){vkCmdResetQueryPool(cmd_,timestamps_,0,2);vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,timestamps_,0);}
        if(nativeFlora){
            VkMemoryBarrier beforeFlora{VK_STRUCTURE_TYPE_MEMORY_BARRIER};beforeFlora.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_HOST_WRITE_BIT;beforeFlora.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&beforeFlora,0,nullptr,0,nullptr);
            VkBufferCopy flora{0,VkDeviceSize(nativeFloraOffset_)*4,1024*16};vkCmdCopyBuffer(cmd_,regional_.floraRecords(),overlayBuffers_[3].buffer(),1,&flora);
            VkBufferCopy villages{0,VkDeviceSize(nativeVillageOffset_)*4,VulkanRegionalWorldgen::villageWords*4ull};vkCmdCopyBuffer(cmd_,regional_.villageCommands(),overlayBuffers_[3].buffer(),1,&villages);
            VkBufferCopy ocean{0,VkDeviceSize(nativeVillageOffset_+VulkanRegionalWorldgen::villageWords)*4,1296*16};vkCmdCopyBuffer(cmd_,regional_.oceanRecords(),overlayBuffers_[3].buffer(),1,&ocean);
            if(certified->y>=6){VkBufferCopy sky{0,VkDeviceSize(nativeVillageOffset_+VulkanRegionalWorldgen::villageWords+1296*4)*4,2304*64};vkCmdCopyBuffer(cmd_,regional_.skyDecorRecords(),overlayBuffers_[3].buffer(),1,&sky); }
            VkBufferCopy ground{0,VkDeviceSize(nativeVillageOffset_+Gpu_Native_Flora::ground_offset)*4,Gpu_Native_Flora::ground_words*4ull};vkCmdCopyBuffer(cmd_,regional_.groundTreeRecords(),overlayBuffers_[3].buffer(),1,&ground);
            VkBufferCopy glow{0,VkDeviceSize(nativeVillageOffset_+Gpu_Native_Flora::glow_offset)*4,Gpu_Native_Flora::glow_words*4ull};vkCmdCopyBuffer(cmd_,regional_.glowwoodRecords(),overlayBuffers_[3].buffer(),1,&glow);
            VkBufferCopy scene{0,VkDeviceSize(nativeVillageOffset_+Gpu_Native_Flora::scene_offset)*4,Gpu_Native_Flora::scene_words*4ull};vkCmdCopyBuffer(cmd_,regional_.decorationScene(),overlayBuffers_[3].buffer(),1,&scene);
            VkMemoryBarrier afterFlora{VK_STRUCTURE_TYPE_MEMORY_BARRIER};afterFlora.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;afterFlora.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&afterFlora,0,nullptr,0,nullptr);
        }
        if(reuse){
            // Original base completed on this same queue. Explicit dependencies
            // expose the shader output and order overwrites of the overlay page.
            VkMemoryBarrier before{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            before.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_SHADER_READ_BIT|
                                 VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_HOST_WRITE_BIT;
            before.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT|
                VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&before,0,nullptr,0,nullptr);
            const VkBufferCopy copy{VkDeviceSize(certified?certified->level:work.reuse.level)*Gpu_Base_Reuse::words*4,0,Gpu_Base_Reuse::words*4};
            const auto source=buffers_[6].buffer(); // unified, CPU-verified FP32 bytes
            vkCmdCopyBuffer(cmd_,source,overlayBuffers_[0].buffer(),1,&copy);
            if(work.reuse.repair_count){
                VkMemoryBarrier patch{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
                patch.srcAccessMask=patch.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
                vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                    0,1,&patch,0,nullptr,0,nullptr);
                // Patch only words containing CPU-resolved fallback IDs. Merge
                // adjacent words into one vkCmdUpdateBuffer (at most 16 words).
                for(size_t i=0;i<work.reuse.repair_count;){
                    const size_t first=work.reuse.repairs[i];
                    size_t end=i+1;
                    while(end<work.reuse.repair_count && work.reuse.repairs[end]==first+end-i)++end;
                    vkCmdUpdateBuffer(cmd_,overlayBuffers_[0].buffer(),first*4,(end-i)*4,work.base.data()+first);
                    i=end;
                }
            }
            VkMemoryBarrier after{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            after.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            after.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                0,1,&after,0,nullptr,0,nullptr);
        }
        if(push[0]){
            vkCmdBindPipeline(cmd_,VK_PIPELINE_BIND_POINT_COMPUTE,overlayPipeline_);
            vkCmdBindDescriptorSets(cmd_,VK_PIPELINE_BIND_POINT_COMPUTE,overlayPipelineLayout_,0,1,&overlaySet_,0,nullptr);
            if(!work.tree_selections.empty()){
                const uint32_t selectionPush[8]{Gpu_Tree_Overlay::selection_mode,selectionOffset,uint32_t(work.tree_selections.size()),push[3],push[4],push[5],push[6],push[7]};
                vkCmdPushConstants(cmd_,overlayPipelineLayout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(selectionPush),selectionPush);
                vkCmdDispatch(cmd_,(selectionPush[2]+63)/64,1,1);
                VkMemoryBarrier selectionBarrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
                selectionBarrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
                selectionBarrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
                vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&selectionBarrier,0,nullptr,0,nullptr);
            }
            vkCmdPushConstants(cmd_,overlayPipelineLayout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(push),push);
            vkCmdDispatch(cmd_,(push[0]+63)/64,1,1);
        }
        if(sky){
            VkMemoryBarrier dependency{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            dependency.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
            dependency.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&dependency,0,nullptr,0,nullptr);
            const uint32_t lightPush[3]{Generation_Sky::dispatch_mode,0,0};
            vkCmdPushConstants(cmd_,overlayPipelineLayout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(lightPush),lightPush);
            vkCmdDispatch(cmd_,Generation_Sky::columns/64,1,1);
            if(seeds){
                vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&dependency,0,nullptr,0,nullptr);
                const uint32_t seedPush[3]{Generation_Sky::seed_dispatch_mode,0,0};
                vkCmdPushConstants(cmd_,overlayPipelineLayout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(seedPush),seedPush);
                vkCmdDispatch(cmd_,Generation_Sky::seed_words/64,1,1);
                if(work.propagate){
                    using namespace Generation_Light_Propagation;
                    constexpr uint32_t seedBase=Generation_Overlay_Packet::group_count+Generation_Sky::columns;
                    constexpr uint32_t scratchA=seedBase+light_words, scratchB=scratchA+light_words;
                    constexpr uint32_t transparencyBase=Gpu_Overlay_Work::max_commands+Generation_Sky::columns;
                    vkCmdBindPipeline(cmd_,VK_PIPELINE_BIND_POINT_COMPUTE,propagationPipeline_);
                    for(unsigned pass=0;pass<work.propagation_passes;++pass){
                        // Preserve original seeds for exact CPU validation. A and B never alias.
                        Params params=block_iteration(0,transparencyBase,seedBase,scratchA,scratchB,pass,work.propagation_passes);
                        const auto dispatch=work.light_bounds.dispatch(pass);
                        params.tileOrigin=dispatch.origin;
                        vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&dependency,0,nullptr,0,nullptr);
                        vkCmdPushConstants(cmd_,overlayPipelineLayout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(params),&params);
                        vkCmdDispatch(cmd_,dispatch.x,dispatch.y,dispatch.z);
                    }
                }
            }
        }
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        if(snapshotOnly){
            // Include untouched Base and host-written words in the dependency.
            barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_HOST_WRITE_BIT;
            barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT|VK_PIPELINE_STAGE_HOST_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&barrier,0,nullptr,0,nullptr);
            vkCmdBindPipeline(cmd_,VK_PIPELINE_BIND_POINT_COMPUTE,overlayPipeline_);
            vkCmdBindDescriptorSets(cmd_,VK_PIPELINE_BIND_POINT_COMPUTE,overlayPipelineLayout_,0,1,&overlaySet_,0,nullptr);
            const uint32_t roofPush[3]{SkyRoofPalette::mode,0,0};
            vkCmdPushConstants(cmd_,overlayPipelineLayout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(roofPush),roofPush);
            vkCmdDispatch(cmd_,1,1,1);
        }
        recordOverlaySnapshot();
        // Untouched overlay words may have been written only by the transfer,
        // not by any overlay invocation. Make those visible to CPU readback too.
        {
            barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|(reuse?VK_ACCESS_TRANSFER_WRITE_BIT:0u);
            barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(cmd_,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|(reuse?VK_PIPELINE_STAGE_TRANSFER_BIT:0u),
                VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,nullptr,0,nullptr);
        }
        // The resident stream records its own transfer-write -> transfer-read
        // dependency on the same graphics queue before consuming a snapshot.
        if(timestamps_)vkCmdWriteTimestamp(cmd_,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,timestamps_,1);
        check(vkEndCommandBuffer(cmd_),"overlay end");check(resetFenceForSubmit(),"overlay reset fence");
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.commandBufferCount=1;si.pCommandBuffers=&cmd_;
        started_=std::chrono::steady_clock::now();check(submitWork(runtime_.graphicsQueue(),si.commandBufferCount,si.pCommandBuffers),"overlay submit");
        if(!treeSelectionReported_ && !work.tree_selections.empty()){treeReportOffset_=selectionOffset;treeReportCount_=uint32_t(work.tree_selections.size());}
        submitted_=true;snapshotOnly_=snapshotOnly;overlayCount_=push[0];overlaySky_=sky;overlaySeeds_=seeds;overlayPropagated_=work.propagate;return true;
    }catch(const std::exception& e){LOG_WARN(std::string("Vulkan overlay CPU fallback: ")+e.what());overlayDisabled_=true;pendingOverlaySnapshot_.reset();return false;}
}
bool VulkanMaterialWorldgen::poll(std::vector<uint32_t>& output,double& ms){
    if(recordingPending()||!submitted_||disabled_||snapshotOnly_||certifying_||villageBatchSubmitted_)return false;
    auto r=pollFence();if(r==VK_NOT_READY)return false;if(r!=VK_SUCCESS){disabled_=true;return false;}submitted_=false;
    try{
        if(overlayCount_){
            constexpr size_t B=Gpu_Overlay_Work::block_words,M=Gpu_Overlay_Work::meta_words;
            const size_t lightWords=overlaySky_?Generation_Sky::columns+(overlaySeeds_?Generation_Sky::seed_words:0):0;
            output.resize(B+M+overlayCount_+lightWords+(overlayPropagated_?Generation_Sky::seed_words:0));
            overlayBuffers_[0].read(0,output.data(),B*4);
            overlayBuffers_[1].read(0,output.data()+B,M*4);
            overlayBuffers_[4].read(0,output.data()+B+M,overlayCount_*4);
            if(lightWords) overlayBuffers_[4].read(Generation_Overlay_Packet::group_count*4,
                output.data()+B+M+overlayCount_,lightWords*4);
            if(overlayPropagated_) overlayBuffers_[4].read(
                (Generation_Overlay_Packet::group_count+Generation_Sky::columns+2*Generation_Sky::seed_words)*4,
                output.data()+B+M+overlayCount_+lightWords,Generation_Sky::seed_words*4);
            if(pendingOverlaySnapshot_){
                pendingOverlaySnapshot_->skyRoof=SkyRoofPalette::fromBlocks(std::span<const uint32_t>(output.data(),B));
                pendingOverlaySnapshot_->ready=true;
                lastOverlayReference_={pendingOverlaySnapshot_,pendingOverlaySnapshot_->ticket};
                pendingOverlaySnapshot_.reset();
            }
            overlayCount_=0;overlaySky_=false;overlaySeeds_=false; overlayPropagated_=false;
        }else{output.resize(count_*(voxels/2));buffers_[6].read(0,output.data(),output.size()*sizeof(uint32_t));baseTicket_=baseMode_?nextBaseTicket():0;}
        ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started_).count();
        uint64_t ticks[2]{};if(timestamps_&&runtime_.observeResult(vkGetQueryPoolResults(runtime_.device(),timestamps_,0,2,sizeof(ticks),ticks,sizeof(uint64_t),VK_QUERY_RESULT_64_BIT))==VK_SUCCESS){uint64_t mask=timestampBits_==64?UINT64_MAX:((uint64_t(1)<<timestampBits_)-1);ms=double((ticks[1]-ticks[0])&mask)*timestampNs_/1e6;}
        return true;
    }catch(...){disabled_=true;baseTicket_=0;output.clear();return false;}
}
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
void VulkanMaterialWorldgen::audit_generated_chunk(const World_Generator& generator,int x,int y,int z){
    if(recordingPending() || disabled_ || submitted_)return;
    std::array<uint32_t,16384> blocks;std::array<uint32_t,8192> metadata;
    overlayBuffers_[0].read(0,blocks.data(),sizeof(blocks));overlayBuffers_[1].read(0,metadata.data(),sizeof(metadata));
    auditWorldgenWords(generator,x,y,z,blocks,metadata);
}
#endif
VulkanMaterialWorldgen::SnapshotPoll VulkanMaterialWorldgen::poll_overlay_snapshot(
    std::shared_ptr<OverlaySnapshot>& result, GpuRecoveryWords* recovery) {
    if(recordingPending())return SnapshotPoll::Idle;
    if(!snapshotOnly_)return SnapshotPoll::Idle;
    if(disabled_)return SnapshotPoll::Failed;
    if(disabled_||!submitted_)return SnapshotPoll::Failed;
    const auto status=pollFence();
    if(status==VK_NOT_READY)return SnapshotPoll::Pending;
    if(status!=VK_SUCCESS){disabled_=true;return SnapshotPoll::Failed;}
    submitted_=false;snapshotOnly_=false;
    overlayCount_=0;overlaySky_=false;overlaySeeds_=false;overlayPropagated_=false;
    if(!pendingOverlaySnapshot_)return SnapshotPoll::Failed;
    if(treeReportCount_){
        // First nonempty batch only, after fence. Diagnostics cannot change publication.
        try {
            std::array<Gpu_Tree_Overlay::Selection,Gpu_Tree_Overlay::max_instances> results{};
            overlayBuffers_[3].read(treeReportOffset_*4ull,results.data(),treeReportCount_*sizeof(results[0]));
            uint32_t matched=0,native=0,rejected=0;for(uint32_t i=0;i<treeReportCount_;++i){matched+=uint32_t((results[i].result&0xffff0000u)==0x80000000u);native+=uint32_t((results[i].result&0xffff0000u)==0x40000000u);rejected+=uint32_t(results[i].result==0x4000ffffu);}
            LOG_INFO("Vulkan tree first batch parity: "+std::to_string(matched)+"/"+std::to_string(treeReportCount_)+"; native decisions: "+std::to_string(native)+" (rejected: "+std::to_string(rejected)+"); unmatched legacy handles retain CPU template");
        }catch(const std::exception&){}
        treeSelectionReported_=true;treeReportCount_=0;
    }
    try {
        std::array<uint32_t,SkyRoofPalette::resultWords> roof{};
        overlayBuffers_[4].read(SkyRoofPalette::resultOffset*4ull,roof.data(),sizeof(roof));
        pendingOverlaySnapshot_->skyRoof=SkyRoofPalette::fromGpu(roof);
    } catch(...) {pendingOverlaySnapshot_->skyRoof={};} // Optional certificate only.
    // Capture the exact completed overlay before any other dispatch can reuse
    // these host-visible buffers. Failure must not publish an unrecoverable source.
    if(recovery){
        try {
            overlayBuffers_[0].read(0,recovery->blocks.data(),sizeof(recovery->blocks));
            overlayBuffers_[1].read(0,recovery->metadata.data(),sizeof(recovery->metadata));
        }catch(...){pendingOverlaySnapshot_.reset();return SnapshotPoll::Failed;}
    }
    pendingOverlaySnapshot_->ready=true;
    // Return a strong lease; a weak reference alone could expire before submit.
    result=std::move(pendingOverlaySnapshot_);
    return SnapshotPoll::Ready;
}
VulkanMaterialWorldgen::SnapshotPoll VulkanMaterialWorldgen::poll_base_certificate(
    std::vector<Gpu_Certified_Base>& result,
    std::span<const std::vector<uint32_t>> fp32References) {
    if(baseRecording_.valid()){
        if(baseRecording_.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return SnapshotPoll::Pending;
        try{if(!baseRecording_.get())return SnapshotPoll::Failed;}
        catch(...){disabled_=true;return SnapshotPoll::Failed;}
    }
    if(disabled_)return SnapshotPoll::Failed;
    if(!certifying_)return SnapshotPoll::Idle;
    if(disabled_||!submitted_)return SnapshotPoll::Failed;
    if(!baseBudgetInitialized_){
        baseSliceBudget_.reset(std::chrono::steady_clock::now());
        baseBudgetInitialized_=true;
    }
    const auto status=pumpBaseSubmission();
    if(status==VK_NOT_READY)return SnapshotPoll::Pending;
    if(status!=VK_SUCCESS){disabled_=true;certifiedLevels_={};return SnapshotPoll::Failed;}
    submitted_=false;certifying_=false;
    try {
        std::array<uint32_t,9> counts{};
        if(nativeBase_){
            if(autonomousBase_&&!specializedBase_){
                if(!regional_.complete())throw std::runtime_error("Autonomous regional certificate failed");
                // Logging every finished section serializes the owner thread
                // against disk/console I/O during fast GPU streaming. Report
                // the full monotonic counters for the first and each 32nd
                // completed column instead; no measurements are discarded.
                if((regionCacheLogCounter_++ & 31u)==0u){
                    const auto cache=regional_.regionCacheStats();
                    LOG_INFO("Vulkan region cache: builds "+std::to_string(cache.builds)+
                        " active "+std::to_string(cache.activeHits)+
                        " restored "+std::to_string(cache.restores)+
                        " saved "+std::to_string(cache.saves)+
                        " evicted "+std::to_string(cache.evictions)+
                        " allocation-fallbacks "+std::to_string(cache.allocationMisses)+
                        " atlas samples reused "+std::to_string(cache.atlasReusedSamples));
                }
            }
            // The exact Vulkan fence above has signalled. Read 4-byte pack
            // status + existing parity stats, never the atlas' height pixels.
            nativeColumn_.completeVillageTile();
            const auto nativeCounts=nativeColumn_.certificates();
            if(nativeCounts.size()!=count_)throw std::runtime_error("native column certificate count");
            std::copy(nativeCounts.begin(),nativeCounts.end(),counts.begin());
            if(const auto matches=nativeColumn_.caveAccepted();matches&&!caveReported_){
                LOG_INFO("Vulkan cave first column matching mask words: "+std::to_string(*matches)+"/"+std::to_string(count_*2048)+"; unmatched words retain CPU input");caveReported_=true;
            }
            if(const auto matches=nativeColumn_.riverAccepted();matches&&!riverReported_){
                LOG_INFO("Vulkan river first column parity: "+std::to_string(*matches)+"/1024; unmatched columns retain CPU input");riverReported_=true;
            }
            if(const auto matches=nativeColumn_.climateAccepted();matches&&!climateReported_){
                LOG_INFO("Vulkan climate first column parity: "+std::to_string(*matches)+"/1024; unmatched columns retain CPU input");
                climateReported_=true;
            }
        }else buffers_[6].read(count_*(voxels/2)*4,counts.data(),count_*4);
        if(fixedVersionCertified_){
            // V2 integer and V4 FP32 kernels share their CPU decision contract.
            // Only prepared CPU regional inputs are used here; no native climate
            // or cave substitutes may enter this positive certificate.
            if(!fp32References.empty())throw std::runtime_error("Shared kernel must not build a CPU block oracle");
        }else{
#ifdef OPTICRAFT_WORLDGEN_PARITY_AUDIT
            // The old CPU generation is authoritative for legacy worlds.
            // Verify EVERY packed block word, never rely on threshold guards
            // or a 96-sample spot check to certify a GPU-only section.
            // The reference was generated on the asynchronous prep worker.
            if(fp32References.size()!=count_)throw std::runtime_error("FP32 oracle missing");
            std::array<uint32_t,voxels/2> observed{};
            for(size_t i=0;i<count_;++i){
                const auto& expected=fp32References[i];
                if(expected.size()!=observed.size())throw std::runtime_error("FP32 oracle shape");
                const VkDeviceSize offset=i*observed.size()*sizeof(uint32_t);
                buffers_[6].read(offset,observed.data(),sizeof(observed));
                const auto report=Gpu_Fp32_Material::reconcile(observed,expected);
                if(!report.valid)throw std::runtime_error("FP32 oracle invalid");
                if(report.changed){
                    // Replace only mismatched packed words with the exact CPU
                    // reference. Overlay reads this same verified buffer.
                    // Next overlay copy includes HOST_WRITE -> TRANSFER_READ.
                    buffers_[6].write(offset,observed.data(),sizeof(observed));
                }
                counts[i]=voxels/64; // the retained bytes now match the oracle exactly
            }
#endif
        }
        std::vector<Gpu_Certified_Base> accepted;
        accepted.reserve(count_);
        const auto ticket=nextBaseTicket();
        for(size_t i=0;i<count_;++i){
            if(ticket && counts[i]==voxels/64){certifiedLevels_[i].ticket=ticket;accepted.push_back(certifiedLevels_[i]);}
            else certifiedLevels_[i]={};
        }
        result=std::move(accepted);
        return SnapshotPoll::Ready;
    } catch(...) {certifiedLevels_={};disabled_=true;return SnapshotPoll::Failed;}
}
void VulkanMaterialWorldgen::abandon() noexcept {
    // The worker may still be recording into this object. Revoke publication
    // immediately, but do not touch its state or wait in the frame pump.
    // The destructor joins the recorder before retiring any submitted fence.
    disabled_=true;
    if(recordingPending())return;
    count_=0;baseTicket_=0;lastOverlayReference_={};certifiedLevels_={};
}
}
