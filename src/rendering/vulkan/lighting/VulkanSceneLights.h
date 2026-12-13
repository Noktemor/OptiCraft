#pragma once
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>

namespace OptiCraft::Vulkan {
// Small camera-local list. Baked voxel block-light is still authoritative for
// occlusion and the far field. Only the nearest emitters are shaded per pixel.
struct alignas(16) ScenePointLight {
    std::array<float,4> centerRadius{};     // xyz world, w radius
    std::array<float,4> colorIntensity{};  // RGB, w strength
};
static_assert(sizeof(ScenePointLight)==32);
struct alignas(16) SceneLightPacket {
    static constexpr uint32_t capacity=16;
    uint32_t count=0, animationTimeBits=0, floraDistanceChunks=0, chunkFadeBits=0;
    std::array<ScenePointLight,capacity> lights{};
};
static_assert(offsetof(SceneLightPacket,lights)==16);
static_assert(sizeof(SceneLightPacket)==528);

// The render-thread writes only the frame whose fence was just waited. Both
// graphics block pipelines share the SAME descriptor set in that frame.
class VulkanSceneLights {
public:
    ~VulkanSceneLights(){shutdown();}
    VulkanSceneLights()=default;
    VulkanSceneLights(const VulkanSceneLights&)=delete;
    VulkanSceneLights& operator=(const VulkanSceneLights&)=delete;
    void initialize(VkPhysicalDevice physical,VkDevice device){
        if(device_ || !physical || !device)throw std::invalid_argument("Invalid scene-light device");
        device_=device;
        try{
            VkDescriptorSetLayoutBinding binding{};
            binding.binding=0;binding.descriptorCount=1;
            binding.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            binding.stageFlags=VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
            VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
            layout.bindingCount=1;layout.pBindings=&binding;
            check(vkCreateDescriptorSetLayout(device_,&layout,nullptr,&layout_),"scene-light layout");
            VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,VulkanFrameRuntime::kFramesInFlight};
            VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            pool.maxSets=VulkanFrameRuntime::kFramesInFlight;
            pool.poolSizeCount=1;pool.pPoolSizes=&size;
            check(vkCreateDescriptorPool(device_,&pool,nullptr,&pool_),"scene-light pool");
            for(auto& frame:frames_){
                frame.buffer.create(physical,device_,sizeof(SceneLightPacket),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
                VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
                alloc.descriptorPool=pool_;alloc.descriptorSetCount=1;alloc.pSetLayouts=&layout_;
                check(vkAllocateDescriptorSets(device_,&alloc,&frame.set),"scene-light set");
                VkDescriptorBufferInfo info{frame.buffer.buffer(),0,sizeof(SceneLightPacket)};
                VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                write.dstSet=frame.set;write.dstBinding=0;
                write.descriptorCount=1;write.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                write.pBufferInfo=&info;vkUpdateDescriptorSets(device_,1,&write,0,nullptr);
            }
        }catch(...){shutdown();throw;}
    }
    void upload(uint32_t frameSlot,std::span<const ScenePointLight> lights,float animationTime=0.f,uint32_t floraDistance=0,float chunkFade=0.f){
        if(frameSlot>=frames_.size()||!device_)throw std::out_of_range("Scene-light frame");
        SceneLightPacket packet{};
        packet.animationTimeBits=std::bit_cast<uint32_t>(std::isfinite(animationTime)?animationTime:0.f);
        packet.floraDistanceChunks=floraDistance;
        packet.chunkFadeBits=std::bit_cast<uint32_t>(std::isfinite(chunkFade)?std::max(0.f,chunkFade):0.f);
        packet.count=uint32_t(std::min<size_t>(lights.size(),packet.lights.size()));
        std::copy_n(lights.data(),packet.count,packet.lights.begin());
        frames_[frameSlot].buffer.write(0,&packet,sizeof(packet));
    }
    VkDescriptorSetLayout layout()const noexcept{return layout_;}
    VkDescriptorSet set(uint32_t frameSlot)const noexcept{return frames_[frameSlot].set;}
    void shutdown()noexcept{
        for(auto& frame:frames_){frame.buffer.destroy();frame.set=VK_NULL_HANDLE;}
        if(pool_ && device_)vkDestroyDescriptorPool(device_,pool_,nullptr);
        if(layout_ && device_)vkDestroyDescriptorSetLayout(device_,layout_,nullptr);
        device_=VK_NULL_HANDLE;pool_=VK_NULL_HANDLE;layout_=VK_NULL_HANDLE;
    }
private:
    static void check(VkResult result,const char* what){
        if(result!=VK_SUCCESS)throw VulkanBufferError(result,what);
    }
    struct Frame {VulkanDeviceBuffer buffer;VkDescriptorSet set=VK_NULL_HANDLE;};
    VkDevice device_=VK_NULL_HANDLE;
    VkDescriptorSetLayout layout_=VK_NULL_HANDLE;
    VkDescriptorPool pool_=VK_NULL_HANDLE;
    std::array<Frame,VulkanFrameRuntime::kFramesInFlight> frames_{};
};
} // namespace OptiCraft::Vulkan
