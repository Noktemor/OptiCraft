#include "world/generation/Dimensions_FP32.h"
#include "world/generation/Gpu_Dimension_Data.h"
#include "world/structures/Rift_Loot.h"
#include <array>
#include <cassert>
#include <iostream>
#include <memory>
#include <set>

#ifdef RIFT_VULKAN_PARITY
#include "rendering/vulkan/worldgen/VulkanColumnMaterialRuntime.h"
#include <algorithm>
using namespace OptiCraft::Vulkan;

static void vk_ok(VkResult result) {
    if (result!=VK_SUCCESS) throw std::runtime_error("Vulkan: "+std::to_string(result));
}
struct Vulkan_Run {
    VkInstance instance{};
    VkDevice device{};
    VkPhysicalDevice physical{};
    VkQueue queue{};
    VkCommandPool pool{};
    VkCommandBuffer command{};
    VulkanColumnMaterialRuntime runtime;
    VulkanDeviceBuffer readback;
    bool initialize(const char* shaders) {
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.apiVersion=VK_API_VERSION_1_2;
        VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ii.pApplicationInfo=&app;
        if(vkCreateInstance(&ii,nullptr,&instance)!=VK_SUCCESS)return false;
        uint32_t count=0;vk_ok(vkEnumeratePhysicalDevices(instance,&count,nullptr));
        std::vector<VkPhysicalDevice> devices(count);vk_ok(vkEnumeratePhysicalDevices(instance,&count,devices.data()));
        for(const auto p:devices) {
            uint32_t n=0;vkGetPhysicalDeviceQueueFamilyProperties(p,&n,nullptr);
            std::vector<VkQueueFamilyProperties> families(n);vkGetPhysicalDeviceQueueFamilyProperties(p,&n,families.data());
            const auto f=std::find_if(families.begin(),families.end(),[](auto q){return q.queueFlags&VK_QUEUE_COMPUTE_BIT;});
            if(f==families.end())continue;
            const uint32_t index=uint32_t(f-families.begin());float priority=1;
            VkDeviceQueueCreateInfo qc{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qc.queueFamilyIndex=index;qc.queueCount=1;qc.pQueuePriorities=&priority;
            VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qc;
            vk_ok(vkCreateDevice(p,&dc,nullptr,&device));physical=p;vkGetDeviceQueue(device,index,0,&queue);
            VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pc.queueFamilyIndex=index;pc.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
            vk_ok(vkCreateCommandPool(device,&pc,nullptr,&pool));
            VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ai.commandPool=pool;ai.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ai.commandBufferCount=1;
            vk_ok(vkAllocateCommandBuffers(device,&ai,&command));
            runtime.initialize(physical,device,shaders);
            readback.create(physical,device,2*65536,VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
            return true;
        }
        return false;
    }
    ~Vulkan_Run(){
        if(device)vkDeviceWaitIdle(device);
        readback.destroy();runtime.shutdown();
        if(pool)vkDestroyCommandPool(device,pool,nullptr);
        if(device)vkDestroyDevice(device,nullptr);
        if(instance)vkDestroyInstance(instance,nullptr);
    }
    std::vector<uint32_t> column(const char* shaders,const Gpu_Dimension_Data& data,const Dimension_Info& dim,int x,int z,uint32_t seed) {
        vk_ok(vkResetCommandBuffer(command,0));
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};vk_ok(vkBeginCommandBuffer(command,&bi));
        const std::array<int32_t,2> levels{1,2};
        assert(runtime.recordDimension(command,shaders,data,x,z,levels,dim,seed));
        const auto output=runtime.result();assert(output.bytes==2*65536);
        VkBufferCopy copy{output.offset,0,output.bytes};vkCmdCopyBuffer(command,output.buffer,readback.buffer(),1,&copy);
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,nullptr,0,nullptr);
        vk_ok(vkEndCommandBuffer(command));
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.commandBufferCount=1;si.pCommandBuffers=&command;
        vk_ok(vkQueueSubmit(queue,1,&si,VK_NULL_HANDLE));vk_ok(vkQueueWaitIdle(queue));
        auto cert=runtime.certificates();assert(cert.size()==2&&cert[0]&&cert[1]);
        std::vector<uint32_t> words(2*16384);readback.read(0,words.data(),output.bytes);runtime.retire();return words;
    }
};
#endif

int main(int argc,char** argv) {
#ifdef RIFT_VULKAN_PARITY
    if(argc!=2)return 2;
    Vulkan_Run vulkan;
    if(!vulkan.initialize(argv[1]))return 77;
#endif
    unsigned checked=0;
    for(const uint32_t seed:{123u,92101u,0xffffffffu}) {
        const std::unique_ptr<OpenSimplexEnv,decltype(&freeOpenSimplexEnv)> env(initOpenSimplex(),freeOpenSimplexEnv);
        const std::unique_ptr<OpenSimplexGradients,decltype(&freeOpenSimplexGradients)> field(newOpenSimplexGradients(env.get(),seed),freeOpenSimplexGradients);
        std::array<const OpenSimplexGradients*,8> fields{};fields.fill(field.get());
        auto climates=std::make_unique<Gpu_Climate_Tables>();
        assert(Gpu_Climate_Tables::build(env.get(),fields,*climates));
        Worldgen_FP32::Climate climate(*climates);
        Gpu_Noise_Tables noise;
        assert(export_noise_tables(env.get(),field.get(),noise));
        Worldgen_FP32::Dimensions cpu(climate,noise,noise);
        Dimension_Info dim;dim.terrain=Terrain_Mode::End;
        const std::array<uint32_t,23> palette{
          0,0,0,uint32_t(Block_Types::Basalt),0,uint32_t(Block_Types::End_Stone),uint32_t(Block_Types::Obsidian),
          0,0,0,0,0,0,0,0,0,0,0,uint32_t(Block_Types::Glow_Shard),0,
          uint32_t(Block_Types::Chest),uint32_t(Block_Types::Cloud_Stone),uint32_t(Block_Types::Crafting_Table)};
        assert(cpu.dimensionEndShape(0,0,seed).island);
        assert(cpu.dimensionEndBlock(cpu.dimensionEndShape(48,0,seed),84,palette)==uint32_t(Block_Types::Obsidian));
        for(int x=-1000;x<=1000;++x)for(int z=-1000;z<=1000;z+=89)
            if(x*x+z*z<=1000000&&x*x+z*z>=340*340) {
                auto s=cpu.dimensionEndShape(x,z,seed);assert(!s.island&&!s.rift);
            }

        struct Site {int x,z;};
        std::array<Site,5> sites{};
        for(int cz=-16;cz<=16;++cz)for(int cx=-16;cx<=16;++cx){
            const uint32_t h=seed^(uint32_t(cx)*0x9e3779b9u)^(uint32_t(cz)*0x85ebca6bu);
            const uint32_t a=h^(h>>16);
            const int x=cx*105+31+int((a>>8)%43),z=cz*105+31+int((a>>17)%43);
            const auto kind=cpu.dimensionRiftKind(cpu.dimensionEndShape(x,z,seed).rift);
            if(kind&&!sites[kind].x&&!sites[kind].z)sites[kind]={x,z};
        }
        if(seed==123)sites[1]={-1407,-353}; // Preserve the previous world fixture.
#ifdef RIFT_VULKAN_PARITY
        Gpu_Dimension_Data data;assert(data.build(env.get(),field.get(),field.get(),*climates,dim));
#endif
        for(unsigned kind=1;kind<=4;++kind){
            const auto [cx,cz]=sites[kind];
            assert(cx||cz);
            const int chest_y=kind==3?64:kind==4?84:71;
            const int x0=cpu.dimFloorDiv(cx-17,32),z0=cpu.dimFloorDiv(cz-17,32);
            const int x1=cpu.dimFloorDiv(cx+17,32),z1=cpu.dimFloorDiv(cz+17,32);
            unsigned chests=0,lights=0,carved=0,tables=0;
            int chest_x=0,chest_z=0;
            for(int bz=z1;bz>=z0;--bz)for(int bx=x1;bx>=x0;--bx) {
#ifdef RIFT_VULKAN_PARITY
                const auto words=vulkan.column(argv[1],data,dim,bx,bz,seed);
#endif
                for(int z=0;z<32;++z)for(int x=0;x<32;++x) {
                    const int wx=bx*32+x,wz=bz*32+z;
                    const auto shape=cpu.dimensionEndShape(wx,wz,seed);
                    const bool local=std::abs(wx-cx)<=17&&std::abs(wz-cz)<=17;
                    for(int y=32;y<96;++y) {
                        auto block=cpu.dimensionEndBlock(shape,y,palette);
                        if(local){
                            lights+=block==uint32_t(Block_Types::Glow_Shard);
                            tables+=block==uint32_t(Block_Types::Crafting_Table);
                            carved+=cpu.dimensionRiftVoxel(shape.rift,y)==31u&&float(y)<=shape.top&&float(y)>=shape.bottom;
                            if(block==uint32_t(Block_Types::Chest)) {
                                ++chests;chest_x=wx;chest_z=wz;assert(y==chest_y);
                                assert(cpu.dimensionEndBlock(shape,y+1,palette)==0u);
                                assert(cpu.dimensionEndBlock(shape,y-1,palette)!=0u);
                            }
                        }
#ifdef RIFT_VULKAN_PARITY
                        const size_t index=size_t(y-32)*1024+size_t(z)*32+x;
                        assert(block==((words[index/2]>>((index&1)*16))&65535u));
#endif
                        ++checked;
                    }
                }
            }
            assert(chests==1&&lights>0);
            assert(kind!=2||tables==1);
            assert(kind!=3||carved>0);
            if(kind>=2) {
                // Both orientations use the same connected entry route. Stay
                // within the lower interior for the roofed shelter.
                const bool axis_x=cpu.dimensionRiftKind(cpu.dimensionEndShape(cx+17,cz,seed).rift)==kind;
                int last=-1;
                for(int u=-15;u<=(kind==4?10:-1);++u) {
                    const auto column=cpu.dimensionEndShape(cx+(axis_x?u:0),cz+(axis_x?0:u),seed);
                    int upper=kind==4?84:70;
                    int floor=-1;
                    for(int yy=upper;yy>=58;--yy)if(cpu.dimensionEndBlock(column,yy,palette)!=0u&&
                        cpu.dimensionEndBlock(column,yy+1,palette)==0u&&cpu.dimensionEndBlock(column,yy+2,palette)==0u) {
                        floor=yy;break;
                    }
                    assert(floor>=58&&(last<0||std::abs(floor-last)<=1));last=floor;
                }
            }

            const auto expected=std::array{Block_Types::Gold_Ingot,Block_Types::Bread,
                Block_Types::Cave_Crystal,Block_Types::Rift_Airfoil}[kind-1];
            auto chest=Block_Entity::make(Block_Entity_Type::Chest);
            Rift_Loot::fill(chest,seed,chest_x,chest_z,kind);
            auto second=Block_Entity::make(Block_Entity_Type::Chest);Rift_Loot::fill(second,seed,chest_x,chest_z,kind);
            unsigned loot=0,charms=0;bool has_expected=false;
            for(size_t i=0;i<chest.slots.size();++i) {
                assert(chest.slots[i].count==second.slots[i].count&&chest.slots[i].type==second.slots[i].type);
                if(chest.slots[i].type==k_life_charm_item){
                    assert(chest.slots[i].count==1&&kind==4);++charms;
                }else loot+=chest.slots[i].count>0;
                has_expected|=chest.slots[i].type==expected&&chest.slots[i].count>0;
            }
            assert(loot==4&&charms<=1&&has_expected);
            std::cout<<seed<<" site "<<kind<<" cache "<<chest_x<<" "<<chest_y<<" "<<chest_z<<"\n";
        }
    }
    std::cout<<"PASS "<<checked<<" voxels; 12 sites, 3 seeds, 4 layouts with distinct persistent cache contents\n";
}
