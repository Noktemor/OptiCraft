#include "rendering/vulkan/worldgen/VulkanRidgeHeightBatch.h"
#include "rendering/vulkan/worldgen/Ridge_Spirv_Float_Contract.h"
#include <fstream>
#include <stdexcept>
#include <utility>
namespace OptiCraft::Vulkan {
namespace {
void check(VkResult r,const char* action){if(r!=VK_SUCCESS)throw VulkanBufferError(r,action);}
std::vector<uint32_t> loadSpv(const std::filesystem::path& path){
    std::ifstream in(path,std::ios::binary|std::ios::ate);
    if(!in)throw std::runtime_error("Cannot open Ridge height shader");
    const auto bytes=in.tellg();
    if(bytes<=0||bytes>4*1024*1024||bytes%4!=0)throw std::runtime_error("Invalid Ridge height shader");
    std::vector<uint32_t> words(size_t(bytes)/4);
    in.seekg(0);
    if(!in.read(reinterpret_cast<char*>(words.data()),bytes)||words[0]!=0x07230203u)
        throw std::runtime_error("Invalid Ridge height SPIR-V");
    return words;
}
}
VulkanRidgeHeightBatch::Seeds VulkanRidgeHeightBatch::deriveSeeds(const Gpu_Climate_Tables& t)noexcept{
    return Worldgen_Ridge::deriveSeeds(t.permutation);
}
bool VulkanRidgeHeightBatch::supportsStrictFloat32(VkPhysicalDevice physical) noexcept{
    if(!physical)return false;
    VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(physical,&props);
    if(props.apiVersion<VK_API_VERSION_1_2)return false;
    VkPhysicalDeviceFloatControlsProperties fp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FLOAT_CONTROLS_PROPERTIES};
    VkPhysicalDeviceProperties2 all{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};all.pNext=&fp;
    vkGetPhysicalDeviceProperties2(physical,&all);
    return fp.shaderDenormPreserveFloat32&&fp.shaderSignedZeroInfNanPreserveFloat32&&fp.shaderRoundingModeRTEFloat32;
}
void VulkanRidgeHeightBatch::initialize(VkPhysicalDevice physical,VkDevice device,const std::filesystem::path& path,VkPipelineCache cache,bool strictRequested){
    if(device_||!physical||!device)throw std::invalid_argument("Ridge height producer invalid device");
    VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(physical,&props);
    if(props.limits.maxComputeWorkGroupCount[0]<(maxPoints+63)/64||
       props.limits.maxComputeWorkGroupInvocations<64||props.limits.maxComputeWorkGroupSize[0]<64||
       props.limits.maxStorageBufferRange<maxPoints*4u||props.limits.maxPushConstantsSize<28)
        throw std::runtime_error("Ridge height producer unsupported limits");
    device_=device;
    try{
        constexpr auto memory=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        seeds_.create(physical,device,sizeof(Seeds),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,memory);
        heights_.create(physical,device,maxPoints*sizeof(int32_t),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,memory);
        std::array<VkDescriptorSetLayoutBinding,2> bindings{};
        for(uint32_t i=0;i<bindings.size();++i)bindings[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};dl.bindingCount=2;dl.pBindings=bindings.data();
        check(vkCreateDescriptorSetLayout(device_,&dl,nullptr,&layout_),"Ridge height layout");
        VkDescriptorPoolSize sz{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};
        VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};dp.maxSets=1;dp.poolSizeCount=1;dp.pPoolSizes=&sz;
        check(vkCreateDescriptorPool(device_,&dp,nullptr,&pool_),"Ridge height pool");
        VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};da.descriptorPool=pool_;da.descriptorSetCount=1;da.pSetLayouts=&layout_;
        check(vkAllocateDescriptorSets(device_,&da,&set_),"Ridge height descriptor");
        std::array<VkDescriptorBufferInfo,2> info{{{seeds_.buffer(),0,seeds_.size()},{heights_.buffer(),0,heights_.size()}}};
        std::array<VkWriteDescriptorSet,2> writes{};
        for(uint32_t i=0;i<writes.size();++i){auto& w=writes[i];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;w.dstSet=set_;w.dstBinding=i;w.descriptorCount=1;w.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w.pBufferInfo=&info[i];}
        vkUpdateDescriptorSets(device_,uint32_t(writes.size()),writes.data(),0,nullptr);
        VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,28};
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&layout_;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&range;
        check(vkCreatePipelineLayout(device_,&pl,nullptr,&pipelineLayout_),"Ridge height pipeline layout");
        auto words=loadSpv(path);
        if(strictRequested&&supportsStrictFloat32(physical)){
            if(!RidgeSpirv::requireStrictFloat32(words))throw std::runtime_error("Invalid strict Ridge shader contract");
            strictFloat32_=true;
        }
        VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=words.size()*4;sm.pCode=words.data();
        VkShaderModule shader=VK_NULL_HANDLE;check(vkCreateShaderModule(device_,&sm,nullptr,&shader),"Ridge height module");
        VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};cp.layout=pipelineLayout_;cp.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};cp.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;cp.stage.module=shader;cp.stage.pName="main";
        const auto result=vkCreateComputePipelines(device_,cache,1,&cp,nullptr,&pipeline_);vkDestroyShaderModule(device_,shader,nullptr);
        check(result,"Ridge height pipeline");
    }catch(...){shutdown();throw;}
}
bool VulkanRidgeHeightBatch::record(VkCommandBuffer cmd,const Request& req){
    if(!device_||!cmd||busy_||!req.valid())return false;
    seeds_.write(0,req.seeds.data(),sizeof(Seeds));request_=req;
    const std::array<int32_t,7> push{req.x,req.z,req.step,req.width,req.height,req.minY,req.maxY};
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};barrier.srcAccessMask=VK_ACCESS_HOST_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&barrier,0,nullptr,0,nullptr);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline_);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout_,0,1,&set_,0,nullptr);
    vkCmdPushConstants(cmd,pipelineLayout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(push),push.data());
    vkCmdDispatch(cmd,(uint32_t(req.width*req.height)+63)/64,1,1);
    barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,nullptr,0,nullptr);
    busy_=true;return true;
}
void VulkanRidgeHeightBatch::submitted(VkFence fence){
    if(!busy_||!fence||fence_)throw std::invalid_argument("Ridge height invalid submission identity");
    fence_=fence;
}
bool VulkanRidgeHeightBatch::tryComplete(Result& output){
    if(!busy_||!fence_)return false;
    const auto status=vkGetFenceStatus(device_,fence_);
    if(status==VK_NOT_READY)return false;
    check(status,"Ridge height submission fence");
    Result next;next.request=request_;
    next.heights.resize(size_t(request_.width)*request_.height);
    heights_.read(0,next.heights.data(),next.heights.size()*sizeof(int32_t));
    output=std::move(next);retire();return true;
}
void VulkanRidgeHeightBatch::shutdown()noexcept{
    if(!device_)return;
    if(pipeline_)vkDestroyPipeline(device_,pipeline_,nullptr);
    if(pipelineLayout_)vkDestroyPipelineLayout(device_,pipelineLayout_,nullptr);
    if(pool_)vkDestroyDescriptorPool(device_,pool_,nullptr);
    if(layout_)vkDestroyDescriptorSetLayout(device_,layout_,nullptr);
    heights_.destroy();seeds_.destroy();
    pipeline_=VK_NULL_HANDLE;pipelineLayout_=VK_NULL_HANDLE;pool_=VK_NULL_HANDLE;layout_=VK_NULL_HANDLE;set_=VK_NULL_HANDLE;
    device_=VK_NULL_HANDLE;strictFloat32_=false;retire();request_={};
}
}
