#include "rendering/vulkan/ui/VulkanPostPipeline.h"
#include "rendering/vulkan/core/VulkanAllocationLedger.h"
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include <array>
#include <stdexcept>
#include <string>

namespace OptiCraft::Vulkan {
namespace {
void check(VkResult r,const char* operation){
    if(r!=VK_SUCCESS)throw VulkanBufferError(r,operation);
}
VkShaderModule module(VkDevice device,std::span<const uint32_t> spirv){
    if(spirv.empty()||spirv.front()!=0x07230203u)
        throw std::invalid_argument("Invalid post SPIR-V");
    VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize=spirv.size_bytes();info.pCode=spirv.data();
    VkShaderModule result=VK_NULL_HANDLE;
    check(vkCreateShaderModule(device,&info,nullptr,&result),"post shader");
    return result;
}
}
void VulkanPostPipeline::recreate(VkRenderPass pass,
        std::span<const uint32_t> vertex,std::span<const uint32_t> fragment){
    if(!device_||!layout_||!pass)throw std::invalid_argument("Invalid post pipeline recreate");
    VkShaderModule vs=VK_NULL_HANDLE,fs=VK_NULL_HANDLE;
    VkPipeline next=VK_NULL_HANDLE;
    try{
        vs=module(device_,vertex);fs=module(device_,fragment);
        std::array<VkPipelineShaderStageCreateInfo,2> stages{};
        for(auto& s:stages){s.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;s.pName="main";}
        stages[0].stage=VK_SHADER_STAGE_VERTEX_BIT;stages[0].module=vs;
        stages[1].stage=VK_SHADER_STAGE_FRAGMENT_BIT;stages[1].module=fs;
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount=1;vp.scissorCount=1;
        const std::array<VkDynamicState,2> states{VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dyn.dynamicStateCount=uint32_t(states.size());dyn.pDynamicStates=states.data();
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode=VK_POLYGON_MODE_FILL;rs.cullMode=VK_CULL_MODE_NONE;rs.frontFace=VK_FRONT_FACE_COUNTER_CLOCKWISE;rs.lineWidth=1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable=VK_FALSE;ds.depthWriteEnable=VK_FALSE;
        VkPipelineColorBlendAttachmentState attachment{};
        attachment.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blend.attachmentCount=1;blend.pAttachments=&attachment;
        VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        gp.stageCount=uint32_t(stages.size());gp.pStages=stages.data();gp.pVertexInputState=&vi;
        gp.pInputAssemblyState=&ia;gp.pViewportState=&vp;gp.pDynamicState=&dyn;
        gp.pRasterizationState=&rs;gp.pMultisampleState=&ms;gp.pDepthStencilState=&ds;
        gp.pColorBlendState=&blend;gp.layout=layout_;gp.renderPass=pass;
        check(vkCreateGraphicsPipelines(device_,VK_NULL_HANDLE,1,&gp,nullptr,&next),"post graphics pipeline");
    }catch(...){if(vs)vkDestroyShaderModule(device_,vs,nullptr);if(fs)vkDestroyShaderModule(device_,fs,nullptr);throw;}
    vkDestroyShaderModule(device_,vs,nullptr);vkDestroyShaderModule(device_,fs,nullptr);
    if(pipeline_)vkDestroyPipeline(device_,pipeline_,nullptr);
    pipeline_=next;
}
void VulkanPostPipeline::initialize(VulkanFrameRuntime& runtime,std::span<const uint32_t> vert,std::span<const uint32_t> frag){
    if(device_||!runtime.device())throw std::invalid_argument("Invalid post pipeline init");
    device_=runtime.device();
    try{
        VkDescriptorSetLayoutBinding binding{0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        set.bindingCount=1;set.pBindings=&binding;
        check(vkCreateDescriptorSetLayout(device_,&set,nullptr,&setLayout_),"post descriptor layout");
        VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT,0,16};
        VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layout.setLayoutCount=1;layout.pSetLayouts=&setLayout_;layout.pushConstantRangeCount=1;layout.pPushConstantRanges=&push;
        check(vkCreatePipelineLayout(device_,&layout,nullptr,&layout_),"post pipeline layout");
        VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,uint32_t(frames_.size())};
        VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pool.maxSets=size.descriptorCount;pool.poolSizeCount=1;pool.pPoolSizes=&size;
        check(vkCreateDescriptorPool(device_,&pool,nullptr,&pool_),"post descriptor pool");
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool=pool_;alloc.descriptorSetCount=1;alloc.pSetLayouts=&setLayout_;
        for(auto& frame:frames_)check(vkAllocateDescriptorSets(device_,&alloc,&frame.set),"post descriptor set");
        VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sampler.minFilter=sampler.magFilter=VK_FILTER_LINEAR;
        sampler.addressModeU=sampler.addressModeV=sampler.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        check(vkCreateSampler(device_,&sampler,nullptr,&sampler_),"post sampler");
        recreate(runtime.renderPass(),vert,frag);
    }catch(...){shutdown();throw;}
}
void VulkanPostPipeline::clearImage(Slot& slot) noexcept{
    if(slot.view)vkDestroyImageView(device_,slot.view,nullptr);
    if(slot.image)vkDestroyImage(device_,slot.image,nullptr);
    if(slot.memory)freeTrackedMemory(device_,slot.memory);
    auto set=slot.set;slot={};slot.set=set;
}
void VulkanPostPipeline::prepare(VulkanFrameRuntime& runtime,const VulkanFrameRuntime::Frame& frame){
    auto& slot=frames_.at(frame.frameSlot);
    const auto format=runtime.colorFormat();
    if(slot.image&&slot.extent.width==frame.extent.width&&slot.extent.height==frame.extent.height&&slot.format==format)return;
    // The current frame slot has retired. Other slots retain their resources.
    clearImage(slot);
    try{
        VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        image.imageType=VK_IMAGE_TYPE_2D;image.format=format;
        image.extent={frame.extent.width,frame.extent.height,1};
        image.mipLevels=1;image.arrayLayers=1;image.samples=VK_SAMPLE_COUNT_1_BIT;
        image.tiling=VK_IMAGE_TILING_OPTIMAL;image.usage=VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;
        image.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateImage(device_,&image,nullptr,&slot.image),"post image");
        VkMemoryRequirements req{};vkGetImageMemoryRequirements(device_,slot.image,&req);
        VkPhysicalDeviceMemoryProperties props{};vkGetPhysicalDeviceMemoryProperties(runtime.physicalDevice(),&props);
        uint32_t heap=0;
        for(;heap<props.memoryTypeCount;++heap)
            if((req.memoryTypeBits&(1u<<heap))&&(props.memoryTypes[heap].propertyFlags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))break;
        if(heap==props.memoryTypeCount)throw std::runtime_error("No device-local memory for post image");
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize=req.size;alloc.memoryTypeIndex=heap;
        check(allocateTrackedMemory(runtime.physicalDevice(),device_,alloc,slot.memory),"post image memory");
        check(vkBindImageMemory(device_,slot.image,slot.memory,0),"post image bind");
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image=slot.image;view.viewType=VK_IMAGE_VIEW_TYPE_2D;view.format=format;
        view.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        check(vkCreateImageView(device_,&view,nullptr,&slot.view),"post image view");
        VkDescriptorImageInfo info{sampler_,slot.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet=slot.set;write.descriptorCount=1;write.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;write.pImageInfo=&info;
        vkUpdateDescriptorSets(device_,1,&write,0,nullptr);
        slot.extent=frame.extent;slot.format=format;
    }catch(...){clearImage(slot);throw;}
}
void VulkanPostPipeline::copy(VulkanFrameRuntime& runtime,const VulkanFrameRuntime::Frame& frame){
    auto& slot=frames_.at(frame.frameSlot);
    runtime.copySceneForPost(frame,slot.image,slot.populated);
    slot.populated=true;
}
void VulkanPostPipeline::draw(const VulkanFrameRuntime& runtime,const VulkanFrameRuntime::Frame& frame,int mode,float grain,float time)const{
    const auto format=runtime.colorFormat();
    struct Push {float grain,time;int32_t fxaa,srgb;};
    static_assert(sizeof(Push)==16);
    const Push push{grain,time,mode==1?1:0,format==VK_FORMAT_B8G8R8A8_SRGB||format==VK_FORMAT_R8G8B8A8_SRGB};
    const auto set=frames_.at(frame.frameSlot).set;
    const VkViewport vp{0,0,float(frame.extent.width),float(frame.extent.height),0,1};
    const VkRect2D rect{{0,0},frame.extent};
    vkCmdSetViewport(frame.cmd,0,1,&vp);vkCmdSetScissor(frame.cmd,0,1,&rect);
    vkCmdBindPipeline(frame.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline_);
    vkCmdBindDescriptorSets(frame.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,layout_,0,1,&set,0,nullptr);
    vkCmdPushConstants(frame.cmd,layout_,VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(push),&push);
    vkCmdDraw(frame.cmd,3,1,0,0);
}
void VulkanPostPipeline::shutdown() noexcept{
    if(!device_)return;
    for(auto& slot:frames_)clearImage(slot);
    if(pipeline_)vkDestroyPipeline(device_,pipeline_,nullptr);
    if(layout_)vkDestroyPipelineLayout(device_,layout_,nullptr);
    if(pool_)vkDestroyDescriptorPool(device_,pool_,nullptr);
    if(setLayout_)vkDestroyDescriptorSetLayout(device_,setLayout_,nullptr);
    if(sampler_)vkDestroySampler(device_,sampler_,nullptr);
    frames_={};pipeline_=nullptr;layout_=nullptr;pool_=nullptr;setLayout_=nullptr;sampler_=nullptr;device_=nullptr;
}
}
