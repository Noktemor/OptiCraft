#pragma once
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include "rendering/weather/Wet_Surface.h"
#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <glm/vec4.hpp>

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
    float cloudiness=0.f; // std430 after the point lights; keep the old offsets
    float farWaterRange=0.f; // previous padding, 0 disables optical transition
    Wet_Surface::Frame wet;
    std::array<int32_t,4> chestHeader{};
    std::array<std::array<int32_t,4>,4> chestCells{};
};
static_assert(offsetof(SceneLightPacket,lights)==16);
static_assert(offsetof(SceneLightPacket,cloudiness)==528);
static_assert(offsetof(SceneLightPacket,farWaterRange)==532);
static_assert(offsetof(SceneLightPacket,wet)==544);
static_assert(offsetof(SceneLightPacket,chestHeader)==1584);
static_assert(offsetof(SceneLightPacket,chestCells)==1600);
static_assert(sizeof(SceneLightPacket)==1664);

// The render-thread writes only the frame whose fence was just waited. Both
// graphics block pipelines share the SAME descriptor set in that frame.
class VulkanSceneLights {
public:
    ~VulkanSceneLights(){shutdown();}
    VulkanSceneLights()=default;
    VulkanSceneLights(const VulkanSceneLights&)=delete;
    VulkanSceneLights& operator=(const VulkanSceneLights&)=delete;
    void initialize(VkPhysicalDevice physical,VkDevice device,const VkDescriptorImageInfo& cloudMask){
        if(device_ || !physical || !device)throw std::invalid_argument("Invalid scene-light device");
        device_=device;
        try{
            const std::array<VkDescriptorSetLayoutBinding,2> bindings{{
                {0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,nullptr},
                {1,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr}
            }};
            VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
            layout.bindingCount=uint32_t(bindings.size());layout.pBindings=bindings.data();
            check(vkCreateDescriptorSetLayout(device_,&layout,nullptr,&layout_),"scene-light layout");
            const std::array<VkDescriptorPoolSize,2> sizes{{
                {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,VulkanFrameRuntime::kFramesInFlight},
                {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,VulkanFrameRuntime::kFramesInFlight}
            }};
            VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            pool.maxSets=VulkanFrameRuntime::kFramesInFlight;
            pool.poolSizeCount=uint32_t(sizes.size());pool.pPoolSizes=sizes.data();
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
                VkWriteDescriptorSet texture{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                texture.dstSet=frame.set;texture.dstBinding=1;
                texture.descriptorCount=1;texture.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                texture.pImageInfo=&cloudMask;vkUpdateDescriptorSets(device_,1,&texture,0,nullptr);
            }
        }catch(...){shutdown();throw;}
    }
    void upload(uint32_t frameSlot,std::span<const ScenePointLight> lights,float animationTime=0.f,uint32_t floraDistance=0,float chunkFade=0.f,float cloudiness=0.f,const Wet_Surface::Frame& wet={},std::span<const glm::ivec4> chestClip={},float farWaterRange=0.f){
        if(frameSlot>=frames_.size()||!device_)throw std::out_of_range("Scene-light frame");
        SceneLightPacket packet{};
        packet.animationTimeBits=std::bit_cast<uint32_t>(std::isfinite(animationTime)?animationTime:0.f);
        packet.floraDistanceChunks=floraDistance;
        packet.chunkFadeBits=std::bit_cast<uint32_t>(std::isfinite(chunkFade)?std::max(0.f,chunkFade):0.f);
        packet.cloudiness=std::isfinite(cloudiness)?std::clamp(cloudiness,0.f,1.f):0.f;
        packet.farWaterRange=std::isfinite(farWaterRange)?std::max(0.f,farWaterRange):0.f;
        packet.wet=wet;
        packet.chestHeader[0]=static_cast<int32_t>(std::min(chestClip.size(),packet.chestCells.size()));
        for(int32_t i=0;i<packet.chestHeader[0];++i){
            const auto& cell=chestClip[i];
            packet.chestCells[i]={cell.x,cell.y,cell.z,cell.w};
        }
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
