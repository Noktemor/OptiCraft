#include "rendering/vulkan/ui/VulkanSkyPipeline.h"
#include <array>
#include <stdexcept>
#include <string>

namespace OptiCraft::Vulkan {
namespace {
void check(VkResult r,const char* name){
    if(r!=VK_SUCCESS)throw std::runtime_error(std::string(name)+" VkResult="+std::to_string(int(r)));
}
VkShaderModule module(VkDevice device,std::span<const uint32_t> code){
    if(code.empty()||code.front()!=0x07230203u)throw std::invalid_argument("Invalid sky shader SPIR-V");
    VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize=code.size_bytes();info.pCode=code.data();VkShaderModule result=VK_NULL_HANDLE;
    check(vkCreateShaderModule(device,&info,nullptr,&result),"sky shader module");return result;
}
}
void VulkanSkyPipeline::initialize(VkDevice device,VkRenderPass pass,
        std::span<const uint32_t> vertex,std::span<const uint32_t> fragment){
    if(device_||!device||!pass)throw std::invalid_argument("Invalid sky pipeline init");
    device_=device;
    try{
        VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(SkyScreenBodies)};
        VkPipelineLayoutCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        info.pushConstantRangeCount=1;info.pPushConstantRanges=&push;
        check(vkCreatePipelineLayout(device_,&info,nullptr,&layout_),"sky pipeline layout");
        recreate(pass,vertex,fragment);
    }catch(...){shutdown();throw;}
}
void VulkanSkyPipeline::recreate(VkRenderPass pass,
        std::span<const uint32_t> vertex,std::span<const uint32_t> fragment){
    if(!device_||!layout_||!pass)throw std::invalid_argument("Invalid sky pipeline recreate");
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
        const std::array<VkDynamicState,2> dynamic{VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dyn.dynamicStateCount=2;dyn.pDynamicStates=dynamic.data();
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode=VK_POLYGON_MODE_FILL;rs.cullMode=VK_CULL_MODE_NONE;
        rs.frontFace=VK_FRONT_FACE_COUNTER_CLOCKWISE;rs.lineWidth=1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable=VK_FALSE;ds.depthWriteEnable=VK_FALSE;
        VkPipelineColorBlendAttachmentState att{};
        att.blendEnable=VK_TRUE;att.srcColorBlendFactor=VK_BLEND_FACTOR_SRC_ALPHA;
        att.dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        att.colorBlendOp=VK_BLEND_OP_ADD;att.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;
        att.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        att.alphaBlendOp=VK_BLEND_OP_ADD;
        att.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blend.attachmentCount=1;blend.pAttachments=&att;
        VkGraphicsPipelineCreateInfo pipe{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        pipe.stageCount=2;pipe.pStages=stages.data();pipe.pVertexInputState=&vi;
        pipe.pInputAssemblyState=&ia;pipe.pViewportState=&vp;pipe.pRasterizationState=&rs;
        pipe.pMultisampleState=&ms;pipe.pDepthStencilState=&ds;pipe.pColorBlendState=&blend;
        pipe.pDynamicState=&dyn;pipe.layout=layout_;pipe.renderPass=pass;
        check(vkCreateGraphicsPipelines(device_,VK_NULL_HANDLE,1,&pipe,nullptr,&next),"sky graphics pipeline");
    }catch(...){if(vs)vkDestroyShaderModule(device_,vs,nullptr);if(fs)vkDestroyShaderModule(device_,fs,nullptr);throw;}
    vkDestroyShaderModule(device_,vs,nullptr);vkDestroyShaderModule(device_,fs,nullptr);
    if(pipeline_)vkDestroyPipeline(device_,pipeline_,nullptr);pipeline_=next;
}
void VulkanSkyPipeline::draw(const VulkanFrameRuntime::Frame& frame,const SkyScreenBodies& bodies)const{
    if(!pipeline_||!frame.cmd||!frame.extent.width||!frame.extent.height||
       (bodies.phases[0]<=0.0f&&bodies.phases[2]<=0.0f&&bodies.extra[1]<=0.0f&&bodies.extra[2]<=0.0f&&bodies.extra[3]<=0.0f))return;
    VkViewport viewport{0,0,float(frame.extent.width),float(frame.extent.height),0,1};
    VkRect2D rect{{0,0},frame.extent};
    vkCmdSetViewport(frame.cmd,0,1,&viewport);vkCmdSetScissor(frame.cmd,0,1,&rect);
    vkCmdBindPipeline(frame.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline_);
    vkCmdPushConstants(frame.cmd,layout_,VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(bodies),&bodies);
    vkCmdDraw(frame.cmd,3,1,0,0);
}
void VulkanSkyPipeline::shutdown() noexcept{
    if(!device_)return;
    if(pipeline_)vkDestroyPipeline(device_,pipeline_,nullptr);
    if(layout_)vkDestroyPipelineLayout(device_,layout_,nullptr);
    pipeline_=VK_NULL_HANDLE;layout_=VK_NULL_HANDLE;device_=VK_NULL_HANDLE;
}
}
