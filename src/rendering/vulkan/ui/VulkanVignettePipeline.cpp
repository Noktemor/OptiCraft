#include "rendering/vulkan/ui/VulkanVignettePipeline.h"
#include <array>
#include <stdexcept>
#include <string>

namespace OptiCraft::Vulkan {
namespace {
void check(VkResult r,const char* operation){
    if(r!=VK_SUCCESS)throw std::runtime_error(std::string(operation)+" failed: "+std::to_string(int(r)));
}
VkShaderModule module(VkDevice device,std::span<const uint32_t> spirv){
    if(spirv.empty()||spirv.front()!=0x07230203u)
        throw std::invalid_argument("Invalid vignette SPIR-V");
    VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize=spirv.size_bytes();info.pCode=spirv.data();
    VkShaderModule result=VK_NULL_HANDLE;
    check(vkCreateShaderModule(device,&info,nullptr,&result),"vignette shader");
    return result;
}
}
void VulkanVignettePipeline::initialize(VkDevice device,VkRenderPass pass,
        std::span<const uint32_t> vertex,std::span<const uint32_t> fragment){
    if(device_||!device||!pass)throw std::invalid_argument("Invalid vignette pipeline init");
    device_=device;
    try{
        VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(float)};
        VkPipelineLayoutCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        info.pushConstantRangeCount=1;info.pPushConstantRanges=&push;
        check(vkCreatePipelineLayout(device_,&info,nullptr,&layout_),"vignette layout");
        recreate(pass,vertex,fragment);
    }catch(...){shutdown();throw;}
}
void VulkanVignettePipeline::recreate(VkRenderPass pass,
        std::span<const uint32_t> vertex,std::span<const uint32_t> fragment){
    if(!device_||!layout_||!pass)throw std::invalid_argument("Invalid vignette pipeline recreate");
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
        attachment.blendEnable=VK_TRUE;
        attachment.srcColorBlendFactor=VK_BLEND_FACTOR_SRC_ALPHA;
        attachment.dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        attachment.colorBlendOp=VK_BLEND_OP_ADD;
        attachment.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;
        attachment.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        attachment.alphaBlendOp=VK_BLEND_OP_ADD;
        attachment.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blend.attachmentCount=1;blend.pAttachments=&attachment;
        VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        gp.stageCount=uint32_t(stages.size());gp.pStages=stages.data();gp.pVertexInputState=&vi;
        gp.pInputAssemblyState=&ia;gp.pViewportState=&vp;gp.pDynamicState=&dyn;
        gp.pRasterizationState=&rs;gp.pMultisampleState=&ms;gp.pDepthStencilState=&ds;
        gp.pColorBlendState=&blend;gp.layout=layout_;gp.renderPass=pass;
        check(vkCreateGraphicsPipelines(device_,VK_NULL_HANDLE,1,&gp,nullptr,&next),"vignette graphics pipeline");
    }catch(...){if(vs)vkDestroyShaderModule(device_,vs,nullptr);if(fs)vkDestroyShaderModule(device_,fs,nullptr);throw;}
    vkDestroyShaderModule(device_,vs,nullptr);vkDestroyShaderModule(device_,fs,nullptr);
    if(pipeline_)vkDestroyPipeline(device_,pipeline_,nullptr);
    pipeline_=next;
}
void VulkanVignettePipeline::draw(const VulkanFrameRuntime::Frame& frame,float strength)const{
    if(!pipeline_||!frame.cmd||!frame.extent.width||!frame.extent.height||strength<=0.0f)return;
    const VkViewport vp{0,0,float(frame.extent.width),float(frame.extent.height),0,1};
    const VkRect2D scissor{{0,0},frame.extent};
    vkCmdSetViewport(frame.cmd,0,1,&vp);
    vkCmdSetScissor(frame.cmd,0,1,&scissor);
    vkCmdBindPipeline(frame.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline_);
    vkCmdPushConstants(frame.cmd,layout_,VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(strength),&strength);
    vkCmdDraw(frame.cmd,3,1,0,0);
}
void VulkanVignettePipeline::shutdown()noexcept{
    if(!device_)return;
    if(pipeline_)vkDestroyPipeline(device_,pipeline_,nullptr);
    if(layout_)vkDestroyPipelineLayout(device_,layout_,nullptr);
    pipeline_=VK_NULL_HANDLE;layout_=VK_NULL_HANDLE;device_=VK_NULL_HANDLE;
}
}
