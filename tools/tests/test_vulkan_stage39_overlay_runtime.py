#!/usr/bin/env python3
"""Extract the production Vulkan overlay submission/readback bodies and execute
with a fake Vulkan API. This checks host sequencing, not driver correctness."""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[2]
src=(root/'src/rendering/vulkan/worldgen/VulkanMaterialWorldgen.cpp').read_text()
start_methods=src[src.index('bool VulkanMaterialWorldgen::start(const World_Generator&'):src.index('bool VulkanMaterialWorldgen::reserveOverlaySnapshot(bool required)')]
methods=src[src.index('bool VulkanMaterialWorldgen::reserveOverlaySnapshot(bool required)'):src.index('void VulkanMaterialWorldgen::abandon()')]
pre=r'''
#include <vulkan/vulkan.h>
#include "world/generation/Gpu_Overlay_Work.h"
#include "world/generation/Gpu_Overlay_Reference.h"
#include "world/generation/Gpu_Worldgen_Data.h"
#include "rendering/vulkan/worldgen/GpuColumnMaterialPlan.h"
#include "rendering/vulkan/lighting/SkyRoofPalette.h"
#include "utils/configs/Config_World.h"
#include <memory>
struct World_Generator {
    bool climate=false;
    std::shared_ptr<const Gpu_River_Dispatch::CompactPacket> riverPacket;
    std::shared_ptr<const Gpu_River_Dispatch::CompactPacket> gpu_compact_river_region(int x,int z,bool ready)const{
        if(!ready)throw std::logic_error("unexpected cold river lookup");
        if(riverPacket&&riverPacket->region_x==x&&riverPacket->region_z==z)return riverPacket;
        return {};
    }
    bool export_gpu_layer_push(int x,int z,Gpu_Layer_Dispatch::Push& p)const{p={x*32,z*32,1,0,0};return climate;}
    bool export_gpu_climate_tables(Gpu_Climate_Tables&)const{return climate;}
};
enum class Block_Types {Stone=1,Deep_Stone,Rare_Mineral,Diamond_Ore,Gold_Ore,Copper_Ore,Lapis_Ore,Coal_Ore,Iron_Ore,Mossy_Stone};
struct Push {int32_t x,z,count,minY,maxY;uint32_t ids[10];uint32_t certify;};
static_assert(sizeof(Push)==64);
#include <cstdlib>
#include <string_view>
#define VK_ACCESS_HOST_WRITE_BIT 128
#include <array>
#include <cassert>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#define LOG_WARN(x) ((void)0)
#define LOG_INFO(x) ((void)0)
#define VK_MEMORY_PROPERTY_HOST_CACHED_BIT 8
#define VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO 1001
#define VK_STRUCTURE_TYPE_SUBMIT_INFO 1002
#define VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT 1
#define VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT 2048
#define VK_QUERY_RESULT_64_BIT 1
#define VK_NOT_READY 1
using VkQueryPool=void*;
struct VkCommandBufferBeginInfo {int sType; uint32_t flags=0;};
struct VkSubmitInfo {int sType;uint32_t commandBufferCount=0;const VkCommandBuffer* pCommandBuffers=nullptr;};
static bool ready=false, fail_submit=false, fail_fence=false, saw_barrier=false; static unsigned reads=0, host_barriers=0, command_inits=0; static uint32_t groups=0, task_count=0;
static unsigned writes=0, submits=0, binds=0, compute_barriers=0, transfer_barriers=0, copies=0, patches=0;
static size_t patched_bytes=0;
static uint32_t pushes[5]{}, material_certify=0;
static std::vector<std::array<uint32_t,5>> propagation_pushes;
static std::vector<std::array<uint32_t,3>> dispatches;
static void* roofBlocks=nullptr;static void* roofChanges=nullptr;
static void mockRoof();
VkResult vkResetCommandBuffer(VkCommandBuffer,uint32_t){return VK_SUCCESS;}
VkResult vkBeginCommandBuffer(VkCommandBuffer,const VkCommandBufferBeginInfo*){saw_barrier=false;return VK_SUCCESS;}
void vkCmdResetQueryPool(VkCommandBuffer,VkQueryPool,uint32_t,uint32_t){}
void vkCmdWriteTimestamp(VkCommandBuffer,uint32_t,VkQueryPool,uint32_t){}
VkResult vkEndCommandBuffer(VkCommandBuffer){assert(saw_barrier);return VK_SUCCESS;}
VkResult vkResetFences(VkDevice,uint32_t,const VkFence*){ready=false;return VK_SUCCESS;}
VkResult vkQueueSubmit(VkQueue,uint32_t,const VkSubmitInfo*,VkFence){++submits;return fail_submit?-1:VK_SUCCESS;}
VkResult vkGetFenceStatus(VkDevice,VkFence){return fail_fence?-1:ready?VK_SUCCESS:VK_NOT_READY;}
VkResult vkGetQueryPoolResults(VkDevice,VkQueryPool,uint32_t,uint32_t,size_t,void*,size_t,uint32_t){return VK_NOT_READY;}
extern "C" {
void vkGetPhysicalDeviceProperties(VkPhysicalDevice,VkPhysicalDeviceProperties* p){*p={};}
VkResult vkCreateDescriptorSetLayout(VkDevice,const VkDescriptorSetLayoutCreateInfo* p,const void*,VkDescriptorSetLayout* o){assert(p->bindingCount==5);*o=(void*)1;return 0;}
VkResult vkCreateDescriptorPool(VkDevice,const VkDescriptorPoolCreateInfo* p,const void*,VkDescriptorPool* o){assert(p->pPoolSizes->descriptorCount==5);*o=(void*)2;return 0;}
VkResult vkAllocateDescriptorSets(VkDevice,const VkDescriptorSetAllocateInfo*,VkDescriptorSet* o){*o=(void*)3;return 0;}
void vkUpdateDescriptorSets(VkDevice,uint32_t n,const VkWriteDescriptorSet* p,uint32_t,const void*){assert(n==5);for(unsigned i=0;i<n;++i)assert(p[i].dstBinding==i);roofBlocks=static_cast<const VkDescriptorBufferInfo*>(p[0].pBufferInfo)->buffer;roofChanges=static_cast<const VkDescriptorBufferInfo*>(p[4].pBufferInfo)->buffer;++writes;}
VkResult vkCreatePipelineLayout(VkDevice,const VkPipelineLayoutCreateInfo* p,const void*,VkPipelineLayout* o){assert(p->pPushConstantRanges->size==20);*o=(void*)4;return 0;}
VkResult vkCreateShaderModule(VkDevice,const VkShaderModuleCreateInfo* p,const void*,VkShaderModule* o){assert(p->codeSize==4);*o=(void*)5;return 0;}
VkResult vkCreateComputePipelines(VkDevice,void*,uint32_t,const VkComputePipelineCreateInfo*,const void*,VkPipeline* o){*o=(void*)6;return 0;}
void vkDestroyShaderModule(VkDevice,VkShaderModule,const void*){}
void vkCmdBindPipeline(VkCommandBuffer,uint32_t,VkPipeline p){assert(p==(void*)6||p==(void*)7);++binds;}
void vkCmdBindDescriptorSets(VkCommandBuffer,uint32_t,VkPipelineLayout,uint32_t,uint32_t,const VkDescriptorSet* p,uint32_t,const uint32_t*){assert(*p==(void*)3);}
void vkCmdPushConstants(VkCommandBuffer,VkPipelineLayout,uint32_t,uint32_t,uint32_t size,const void* p){if(size==64){material_certify=static_cast<const Push*>(p)->certify;task_count=0;return;}assert(size==12||size==20);std::memcpy(pushes,p,size);task_count=pushes[0];if(size==20)propagation_pushes.push_back({pushes[0],pushes[1],pushes[2],pushes[3],pushes[4]});}
void vkCmdDispatch(VkCommandBuffer,uint32_t x,uint32_t y,uint32_t z){dispatches.push_back({x,y,z});groups=x*y*z;if(task_count==0x80000003u){assert(x==1&&y==1&&z==1);mockRoof();}}
void vkCmdPipelineBarrier(VkCommandBuffer,VkPipelineStageFlags a,VkPipelineStageFlags b,uint32_t,uint32_t n,const VkMemoryBarrier* p,uint32_t,const void*,uint32_t,const void*){
    assert(n==1);
    if(a==(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT|VK_PIPELINE_STAGE_HOST_BIT)){
        if(b==VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT){assert(p->srcAccessMask==(VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_HOST_WRITE_BIT)&&p->dstAccessMask==(VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT));return;}
        assert(b==VK_PIPELINE_STAGE_TRANSFER_BIT&&p->srcAccessMask==(VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_HOST_WRITE_BIT)&&p->dstAccessMask==(VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT));++transfer_barriers;saw_barrier=true;return;
    }
    if(a&VK_PIPELINE_STAGE_TRANSFER_BIT){
        if(b==VK_PIPELINE_STAGE_HOST_BIT){
            assert(a==(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT)&&p->srcAccessMask==(VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT)&&p->dstAccessMask==VK_ACCESS_HOST_READ_BIT);++host_barriers;saw_barrier=true;return;
        }
        if(a==(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT)){
            assert(b==VK_PIPELINE_STAGE_TRANSFER_BIT&&p->srcAccessMask==(VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT)&&p->dstAccessMask==(VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT));
        }else if(b==VK_PIPELINE_STAGE_TRANSFER_BIT){assert(p->srcAccessMask==VK_ACCESS_TRANSFER_WRITE_BIT&&p->dstAccessMask==VK_ACCESS_TRANSFER_WRITE_BIT);}
        else {assert(b==VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT&&p->srcAccessMask==VK_ACCESS_TRANSFER_WRITE_BIT&&p->dstAccessMask==(VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT));}
        ++transfer_barriers;return;
    }
    assert(a==VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT&&p->srcAccessMask==VK_ACCESS_SHADER_WRITE_BIT);
    if(b==VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT){assert(p->dstAccessMask==(VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT)||(task_count==Gpu_Tree_Overlay::selection_mode&&p->dstAccessMask==VK_ACCESS_SHADER_READ_BIT));++compute_barriers;}
    else{assert(b==VK_PIPELINE_STAGE_HOST_BIT&&p->dstAccessMask==VK_ACCESS_HOST_READ_BIT);++host_barriers;saw_barrier=true;}
}
}
struct Buffer {
    std::vector<uint32_t> data;
    uint32_t usage=0;unsigned host_writes=0;
    void create(VkPhysicalDevice,VkDevice,size_t n,uint32_t u,uint32_t,uint32_t=0){data.resize(n/4);usage=u;}
    VkBuffer buffer()const{return (void*)this;}
    size_t size()const{return data.size()*4;}
    void write(size_t off,const void* p,size_t n){assert(off+n<=data.size()*4);++host_writes;std::memcpy(data.data()+off/4,p,n);}
    void read(size_t off,void* p,size_t n)const{assert(ready&&off+n<=data.size()*4);++reads;std::memcpy(p,data.data()+off/4,n);}
};
static void mockRoof(){
    using OptiCraft::Vulkan::SkyRoofPalette;
    auto& src=static_cast<Buffer*>(roofBlocks)->data;auto& dst=static_cast<Buffer*>(roofChanges)->data;
    auto roof=SkyRoofPalette::fromBlocks(src);dst[SkyRoofPalette::resultOffset]=roof.count;
    for(unsigned i=0;i<8;++i)dst[SkyRoofPalette::resultOffset+1+i]=roof.ids[i];
}
extern "C" void vkCmdCopyBuffer(VkCommandBuffer,VkBuffer src,VkBuffer dst,uint32_t n,const VkBufferCopy* p){
    assert(n==1&&transfer_barriers>0&&((p->size==65536&&p->dstOffset==0)||(p->size==32768&&p->dstOffset==65536)));
    auto& a=*static_cast<Buffer*>(src);auto& b=*static_cast<Buffer*>(dst);
    assert((a.usage&VK_BUFFER_USAGE_TRANSFER_SRC_BIT)&&(b.usage&VK_BUFFER_USAGE_TRANSFER_DST_BIT));
    assert(p->srcOffset+p->size<=a.data.size()*4&&p->dstOffset+p->size<=b.data.size()*4);
    std::memcpy(b.data.data()+p->dstOffset/4,a.data.data()+p->srcOffset/4,p->size);++copies;
}
extern "C" void vkCmdUpdateBuffer(VkCommandBuffer,VkBuffer dst,VkDeviceSize offset,VkDeviceSize bytes,const void* p){
    auto& b=*static_cast<Buffer*>(dst);assert((b.usage&VK_BUFFER_USAGE_TRANSFER_DST_BIT)&&offset%4==0&&bytes%4==0&&offset+bytes<=b.data.size()*4&&bytes<=64);
    std::memcpy(b.data.data()+offset/4,p,bytes);++patches;patched_bytes+=bytes;
}
uint64_t nextBaseTicket() noexcept {static uint64_t ticket=0;return ++ticket;}
namespace Gpu_Tree_Overlay {
inline std::span<const uint32_t> catalog_words(){static const std::array<uint32_t,total_templates*2+2> data=[] {std::array<uint32_t,total_templates*2+2> a{};a[0]=total_templates*2;a[1]=total_templates*2+2;a[total_templates*2+1]=5u<<16;return a;}();return data;}
}
struct Runtime {VkDevice device(){return nullptr;}VkPhysicalDevice physicalDevice(){return nullptr;}VkQueue graphicsQueue(){return nullptr;}bool supportsShaderFloat64(){return true;}};
// Fake recorder at the integration boundary. Its production allocation and
// command recording are separately exercised by test_vulkan_stage5_mock.cpp.
struct VulkanColumnMaterialRuntime {
    using Resource=OptiCraft::Vulkan::GpuColumnMaterialPlan::Resource;
    struct Source {VkBuffer buffer=nullptr;size_t offset=0,bytes=0,capacity=0;};
    using Sources=std::array<Source,size_t(Resource::Count)>;
    Buffer output;std::vector<uint32_t> counts;bool active=false,accept=false,failInit=false;unsigned retires=0;
    void initialize(VkPhysicalDevice,VkDevice,bool,const std::filesystem::path&){if(failInit)throw std::runtime_error("init");}
    bool climateActive=false,acceptClimate=false,failClimate=false;unsigned climateInits=0,climateCalls=0;
    void initializeClimate(const Gpu_Climate_Tables&,const std::filesystem::path&){++climateInits;if(failClimate)throw std::runtime_error("climate init");}
    bool recordClimatePrepared(VkCommandBuffer cmd,int x,int z,std::span<const int32_t> ys,int lo,int hi,std::span<const uint32_t,10> ids,uint64_t nodes,const Sources& src,const Gpu_Layer_Dispatch::Push& p,const Gpu_Cave_Dispatch::Packet* =nullptr){
        ++climateCalls;assert(p.origin_x==x*32&&p.origin_z==z*32);
        if(!acceptClimate)return false;
        climateActive=recordPrepared(cmd,x,z,ys,lo,hi,ids,nodes,src);return climateActive;
    }
    bool riverActive=false,acceptRiver=false,failRiver=false;unsigned riverInits=0,riverCalls=0;
    void initializeRiver(const std::filesystem::path&){++riverInits;if(failRiver)throw std::runtime_error("river init");}
    bool recordClimateRiverPrepared(VkCommandBuffer cmd,int x,int z,std::span<const int32_t> ys,int lo,int hi,std::span<const uint32_t,10> ids,uint64_t nodes,const Sources& src,const Gpu_Layer_Dispatch::Push& p,std::shared_ptr<const Gpu_River_Dispatch::CompactPacket> packet,const Gpu_Cave_Dispatch::Packet* =nullptr){
        ++riverCalls;assert(packet&&p.origin_x==x*32&&p.origin_z==z*32);
        if(!acceptRiver)return false;
        riverActive=recordPrepared(cmd,x,z,ys,lo,hi,ids,nodes,src);climateActive=riverActive;return riverActive;
    }
    void initializeCave(const std::filesystem::path&){}
    std::optional<uint32_t> caveAccepted()const{return std::nullopt;}
    std::optional<uint32_t> riverAccepted()const{return riverActive?std::optional<uint32_t>(1024):std::nullopt;}
    std::optional<uint32_t> climateAccepted()const{return climateActive?std::optional<uint32_t>(1024):std::nullopt;}
    bool busy()const{return active;}
    void retire(){assert(ready);active=false;climateActive=false;riverActive=false;++retires;}
    void shutdown(){active=false;}
    Source result()const{return {output.buffer(),0,output.size(),output.size()};}
    std::vector<uint32_t> certificates()const{assert(ready&&active);++reads;return counts;}
    bool recordPrepared(VkCommandBuffer,int,int,std::span<const int32_t> ys,int,int,std::span<const uint32_t,10>,uint64_t,const Sources& sources){
        if(!accept)return false;
        assert(!active&&sources[size_t(Resource::Columns)].bytes==1024*sizeof(Gpu_Material_Column));
        assert(sources[size_t(Resource::InputWords)].bytes==(9+Gpu_Base_Region::words(ys.size()))*4);
        output.create(nullptr,nullptr,ys.size()*65536,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,0);
        counts.assign(ys.size(),0);active=true;saw_barrier=true;return true;
    }
};
void check(VkResult r,const char* s){if(r!=VK_SUCCESS)throw std::runtime_error(s);}
constexpr size_t voxels=32768;
namespace OptiCraft::Vulkan {
struct OverlaySnapshot {
    static constexpr size_t blockBytes=65536,metaBytes=32768;
    Buffer buffer;VkDevice device=nullptr;uint64_t ticket=0;bool ready=false;SkyRoofPalette skyRoof{};
};
}
using namespace OptiCraft::Vulkan;
struct VulkanMaterialWorldgen {
    Runtime runtime_;std::array<Buffer,5> overlayBuffers_;std::array<Buffer,7> buffers_;
    VkDescriptorSetLayout overlayLayout_=nullptr;VkDescriptorPool overlayPool_=nullptr;VkDescriptorSet overlaySet_=nullptr;
    VkPipelineLayout pipelineLayout_=nullptr;VkDescriptorSet set_=(void*)3;
    VkPipelineLayout overlayPipelineLayout_=nullptr;VkPipeline overlayPipeline_=nullptr,pipeline_=(void*)7;
    VkCommandBuffer cmd_=nullptr;VkFence fence_=nullptr;VkQueryPool timestamps_=nullptr;
    uint64_t baseTicket_=0;bool baseMode_=false;
    size_t overlayCount_=0,count_=0;bool submitted_=false,disabled_=false,overlayDisabled_=false,overlaySky_=false,overlaySeeds_=false;
    uint32_t timestampBits_=0;double timestampNs_=0;std::chrono::steady_clock::time_point started_;
    VkPipeline propagationPipeline_=nullptr;bool overlayPropagated_=false;
    std::array<std::shared_ptr<OverlaySnapshot>,3> overlaySnapshots_;
    std::shared_ptr<OverlaySnapshot> pendingOverlaySnapshot_;
    OverlayReference lastOverlayReference_;
    enum class SnapshotPoll { Idle, Pending, Ready, Failed };
    bool snapshotOnly_=false,certifying_=false,treeCatalogReady_=false,treeSelectionReported_=false;
    uint32_t treeReportOffset_=0,treeReportCount_=0;
    VulkanColumnMaterialRuntime nativeColumn_;
    bool nativeInitialized_=false,nativeUnavailable_=false,nativeBase_=false;
    bool climateInitialized_=false,climateUnavailable_=false,climateReported_=false;
    bool riverInitialized_=false,riverUnavailable_=false,riverReported_=false;
    bool caveInitialized_=false,caveUnavailable_=false,caveReported_=false;
    bool recordPreparedBase(const World_Generator&,int,int,std::span<const int32_t>,std::span<const uint32_t,10>,const Gpu_Cave_Dispatch::Packet*);
    std::array<Gpu_Certified_Base,9> certifiedLevels_{};
    bool start(const World_Generator&,int,int,const std::array<Gpu_Material_Column,1024>&,const std::vector<int>&,const Gpu_Base_Region&);
    bool start_base_certificate(const World_Generator&,int,int,const std::array<Gpu_Material_Column,1024>&,const std::vector<int>&,const Gpu_Base_Region&,const Gpu_Cave_Dispatch::Packet* =nullptr);
    bool start_impl(const World_Generator&,int,int,const std::array<Gpu_Material_Column,1024>&,const std::vector<int>&,const Gpu_Base_Region&,bool,const Gpu_Cave_Dispatch::Packet* =nullptr);
    void initialize(const World_Generator&){assert(false);}
    bool reserveOverlaySnapshot(bool);
    void recordOverlaySnapshot();
    void initialize_commands(){++command_inits;}
    bool start_overlay_snapshot(const Gpu_Overlay_Work&);
    bool start_overlay_impl(const Gpu_Overlay_Work&,bool,const Gpu_Certified_Base* = nullptr);
    bool start_overlay_certified(const Gpu_Overlay_Work&,const Gpu_Certified_Base&);
    SnapshotPoll poll_base_certificate(std::vector<Gpu_Certified_Base>&);
    SnapshotPoll poll_overlay_snapshot(std::shared_ptr<OverlaySnapshot>&);
    void initialize_overlay();void initialize_propagation();bool start_overlay(const Gpu_Overlay_Work&);bool poll(std::vector<uint32_t>&,double&);
};
'''
main=r'''
int main(){
    setenv("OPTICRAFT_VULKAN_WORLDGEN_RESIDENT_REUSE","0",1);
    VulkanMaterialWorldgen r;Gpu_Overlay_Work w;std::vector<uint32_t> base(16384),ops;
    for(uint32_t i=0;i<65;++i)ops.push_back((i*4<<16)|9);
    assert(w.prepare(0,base,ops));assert(r.start_overlay(w));assert(writes==1&&binds==1&&groups==2&&task_count==65&&pushes[1]==0&&pushes[2]==0);
    assert(r.overlayBuffers_[1].data[0]==0&&r.overlayBuffers_[0].data==base);
    assert(!r.start_overlay(w));std::vector<uint32_t> out;double ms=0;assert(!r.poll(out,ms)&&out.empty());
    // Emulate the shader writes using the production reducer; shader execution is separately tested in EGL.
    for(size_t t=0;t<w.packet.tasks.size();++t){auto a=w.packet.tasks[t];auto& b=r.overlayBuffers_[0].data;auto& m=r.overlayBuffers_[1].data;r.overlayBuffers_[4].data[t]=Generation_Overlay_Packet::apply(std::span<const uint32_t>(w.packet.commands).subspan(a.begin,a.end-a.begin),b[a.group*2],b[a.group*2+1],m[a.group]);}
    ready=true;assert(r.poll(out,ms));uint64_t edits=0;assert(w.verify(out,edits)&&edits==65&&!r.submitted_);
    assert(r.start_overlay(w)&&writes==1&&r.overlayBuffers_[1].data[0]==0);ready=true;assert(r.poll(out,ms));
    w.sky_input.assign(Generation_Sky::input_words,0);w.sky_input[0]=17;
    assert(r.start_overlay(w)&&r.overlaySky_&&compute_barriers==1&&groups==16&&task_count==Generation_Sky::dispatch_mode);
    assert(r.overlayBuffers_[3].data[Gpu_Overlay_Work::max_commands]==17);
    r.overlayBuffers_[4].data[8192]=23;ready=true;assert(r.poll(out,ms)&&out.size()==16384+8192+65+1024&&out[16384+8192+65]==23&&!r.overlaySky_);
    std::array<uint8_t,65536> emission{};emission[65535]=14;
    Generation_Sky::prepare_seeds(w.sky_input,emission.data(),0,-256,1024);
    assert(r.start_overlay(w)&&r.overlaySeeds_&&compute_barriers==3&&groups==128&&task_count==Generation_Sky::seed_dispatch_mode);
    assert(r.overlayBuffers_[3].data[Gpu_Overlay_Work::max_commands+Generation_Sky::seed_input_words-1]==0xffffffffu);
    r.overlayBuffers_[4].data[8192+1024+8191]=0xdeadbeefu;
    ready=true;assert(r.poll(out,ms)&&out.size()==16384+8192+65+1024+8192&&out.back()==0xdeadbeefu&&!r.overlaySeeds_);
    constexpr uint32_t S=8192+1024,A=S+8192,B=A+8192,T=Gpu_Overlay_Work::max_commands+1024;
    w.propagate=true;
    unsigned expected_barriers=3;
    for(unsigned count=1;count<=13;++count){
        w.propagation_passes=count;propagation_pushes.clear();
        expected_barriers+=2+count;
        assert(r.start_overlay(w)&&r.overlayPropagated_&&compute_barriers==expected_barriers&&groups==128);
        assert(propagation_pushes.size()==count);
        uint32_t prev=S;
        for(unsigned p=0;p<count;++p){uint32_t next=((count-p)&1)?B:A;
            const std::array<uint32_t,5> expected{0,T|0x80000000u,prev,next,0};
            assert(propagation_pushes[p]==expected&&prev!=next);prev=next;}
        assert(prev==B);
        r.overlayBuffers_[4].data[S]=0x12345678u;r.overlayBuffers_[4].data[B]=0xabcdefu;
        ready=true;assert(r.poll(out,ms)&&out.size()==16384+8192+65+1024+2*8192);
        assert(out[16384+8192+65+1024]==0x12345678u&&out[16384+8192+65+1024+8192]==0xabcdefu&&!r.overlayPropagated_);
    }
    w.light_bounds.include(31u+31u*32u+31u*1024u);
    w.propagation_passes=13;propagation_pushes.clear();dispatches.clear();
    assert(r.start_overlay(w));expected_barriers+=15;
    assert(compute_barriers==expected_barriers&&dispatches.size()==16&&propagation_pushes.size()==13);
    unsigned total=0;
    for(unsigned p=0;p<13;++p){
        auto d=w.light_bounds.dispatch(p);
        const std::array<uint32_t,3> shape{d.x,d.y,d.z};
        assert(dispatches[p+3]==shape&&propagation_pushes[p][4]==d.origin);
        total+=d.x*d.y*d.z;
    }
    assert(total<13*128);ready=true;assert(r.poll(out,ms));
    w.light_bounds={};
    w.propagation_passes=0;assert(!r.start_overlay(w));
    w.propagation_passes=14;assert(!r.start_overlay(w));
    w.propagation_passes=13;w.sky_input.pop_back();assert(!r.start_overlay(w));w.propagate=false;
    w.sky_input.clear();assert(r.start_overlay(w)&&compute_barriers==expected_barriers);ready=true;assert(r.poll(out,ms)&&out.size()==16384+8192+65);
    // Emulate a completed two-level material dispatch; poll issues its ticket
    // only after the fence. The second level contains two adjacent repair
    // words and one separate word, including the last word of the level.
    r.buffers_[6].create(nullptr,nullptr,2*65536,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,0,0);
    auto& source=r.buffers_[6].data;
    for(size_t i=0;i<source.size();++i)source[i]=uint32_t(i%12345u)|uint32_t(i%23456u)<<16;
    source[16384+5]=0xffff0001u;source[16384+6]=0xffffffffu;source.back()=0x1234ffffu;
    r.count_=2;r.baseMode_=true;r.submitted_=true;ready=false;
    assert(!r.poll(out,ms)&&r.baseTicket_==0);ready=true;assert(r.poll(out,ms)&&r.baseTicket_!=0);
    const auto ticket=r.baseTicket_;
    auto original=std::span<const uint32_t>(out).subspan(16384,16384);
    auto reuse=Gpu_Base_Reuse::capture(ticket,1,original);assert(reuse.repair_count==3);
    std::vector<uint32_t> resolved(original.begin(),original.end());
    resolved[5]=0x20001u;resolved[6]=0x30004u;resolved.back()=0x12340005u;
    assert(w.prepare(1,resolved,ops));w.reuse=reuse;
    const unsigned host=r.overlayBuffers_[0].host_writes;
    assert(r.start_overlay(w)&&copies==1&&patches==2&&patched_bytes==12&&transfer_barriers==3);
    assert(r.overlayBuffers_[0].data==resolved&&r.overlayBuffers_[0].host_writes==host);
    assert(source[16384+5]==0xffff0001u&&source.back()==0x1234ffffu);
    ready=true;assert(r.poll(out,ms)&&r.baseTicket_==ticket);
    // An unchanged level uses a GPU copy with no patch or host write.
    resolved.assign(source.begin(),source.begin()+16384);
    assert(w.prepare(0,resolved,ops));w.reuse=Gpu_Base_Reuse::capture(ticket,0,resolved);
    assert(r.start_overlay(w)&&copies==2&&patches==2&&transfer_barriers==5&&r.overlayBuffers_[0].data==resolved&&r.overlayBuffers_[0].host_writes==host);
    ready=true;assert(r.poll(out,ms));
    // Stale, out-of-range and malformed tickets fall back to complete host upload.
    for(unsigned mode=0;mode<4;++mode){
        w.reuse=Gpu_Base_Reuse::capture(ticket,0,resolved);
        if(mode==0)w.reuse.ticket++;
        if(mode==1)w.reuse.level=2;
        if(mode==2){w.reuse.repair_count=2;w.reuse.repairs[0]=5;w.reuse.repairs[1]=5;}
        if(mode==3)w.reuse.repair_count=17;
        assert(r.start_overlay(w)&&copies==2&&r.overlayBuffers_[0].host_writes==host+mode+1&&r.overlayBuffers_[0].data==resolved);
        ready=true;assert(r.poll(out,ms));
    }
    auto tooMany=resolved;for(size_t i=0;i<16;++i)tooMany[i]=0xffffu;
    auto maximum=Gpu_Base_Reuse::capture(ticket,0,tooMany);
    assert(maximum.repair_count==16&&maximum.matches(ticket,2));
    tooMany[16]=0xffffu;
    assert(!Gpu_Base_Reuse::capture(ticket,0,tooMany).ticket);
    assert(!Gpu_Base_Reuse::capture(ticket,0,std::span<const uint32_t>(tooMany).first(16383)).ticket);
    assert(!Gpu_Base_Reuse::capture(0,0,resolved).ticket);
    r.baseMode_=false;r.submitted_=true;ready=true;assert(r.poll(out,ms)&&r.baseTicket_==0);
    std::cout<<"Stage54 retained base: two 64 KiB copies, 12 patch bytes, 4 host fallbacks, fence and legacy rejection PASS\n";
    setenv("OPTICRAFT_VULKAN_WORLDGEN_RESIDENT_REUSE","1",1);
    std::array<std::shared_ptr<OverlaySnapshot>,3> leases;
    std::array<OverlayReference,3> refs;
    for(unsigned i=0;i<3;++i){
        resolved[0]=i+1;assert(w.prepare(0,resolved,ops));
        assert(r.start_overlay(w)&&!r.lastOverlayReference_.ticket);
        assert(r.pendingOverlaySnapshot_&&!r.pendingOverlaySnapshot_->ready);
        auto& snapshot=r.pendingOverlaySnapshot_->buffer.data;
        assert(snapshot.size()==24576&&std::equal(resolved.begin(),resolved.end(),snapshot.begin()));
        assert(std::all_of(snapshot.begin()+16384,snapshot.end(),[](auto x){return x==0;}));
        ready=true;assert(r.poll(out,ms));refs[i]=r.lastOverlayReference_;leases[i]=refs[i].source.lock();
        assert(leases[i]&&leases[i]->ready&&leases[i]->ticket==refs[i].ticket);
    }
    assert(r.start_overlay(w)&&!r.pendingOverlaySnapshot_);ready=true;assert(r.poll(out,ms)&&!r.lastOverlayReference_.ticket);
    leases[1].reset();assert(r.start_overlay(w)&&r.pendingOverlaySnapshot_&&r.pendingOverlaySnapshot_->ticket!=refs[1].ticket);
    assert(leases[0]->ticket==refs[0].ticket&&leases[2]->ticket==refs[2].ticket);
    ready=true;assert(r.poll(out,ms));
    std::cout<<"Stage55 snapshot recording: 3 leases, full pool fallback, stale ticket, 96 KiB copies PASS\n";
    // Standalone snapshot mode has no material pipeline or retained base
    // ticket. It requires a free snapshot and bypasses all host reads.
    using Poll=VulkanMaterialWorldgen::SnapshotPoll;
    VulkanMaterialWorldgen standalone;standalone.pipeline_=nullptr;
    setenv("OPTICRAFT_VULKAN_WORLDGEN_RESIDENT_REUSE","0",1);
    std::shared_ptr<OverlaySnapshot> result;
    assert(standalone.poll_overlay_snapshot(result)==Poll::Idle);
    assert(w.valid_snapshot_input());
    for(unsigned mode=0;mode<10;++mode){
        auto bad=w;
        if(mode==0)bad.base[0]=0xffff0001u;
        if(mode==1)bad.packet.tasks[0].group=8192;
        if(mode==2)bad.packet.tasks[0].begin=1;
        if(mode==3)bad.packet.tasks[0].end=0;
        if(mode==4)bad.packet.tasks.back().end=UINT32_MAX;
        if(mode==5)bad.packet.tasks[1].group=bad.packet.tasks[0].group;
        if(mode==6)bad.packet.commands[0]=0xffffu;
        if(mode==7)bad.packet.commands[0]^=1u<<18;
        if(mode==8)bad.reuse.ticket=1;
        if(mode==9)bad.sky_input.resize(Generation_Sky::input_words);
        auto n=submits;
        assert(!bad.valid_snapshot_input()&&!standalone.start_overlay_snapshot(bad)&&submits==n);
    }
    const unsigned readBefore=reads, hostBefore=host_barriers, copyBefore=copies;
    std::array<std::shared_ptr<OverlaySnapshot>,3> owned;
    for(unsigned i=0;i<owned.size();++i){
        w.base[0]=1234+i;
        assert(standalone.start_overlay_snapshot(w));
        assert(standalone.pendingOverlaySnapshot_&&!standalone.pendingOverlaySnapshot_->ready);
        assert(!standalone.start_overlay_snapshot(w));
        assert(standalone.poll_overlay_snapshot(result)==Poll::Pending&&!result);
        ready=true;
        assert(!standalone.poll(out,ms)); // never accidentally read through old API
        assert(standalone.poll_overlay_snapshot(result)==Poll::Ready&&result&&result->ready);
        assert(result->buffer.data[0]==1234+i&&result->buffer.data.size()==24576);
        assert(!standalone.lastOverlayReference_.ticket);
        owned[i]=std::move(result);
        assert(standalone.poll_overlay_snapshot(result)==Poll::Idle);
    }
    assert(reads==readBefore+3&&host_barriers==hostBefore+3&&copies==copyBefore+6);
    auto noSubmit=submits;auto noCopies=copies;
    assert(!standalone.start_overlay_snapshot(w)&&submits==noSubmit&&copies==noCopies);
    auto stale=owned[1]->ticket;owned[1].reset();
    assert(standalone.start_overlay_snapshot(w));ready=true;
    assert(standalone.poll_overlay_snapshot(result)==Poll::Ready&&result->ticket!=stale);
    assert(owned[0]->buffer.data[0]==1234&&owned[2]->buffer.data[0]==1236);
    // Chunks without edits do not launch a zero-sized dispatch.
    result.reset();Gpu_Overlay_Work empty;
    assert(empty.prepare_snapshot(0,w.base,{}));
    auto noDispatch=dispatches.size();
    assert(standalone.start_overlay_snapshot(empty)&&dispatches.size()==noDispatch+1);
    ready=true;assert(standalone.poll_overlay_snapshot(result)==Poll::Ready);
    assert(std::equal(empty.base.begin(),empty.base.end(),result->buffer.data.begin()));
    assert(std::all_of(result->buffer.data.begin()+16384,result->buffer.data.end(),[](auto x){return x==0;}));
    result.reset();
    assert(standalone.start_overlay_snapshot(w));fail_fence=true;
    assert(standalone.poll_overlay_snapshot(result)==Poll::Failed&&!result&&standalone.disabled_);
    fail_fence=false;
    assert(reads==readBefore+5&&host_barriers==hostBefore+6);
    std::cout<<"Stage65 snapshot-only: 10 invalid inputs, compact palette reads, mandatory lease, fence failure and pool retry PASS\n";
    VulkanMaterialWorldgen cert;
    cert.buffers_[4].create(nullptr,nullptr,1024*sizeof(Gpu_Material_Column),0,0);
    cert.buffers_[5].create(nullptr,nullptr,(9+Gpu_Base_Region::words(9))*4,0,0);
    cert.buffers_[6].create(nullptr,nullptr,(9*16384+9)*4,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,0);
    auto& raw=cert.buffers_[6].data;
    std::fill(raw.begin(),raw.end(),512u);
    World_Generator gen;Gpu_Base_Region region;region.reset(3,63,7);
    std::array<Gpu_Material_Column,1024> columns{};
    for(auto& col:columns)col.padding=Gpu_Base_Region::enabled;
    assert(!cert.start_base_certificate(gen,7,-4,columns,{0,0,1},region));
    assert(cert.start_base_certificate(gen,7,-4,columns,{-1,0,1},region));
    assert(material_certify==1&&cert.certifying_&&cert.submitted_);
    assert(raw[3*16384]==0&&raw[3*16384+1]==0&&raw[3*16384+2]==0&&raw[3*16384+3]==512);
    std::fill(raw.begin()+16384,raw.begin()+32768,0x12345678);
    raw[3*16384]=511;raw[3*16384+1]=512;raw[3*16384+2]=0;
    std::vector<Gpu_Certified_Base> tokens;
    ready=false;assert(cert.poll_base_certificate(tokens)==Poll::Pending&&tokens.empty());
    ready=true;auto certReads=reads;
    assert(!cert.poll(out,ms));
    assert(cert.poll_base_certificate(tokens)==Poll::Ready&&tokens.size()==1&&reads==certReads+1);
    assert(tokens[0].level==1&&tokens[0].x==7&&tokens[0].y==0&&tokens[0].z==-4);
    Gpu_Overlay_Work commandOnly;commandOnly.level=1;
    assert(commandOnly.valid_certified_snapshot_input());
    auto invalid=tokens[0];invalid.y++;
    assert(!cert.start_overlay_certified(commandOnly,invalid));
    invalid=tokens[0];invalid.level=0;assert(!cert.start_overlay_certified(commandOnly,invalid));
    invalid=tokens[0];invalid.ticket++;assert(!cert.start_overlay_certified(commandOnly,invalid));
    auto certCopies=copies;auto certDispatches=dispatches.size();
    assert(cert.start_overlay_certified(commandOnly,tokens[0]));ready=true;
    assert(cert.poll_overlay_snapshot(result)==Poll::Ready&&result&&result->ready);
    assert(copies==certCopies+3&&dispatches.size()==certDispatches+1&&reads==certReads+2);
    assert(std::all_of(result->buffer.data.begin(),result->buffer.data.begin()+16384,[](auto x){return x==0x12345678;}));
    assert(result->skyRoof.count==2&&result->skyRoof.ids[0]==0x5678&&result->skyRoof.ids[1]==0x1234);
    result.reset();
    Gpu_Overlay_Work treeWork;const uint32_t treeOp=Gpu_Tree_Overlay::encode(0,0,1);
    assert(treeWork.prepare_certified_snapshot(1,std::span<const uint32_t>(&treeOp,1),{{0,0,0,0}}));
    assert(cert.treeCatalogReady_);
    auto& cmdData=cert.overlayBuffers_[3].data;
    assert(cmdData[Gpu_Tree_Overlay::range_offset+1]==Gpu_Tree_Overlay::total_templates*2+2);
    const auto uploadBefore=cert.overlayBuffers_[3].host_writes;
    assert(cert.start_overlay_certified(treeWork,tokens[0]));
    assert(cmdData[0]==treeOp && cmdData[Gpu_Tree_Overlay::instance_offset+3]==0);
    assert(cert.overlayBuffers_[3].host_writes==uploadBefore+2); // commands and instances, no catalog upload
    ready=true;assert(cert.poll_overlay_snapshot(result)==Poll::Ready);result.reset();
    auto selectedWork=treeWork;selectedWork.tree_selections={{0,224,-128,7,4}};
    assert(selectedWork.valid_certified_snapshot_input());
    auto beforeSelection=dispatches.size();const auto beforeSelectionReads=reads;
    assert(cert.start_overlay_certified(selectedWork,tokens[0]));
    assert(dispatches.size()==beforeSelection+3 && cert.treeReportCount_==1);
    assert(cmdData[cert.treeReportOffset_]==0 && cmdData[cert.treeReportOffset_+3]==7);
    cmdData[cert.treeReportOffset_+5]=0x80000000u;ready=true;
    assert(cert.poll_overlay_snapshot(result)==Poll::Ready&&cert.treeSelectionReported_&&reads==beforeSelectionReads+2);result.reset();
    assert(cert.start_overlay_certified(selectedWork,tokens[0]));ready=true;
    assert(cert.poll_overlay_snapshot(result)==Poll::Ready&&reads==beforeSelectionReads+3);result.reset();
    cert.treeCatalogReady_=false;const auto treeSubmits=submits;
    assert(cert.start_overlay_certified(selectedWork,tokens[0])&&submits==treeSubmits+1&&!cert.overlayDisabled_);
    assert(cmdData[0]==5);ready=true;assert(cert.poll_overlay_snapshot(result)==Poll::Ready);result.reset();
    assert(cert.start_overlay_certified(commandOnly,tokens[0]));ready=true;
    assert(cert.poll_overlay_snapshot(result)==Poll::Ready);result.reset();
    std::cout<<"Stage134 catalog upload once, ordered marker dispatch, unavailable catalog CPU expansion and ordinary fallback PASS\n";
    const auto old=tokens[0];
    assert(cert.start_base_certificate(gen,7,-4,columns,{-1,0,1},region));
    assert(!cert.start_overlay_certified(commandOnly,old));ready=true;
    assert(cert.poll_base_certificate(tokens)==Poll::Ready&&tokens.empty()); // old shader/no writes
    assert(!cert.start_overlay_certified(commandOnly,old));
    assert(cert.start(gen,7,-4,columns,{-1,0,1},region)&&material_certify==0);
    ready=true;assert(cert.poll(out,ms)&&out.size()==3*16384);
    assert(!cert.start_overlay_certified(commandOnly,old));
    std::cout<<"Stage66 certificate poll: positive-only, identity, retained base copy, no full readback PASS\n";
    // A native Base certificate must route its Overlay copy to the native
    // result, not to the old material output. Lease survives every overlay.
    cert.nativeColumn_.accept=true;
    const auto legacyWrites=cert.buffers_[6].host_writes;
    assert(cert.start_base_certificate(gen,7,-4,columns,{-1,0,1},region));
    assert(cert.nativeBase_&&cert.nativeColumn_.busy()&&cert.buffers_[6].host_writes==legacyWrites);
    cert.nativeColumn_.counts={512,511,512};
    auto& native=cert.nativeColumn_.output.data;
    std::fill(native.begin(),native.begin()+16384,0x11112222u);
    std::fill(native.begin()+32768,native.end(),0x33334444u);
    ready=true;auto beforeNativeReads=reads;
    assert(cert.poll_base_certificate(tokens)==Poll::Ready&&tokens.size()==2&&reads==beforeNativeReads+1);
    auto first=tokens[0],last=tokens[1];
    commandOnly.level=first.level;
    assert(cert.start_overlay_certified(commandOnly,first));
    assert(!cert.start_base_certificate(gen,7,-4,columns,{-1,0,1},region));
    assert(cert.nativeColumn_.retires==0);
    ready=true;assert(cert.poll_overlay_snapshot(result)==Poll::Ready);
    assert(result->buffer.data[0]==0x11112222u&&cert.nativeColumn_.busy());
    commandOnly.level=last.level;
    assert(cert.start_overlay_certified(commandOnly,last));ready=true;
    assert(cert.poll_overlay_snapshot(result)==Poll::Ready&&result->buffer.data[0]==0x33334444u);
    assert(reads==beforeNativeReads+3&&cert.nativeColumn_.retires==0);
    // The next Base retires the old page and invalidates old certificates.
    cert.nativeColumn_.accept=false;
    assert(cert.start_base_certificate(gen,7,-4,columns,{-1,0,1},region));
    assert(!cert.nativeBase_&&!cert.nativeColumn_.busy()&&cert.nativeColumn_.retires==1);
    assert(!cert.start_overlay_certified(commandOnly,last));ready=true;
    assert(cert.poll_base_certificate(tokens)==Poll::Ready&&tokens.empty());
    // Stage130: live climate recording is preferred; independent init failure
    // and per-request rejection leave the established native Base usable.
    gen.climate=true;cert.nativeColumn_.accept=true;cert.nativeColumn_.acceptClimate=true;
    assert(cert.start_base_certificate(gen,7,-4,columns,{-1,0,1},region));
    assert(cert.nativeBase_&&cert.nativeColumn_.climateActive&&cert.nativeColumn_.climateInits==1);
    cert.nativeColumn_.counts={512,512,512};ready=true;
    assert(cert.poll_base_certificate(tokens)==Poll::Ready&&tokens.size()==3&&cert.climateReported_);
    cert.nativeColumn_.acceptClimate=false;
    assert(cert.start_base_certificate(gen,7,-4,columns,{-1,0,1},region));
    assert(cert.nativeBase_&&!cert.nativeColumn_.climateActive&&cert.nativeColumn_.climateInits==1&&cert.nativeColumn_.climateCalls==2);
    ready=true;assert(cert.poll_base_certificate(tokens)==Poll::Ready);
    // Stage131: ready region uses the seven-pass path, missing/rejected or
    // unavailable river producer must keep the Stage130 climate path usable.
    auto river=std::make_shared<Gpu_River_Dispatch::CompactPacket>();river->region_x=0;river->region_z=-1;gen.riverPacket=river;
    cert.nativeColumn_.acceptClimate=true;cert.nativeColumn_.acceptRiver=true;
    assert(cert.start_base_certificate(gen,7,-4,columns,{-1,0,1},region));
    assert(cert.nativeBase_&&cert.nativeColumn_.riverActive&&cert.nativeColumn_.riverInits==1);
    cert.nativeColumn_.counts={512,512,512};ready=true;assert(cert.poll_base_certificate(tokens)==Poll::Ready&&tokens.size()==3&&cert.riverReported_);
    cert.nativeColumn_.acceptRiver=false;
    assert(cert.start_base_certificate(gen,7,-4,columns,{-1,0,1},region));
    assert(cert.nativeBase_&&cert.nativeColumn_.climateActive&&!cert.nativeColumn_.riverActive&&cert.nativeColumn_.riverCalls==2);
    ready=true;assert(cert.poll_base_certificate(tokens)==Poll::Ready);
    cert.riverInitialized_=false;cert.nativeColumn_.failRiver=true;
    assert(cert.start_base_certificate(gen,7,-4,columns,{-1,0,1},region));
    assert(cert.nativeBase_&&cert.riverUnavailable_&&cert.nativeColumn_.climateActive&&!cert.nativeColumn_.riverActive);
    ready=true;assert(cert.poll_base_certificate(tokens)==Poll::Ready);
    std::cout<<"Stage131 live river preference, ready-only lookup, refusal and init fallback PASS\n";
    cert.climateInitialized_=false;cert.nativeColumn_.failClimate=true;
    assert(cert.start_base_certificate(gen,7,-4,columns,{-1,0,1},region));
    assert(cert.nativeBase_&&cert.climateUnavailable_&&!cert.nativeColumn_.climateActive);
    ready=true;assert(cert.poll_base_certificate(tokens)==Poll::Ready);
    std::cout<<"Stage130 live climate preference, one-time upload, per-request and initialization fallback PASS\n";
    // Initialization exception: legacy path continues without native output.
    cert.nativeInitialized_=false;cert.nativeColumn_.failInit=true;
    assert(cert.start_base_certificate(gen,7,-4,columns,{-1,0,1},region));
    assert(cert.nativeUnavailable_&&!cert.nativeBase_);ready=true;
    assert(cert.poll_base_certificate(tokens)==Poll::Ready&&tokens.empty());
    std::cout<<"Stage129 live prepared Base: native certificates, two retained Overlay consumers, stale rejection and legacy fallback PASS\n";
    setenv("OPTICRAFT_VULKAN_WORLDGEN_RESIDENT_REUSE","1",1);
    fail_submit=true;assert(!r.start_overlay(w)&&r.overlayDisabled_&&!r.submitted_&&!r.disabled_);
    std::cout<<"Stage39 Vulkan runtime mock: descriptors, persistent buffers, dispatch, fence, readback and submit failure PASS\n";
}
'''
with tempfile.TemporaryDirectory() as td:
    t=Path(td);shader=t/'assets/vulkan_shaders/worldgen_overlay.comp.spv';shader.parent.mkdir(parents=True);shader.write_bytes(b'\x03\x02\x23\x07');(shader.parent/'worldgen_light_propagate.comp.spv').write_bytes(shader.read_bytes())
    f=t/'test.cpp';f.write_text(pre+start_methods+methods+main)
    subprocess.run(['g++','-DOPTICRAFT_WORLDGEN_PARITY_AUDIT=1','-std=c++20','-O2','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(root/'src'),'-I',str(root/'tools/tests/fake_vulkan'),'-I',str(root/'external/opensimplex'),str(f),'-o',str(t/'test')],check=True)
    subprocess.run([str(t/'test')],cwd=t,check=True)

assert "baseTicket_=0; // a new dispatch" in src and "i==6?VK_BUFFER_USAGE_TRANSFER_SRC_BIT" in src
