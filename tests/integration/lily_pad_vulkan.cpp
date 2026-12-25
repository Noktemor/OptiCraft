// Standalone Vulkan compute integration smoke. Give the directory containing
// compiled voxel_misc_{count,emit}.comp.spv as the only argument.
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include "world/blocks/Lily_Pad.h"
#include "rendering/vulkan/resources/VulkanBlockCatalog.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <set>
#include "rendering/vulkan/meshing/VulkanMiscMesher.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace OptiCraft::Vulkan;
namespace {
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
void vk(VkResult result){require(result==VK_SUCCESS,"Vulkan call failed");}
struct Context {
    VkInstance instance{};
    VkPhysicalDevice physical{};
    VkDevice device{};
    VkQueue queue{};
    VkCommandPool pool{};
    VkCommandBuffer cmd{};
    ~Context(){
        if(device)vkDeviceWaitIdle(device);
        if(pool)vkDestroyCommandPool(device,pool,nullptr);
        if(device)vkDestroyDevice(device,nullptr);
        if(instance)vkDestroyInstance(instance,nullptr);
    }
    void init(){
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.apiVersion=VK_API_VERSION_1_2;
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ci.pApplicationInfo=&app;
        vk(vkCreateInstance(&ci,nullptr,&instance));
        uint32_t n=0;vk(vkEnumeratePhysicalDevices(instance,&n,nullptr));
        std::vector<VkPhysicalDevice> devices(n);vk(vkEnumeratePhysicalDevices(instance,&n,devices.data()));
        for(auto p:devices){
            uint32_t q=0;vkGetPhysicalDeviceQueueFamilyProperties(p,&q,nullptr);
            std::vector<VkQueueFamilyProperties> prop(q);vkGetPhysicalDeviceQueueFamilyProperties(p,&q,prop.data());
            for(uint32_t i=0;i<q;++i)if(prop[i].queueFlags&VK_QUEUE_COMPUTE_BIT){
                float priority=1.f;
                VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
                queueInfo.queueFamilyIndex=i;queueInfo.queueCount=1;queueInfo.pQueuePriorities=&priority;
                VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};di.queueCreateInfoCount=1;di.pQueueCreateInfos=&queueInfo;
                vk(vkCreateDevice(p,&di,nullptr,&device));physical=p;vkGetDeviceQueue(device,i,0,&queue);
                VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
                pi.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;pi.queueFamilyIndex=i;
                vk(vkCreateCommandPool(device,&pi,nullptr,&pool));
                VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
                ai.commandPool=pool;ai.commandBufferCount=1;ai.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
                vk(vkAllocateCommandBuffers(device,&ai,&cmd));
                return;
            }
        }
        require(false,"no Vulkan compute device");
    }
    template<class Record> void run(Record record){
        vk(vkResetCommandBuffer(cmd,0));
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        vk(vkBeginCommandBuffer(cmd,&bi));record(cmd);
        VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mb.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;mb.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_HOST_BIT,0,1,&mb,0,nullptr,0,nullptr);
        vk(vkEndCommandBuffer(cmd));
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.commandBufferCount=1;si.pCommandBuffers=&cmd;
        vk(vkQueueSubmit(queue,1,&si,VK_NULL_HANDLE));vk(vkQueueWaitIdle(queue));
    }
};
std::vector<uint32_t> readSpv(const std::filesystem::path& path){
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    const auto size=f.tellg();require(size>0&&size%4==0,"missing/malformed SPIR-V");
    std::vector<uint32_t> code(static_cast<size_t>(size)/4);
    f.seekg(0);require(bool(f.read(reinterpret_cast<char*>(code.data()),size)),"SPIR-V read failed");
    return code;
}
constexpr unsigned index(unsigned x,unsigned y,unsigned z){return (y*32+z)*32+x;}
}
int main(int argc,char**argv)try{
    require(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"shaders/assets");
    auto catalog=GpuBlockCatalog::build(Block_Registry::get_instance());
    const uint32_t pad=uint32_t(Lily_Pad::block);
    require((catalog.blocks[pad].flags&kVisualKindMask)==VisualShaped&&catalog.blocks[pad].shape==51,"actual registered shaped pad");
    Context context;context.init();
    using Quad=std::array<uint32_t,8>;constexpr uint32_t capacity=1024;
    std::vector<uint32_t> words(16384),meta(8192);
    auto put=[&](unsigned x,unsigned y,unsigned z,unsigned id){
        auto i=index(x,y,z);words[i/2]|=id<<((i%2)*16);
    };
    put(8,10,8,pad);put(9,10,8,7);put(20,10,20,pad);
    GpuMiscSlot slot{};slot.source={0,0,0,capacity};
    std::array<VulkanDeviceBuffer,11> alloc;GpuMiscBuffers buffers;
    buffers.byteSizes={words.size()*4,meta.size()*4,sizeof(slot),catalog.blocks.size()*sizeof(GpuBlockVisual),
        catalog.shapeIndex.size()*sizeof(GpuShapeIndex),catalog.shapeBoxes.size()*sizeof(GpuShapeBox),
        4,capacity*sizeof(Quad),4,catalog.faces.size()*sizeof(GpuFaceUv),4};
    for(unsigned i=0;i<alloc.size();++i){
        alloc[i].create(context.physical,context.device,buffers.byteSizes[i],VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        buffers.buffers[i]=alloc[i].buffer();std::vector<char> zero(buffers.byteSizes[i]);alloc[i].write(0,zero.data(),zero.size());
    }
    alloc[0].write(0,words.data(),words.size()*4);alloc[1].write(0,meta.data(),meta.size()*4);alloc[2].write(0,&slot,sizeof(slot));
    alloc[3].write(0,catalog.blocks.data(),buffers.byteSizes[3]);alloc[4].write(0,catalog.shapeIndex.data(),buffers.byteSizes[4]);
    alloc[5].write(0,catalog.shapeBoxes.data(),buffers.byteSizes[5]);alloc[9].write(0,catalog.faces.data(),buffers.byteSizes[9]);
    const uint32_t zero=0;alloc[8].write(0,&zero,4);
    auto directory=std::filesystem::path(argv[1]);VulkanMiscMesher mesher;
    mesher.initialize(context.physical,context.device,buffers,readSpv(directory/"voxel_misc_count.comp.spv"),readSpv(directory/"voxel_misc_emit.comp.spv"));
    context.run([&](VkCommandBuffer cmd){mesher.recordCount(cmd,1);});
    uint32_t count=0;alloc[6].read(0,&count,4);require(count==28,"12 leaf faces + 16 exposed water faces");
    context.run([&](VkCommandBuffer cmd){mesher.recordEmit(cmd,1);});
    uint32_t emitted=0;alloc[6].read(0,&emitted,4);require(count==emitted,"count/emit exact");
    std::vector<Quad> quads(count);alloc[7].read(0,quads.data(),quads.size()*sizeof(Quad));
    for(auto cell:{index(8,10,8),index(20,10,20)}){
        std::set<unsigned> leaf,water;for(auto q:quads)if(q[2]==cell){
            const auto face=q[3]&7u;
            if(q[1]==pad){leaf.insert(face);require(q[4]==(4u|(56u<<7u)|(4u<<14u))&&q[5]==(60u|(58u<<7u)|(60u<<14u)),"exact leaf box");}
            if(q[1]==7){water.insert(face);if(face==2)require(q[7]==0xdfffdfffu,"waterline on pad cell");}
        }
        require(leaf==std::set<unsigned>{0,1,2,3,4,5},"six exact leaf faces");
        require(water.contains(2)&&water.size()==(cell==index(8,10,8)?5u:6u),"water retains all exposed faces under pad");
        if(cell==index(8,10,8))require(!water.contains(0),"no internal water face at pad/source seam");
    }
    for(auto q:quads)if(q[2]==index(9,10,8)&&q[1]==7)require((q[3]&7u)!=1u,"no internal source face");
    std::cout<<"PASS actual Vulkan material, 12 lily faces, 16 water faces, free waterline and joined seam.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
