// Standalone Vulkan compute integration smoke. Give the directory containing
// compiled voxel_misc_{count,emit}.comp.spv as the only argument.
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include "world/blocks/Glass_Panes.h"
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
    using namespace Glass_Panes;
    require((catalog.blocks[pane_first].flags&kVisualKindMask)==VisualShaped&&catalog.blocks[pane_first].shape==12,"registered pane");
    Context context;context.init();
    using Quad=std::array<uint32_t,8>;constexpr uint32_t capacity=1024;
    std::vector<uint32_t> words(16384),meta(8192);
    auto put=[&](unsigned x,unsigned y,unsigned z,unsigned id){
        auto i=index(x,y,z);words[i/2]|=id<<((i%2)*16);
    };
    for(unsigned y:{10u,11u}){
        for(unsigned x=4;x<=6;++x)put(x,y,8,uint32_t(pane_for((x+y)%colors)));
        put(3,y,8,uint32_t(Block_Types::Stone));put(7,y,8,uint32_t(glass_for(14)));
    }
    put(10,10,15,uint32_t(clear_pane));put(11,10,15,uint32_t(glass_for(11)));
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
    uint32_t count=0;alloc[6].read(0,&count,4);std::cout<<"Vulkan shaped count "<<count<<std::endl;require(count>=63&&count<100,"expected pane and full glass geometry");
    context.run([&](VkCommandBuffer cmd){mesher.recordEmit(cmd,1);});
    uint32_t emitted=0;alloc[6].read(0,&emitted,4);require(count==emitted,"count/emit exact");
    std::vector<Quad> quads(count);alloc[7].read(0,quads.data(),quads.size()*sizeof(Quad));
    unsigned paneCount=0;
    for(auto q:quads)if(pane(Block_Types(q[1])))++paneCount;
    require(paneCount==63,"exact pane faces without duplicate caps");
    for(unsigned x=4;x<=6;++x)for(unsigned y:{10u,11u}){
        std::array<unsigned,6> counts{};unsigned lo=64,hi=0;
        for(auto q:quads)if(q[2]==index(x,y,8)&&pane(Block_Types(q[1]))){
            const unsigned f=q[3]&7u;require(f<6,"face");++counts[f];
            if(f==4||f==5){lo=std::min(lo,q[4]&127u);hi=std::max(hi,q[5]&127u);}
        }
        require(counts[0]==0&&counts[1]==0&&counts[4]==3&&counts[5]==3&&counts[y==10?3:2]==3&&counts[y==10?2:3]==0,"no horizontal or vertical caps");
        require(lo==0&&hi==64,"full broad face coverage");
    }
    std::array<unsigned,6> counts{};
    for(auto q:quads)if(q[2]==index(10,10,15)&&pane(Block_Types(q[1])))++counts[q[3]&7u];
    require(counts[0]==0&&counts[1]==1&&counts[2]==2&&counts[3]==2&&counts[4]==2&&counts[5]==2,"connects to full colored glass");
    std::cout<<"PASS actual Vulkan 63 pane faces, no duplicate caps, joined full glass, count/emit exact.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
