#pragma once
#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#include "utils/concurrency/Render_Worker_Pool.h"
#include <array>
#include <exception>
#include <memory>
#include <stdexcept>

namespace OptiCraft::Vulkan {
// Each frame slot owns independent command pools; only reset after its fence retires.
// Workers never submit to a VkQueue or mutate frame-local descriptors.
class VulkanParallelPass {
    static constexpr size_t groups=5;
    struct Slot {VkCommandPool pool{};VkCommandBuffer cmd{};};
    std::array<std::array<Slot,groups>,VulkanFrameRuntime::kFramesInFlight> slots_{};
    std::unique_ptr<Render_Worker_Pool> workers_;
    VkDevice device_{};
public:
    ~VulkanParallelPass(){shutdown();}
    void initialize(VulkanFrameRuntime& runtime){
        device_=runtime.device();
        workers_=std::make_unique<Render_Worker_Pool>();
        if(!available())return;
        for(auto& frame:slots_)for(auto& s:frame){
            VkCommandPoolCreateInfo p{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
            p.flags=VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;p.queueFamilyIndex=runtime.graphicsQueueFamily();
            if(vkCreateCommandPool(device_,&p,nullptr,&s.pool)!=VK_SUCCESS)throw std::runtime_error("parallel draw pool");
            VkCommandBufferAllocateInfo a{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
            a.commandPool=s.pool;a.level=VK_COMMAND_BUFFER_LEVEL_SECONDARY;a.commandBufferCount=1;
            if(vkAllocateCommandBuffers(device_,&a,&s.cmd)!=VK_SUCCESS)throw std::runtime_error("parallel draw buffer");
        }
    }
    bool available()const noexcept{return workers_&&workers_->worker_count();}
    template<class Draw>void record(const VulkanFrameRuntime::Frame& frame,VkRenderPass pass,Draw&& draw){
        auto& slots=slots_.at(frame.frameSlot);
        std::array<std::exception_ptr,groups> errors{};
        std::array<VkCommandBuffer,groups> commands{};
        workers_->parallel_for(groups,2,[&](size_t i){try{
            auto& s=slots[i];
            if(vkResetCommandPool(device_,s.pool,0)!=VK_SUCCESS)throw std::runtime_error("parallel draw reset");
            VkCommandBufferInheritanceInfo inherit{VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO};
            inherit.renderPass=pass;inherit.subpass=0;inherit.framebuffer=frame.framebuffer;
            VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT|VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT;begin.pInheritanceInfo=&inherit;
            if(vkBeginCommandBuffer(s.cmd,&begin)!=VK_SUCCESS)throw std::runtime_error("parallel draw begin");
            const VkViewport vp{0,0,float(frame.extent.width),float(frame.extent.height),0,1};
            const VkRect2D scissor{{0,0},frame.extent};
            vkCmdSetViewport(s.cmd,0,1,&vp);vkCmdSetScissor(s.cmd,0,1,&scissor);
            auto target=frame;target.cmd=s.cmd;draw(i,target);
            if(vkEndCommandBuffer(s.cmd)!=VK_SUCCESS)throw std::runtime_error("parallel draw end");
            commands[i]=s.cmd;
        }catch(...){errors[i]=std::current_exception();}});
        for(auto& error:errors)if(error)std::rethrow_exception(error);
        vkCmdExecuteCommands(frame.cmd,uint32_t(groups),commands.data());
    }
    void shutdown()noexcept{
        workers_.reset();
        for(auto& frame:slots_)for(auto& s:frame){if(s.pool)vkDestroyCommandPool(device_,s.pool,nullptr);s={};}
        device_=VK_NULL_HANDLE;
    }
};
}
