#include "world/chunks/Far_Wall_Run_Merger.h"
#include "world/chunks/Orgasm_Far_Empty_Mask.h"
#include <unordered_map>
#include "utils/profiling/Mesh_Trace.h"
#include "utils/profiling/Orgasm_Memory_Trace.h"
#include <cstdlib>
#include <string_view>
#include "rendering/vulkan/rendering/VulkanLiveWorldRenderer.h"
#include "rendering/vulkan/resources/VulkanBlockCatalog.h"
#include "world/blocks/Block_Types.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/chunks/Orgasm_Far_Voxel.h"
#include "world/chunks/Orgasm_Far_Tree.h"
#include "world/chunks/Orgasm_Far_Mushroom.h"
#include "world/chunks/Orgasm_Far_Ice_Spire.h"
#include "world/blocks/Packed_Ice.h"
#include "world/generation/Tree_Pack.h"
#include "world/chunks/Orgasm_Far_Section_Mask.h"
#include "rendering/vulkan/rendering/Far_Mesh_Handoff.h"
#include "rendering/vulkan/rendering/Far_Terrace_Cover.h"
#include "rendering/vulkan/rendering/Far_Mesh_Recall.h"

#include <algorithm>
#include <bit>
#include <array>
#include <chrono>
#if defined(__linux__)
#include <time.h>
#endif
#include <cstdlib>
#include <iostream>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace OptiCraft::Vulkan {
namespace {
struct VisualTreeBox {
    int x0=32767,y0=32767,z0=32767,x1=-32768,y1=-32768,z1=-32768;
    Block_Types material=Block_Types::Air;
    bool valid()const noexcept{return x0<x1&&y0<y1&&z0<z1;}
    void add(const Tree_Pack::Block& b)noexcept{
        if(!valid())material=b.type;
        x0=std::min(x0,int(b.x));y0=std::min(y0,int(b.y));z0=std::min(z0,int(b.z));
        x1=std::max(x1,int(b.x)+1);y1=std::max(y1,int(b.y)+1);z1=std::max(z1,int(b.z)+1);
    }
};
bool visual_leaf(Block_Types id)noexcept{
    switch(id){
    case Block_Types::Oak_Leaf:case Block_Types::Birch_Leaves:case Block_Types::Spruce_Leaves:
    case Block_Types::Jungle_Leaves:case Block_Types::Acacia_Leaves:case Block_Types::Slimewood_Leaves:
    case Block_Types::Beech_Leaves:case Block_Types::Redwood_Leaves:case Block_Types::Mangrove_Leaves:
    case Block_Types::Willow_Leaves:case Block_Types::Skywood_Leaves:case Block_Types::Glowwood_Leaves:
    case Block_Types::Baobab_Leaves:case Block_Types::Palm_Leaves:case Block_Types::Cherry_Leaves:
    case Block_Types::Aspen_Leaves:return true;
    default:return false;
    }
}
bool visual_trunk(Block_Types id)noexcept{
    switch(id){
    case Block_Types::Oak_Log:case Block_Types::Birch_Log:case Block_Types::Spruce_Log:
    case Block_Types::Jungle_Log:case Block_Types::Acacia_Log:case Block_Types::Slimewood_Log:
    case Block_Types::Beech_Log:case Block_Types::Redwood_Log:case Block_Types::Mangrove_Log:
    case Block_Types::Willow_Log:case Block_Types::Skywood_Log:case Block_Types::Glowwood_Log:
    case Block_Types::Baobab_Log:case Block_Types::Palm_Log:case Block_Types::Cherry_Log:
    case Block_Types::Aspen_Log:return true;
    default:return false;
    }
}
struct VisualTreeShape {
    VisualTreeBox trunk,lower,upper;
    std::array<VisualTreeBox,3> tiers;
};
const auto& visual_tree_shapes(){
    static const auto shapes=[]{
        std::array<VisualTreeShape,Tree_Pack::k_species_count*Tree_Pack::k_variants_per_species> out{};
        const auto& pack=Tree_Pack::instance();
        for(size_t i=0;i<out.size();++i){
            auto v=pack.template_at(Tree_Type(i/36),int(i%36));
            VisualTreeBox leaves;
            for(const auto& b:v)if(visual_leaf(b.type))leaves.add(b);
            const int mid=(leaves.y0+leaves.y1)/2;
            const int height=std::max(1,leaves.y1-leaves.y0);
            for(const auto& b:v){
                if(visual_leaf(b.type)){
                    (b.y<mid?out[i].lower:out[i].upper).add(b);
                    const int y=int(b.y)-leaves.y0;
                    out[i].tiers[std::min(2,y*3/height)].add(b);
                }else if(visual_trunk(b.type)&&std::abs(int(b.x))<=1&&std::abs(int(b.z))<=1)out[i].trunk.add(b);
            }
        }
        return out;
    }();
    return shapes;
}
const auto& visual_tree_crowns(){
    // Optional refined source only. The first complete overview never pays
    // for constructing these additional per-template geometry caches.
    static const auto shells=[]{
        std::array<std::vector<Chunk_Residency::Far_Tree_Face>,Tree_Pack::k_species_count*Tree_Pack::k_variants_per_species> out{};
        const auto& pack=Tree_Pack::instance();
        for(size_t i=0;i<out.size();++i){
            std::vector<std::array<int,3>> samples;
            for(const auto& b:pack.template_at(Tree_Type(i/36),int(i%36)))
                if(visual_leaf(b.type))samples.push_back({b.x,b.y,b.z});
            out[i]=Chunk_Residency::far_tree_crown_shell(samples,2,64);
            if(out[i].empty())out[i]=Chunk_Residency::far_tree_crown_shell(samples,3,64);
        }
        return out;
    }();
    return shells;
}
bool far_tree_tiers_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_TREE_TIERS");return !v||v[0]!='0';
    }();return enabled;
}
bool far_shading_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SHADING");return !v||v[0]!='0';
    }();return enabled;
}
bool far_water_bed_enabled()noexcept{
    static const bool enabled=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_WATER_BED");return !v||v[0]!='0';
    }();
    return enabled;
}

}
std::vector<uint32_t> VulkanLiveWorldRenderer::shader(const char* name) const {
    const auto path=shaderDirectory_/(std::string(name)+".spv");
    std::ifstream stream(path,std::ios::binary|std::ios::ate);
    if(!stream)throw std::runtime_error("Missing Vulkan SPIR-V: "+path.string());
    const std::streamsize bytes=stream.tellg();
    if(bytes<4||bytes%4)throw std::runtime_error("Invalid Vulkan SPIR-V byte size: "+path.string());
    std::vector<uint32_t> words(size_t(bytes)/4);
    stream.seekg(0);
    if(!stream.read(reinterpret_cast<char*>(words.data()),bytes)||words[0]!=0x07230203u)
        throw std::runtime_error("Invalid Vulkan SPIR-V contents: "+path.string());
    return words;
}
void VulkanLiveWorldRenderer::initialize(VulkanFrameRuntime& runtime,
       const Block_Registry& blocks,const std::filesystem::path& shaderDir,
       const std::filesystem::path& atlasPng,Config config){
    if(device_ || !runtime.device() || !runtime.physicalDevice())
        throw std::invalid_argument("VulkanLiveWorldRenderer invalid runtime");
    device_=runtime.device();runtime_=&runtime;shaderDirectory_=shaderDir;
    try{
        try{parallelPass_.initialize(runtime);}catch(const std::exception& e){parallelPass_.shutdown();std::cerr<<"[Vulkan] Parallel recording unavailable: "<<e.what()<<'\n';}
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(runtime.physicalDevice(),&props);
        maxIndirectCount_=std::max(1u,props.limits.maxDrawIndirectCount);
        // Splitting the render pass + sampling full depth costs shared memory bandwidth.
        // Prefer the single pass on small/medium iGPU scenes; override for A/B testing.
        hizMinResidents_=props.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU?1024u:256u;
        if(const char* value=std::getenv("OPTICRAFT_VULKAN_HIZ_MIN_RESIDENT")){
            char* end=nullptr;const auto n=std::strtoul(value,&end,10);
            if(end!=value && *end=='\0' && n>=1 && n<=4096)hizMinResidents_=uint32_t(n);
        }
        multiDraw_=runtime.supportsMultiDrawIndirect();
        const char* cacheOpaque=std::getenv("OPTICRAFT_VULKAN_OPAQUE_CACHE");
        opaqueCacheEnabled_=!(cacheOpaque && std::string(cacheOpaque)=="0");
        const auto catalog=GpuBlockCatalog::build(blocks);
        if(catalog.activeBlockDefinitions==0)
            throw std::runtime_error("Vulkan game material registry is empty");
        for(size_t id=0;id<catalog.blocks.size() && id<meshKinds_.size();++id){
            const auto flags=catalog.blocks[id].flags;
            meshKinds_[id]=uint8_t(((flags&VisualOpaqueCube)?1u:0u) |
                ((flags&(VisualAlphaCube|VisualFlora|VisualLiquid|VisualShaped))?2u:0u));
        }
        const char* pages=std::getenv("OPTICRAFT_VULKAN_VOXEL_PAGES");
        if(pages && std::string(pages)=="0")config.streaming.indirectVoxelPages=false;
        if(const char* grow=std::getenv("OPTICRAFT_VULKAN_GROW_VOXEL_ARENAS"))
            if(std::string(grow)=="0")config.streaming.growVoxelArenas=false;
        if(const char* shrink=std::getenv("OPTICRAFT_VULKAN_SHRINK_VOXEL_ARENAS"))
            if(std::string(shrink)=="0")config.streaming.shrinkDelayFrames=0;
        // Dynamic arenas are independently bounded by dense-page and SSBO limits.
        // Only the legacy fixed-address path must reserve 128 KiB per logical slot.
        const bool dynamic=config.streaming.indirectVoxelPages && config.streaming.growVoxelArenas;
        const uint32_t maxSlots=dynamic?65535u:std::min(2048u,props.limits.maxStorageBufferRange/65536u);
        config.streaming.maxResident=std::min(config.streaming.maxResident,maxSlots);
        config.streaming.maxQueued=std::max(config.streaming.maxQueued,config.streaming.maxResident*2u);
        stream_.initialize(runtime.physicalDevice(),device_,config.streaming);
        try {
            std::array<uint32_t,2048> mapVisibility{};
            for(uint32_t id=1;id<65536;++id){const auto& p=get_block_props(static_cast<Block_ID>(id));if(p.is_solid||p.state==Block_State::Liquid)mapVisibility[id/32]|=1u<<(id&31u);}
            minimap_.initialize(runtime.physicalDevice(),device_,shader("minimap_surface.comp"),mapVisibility);
        }catch(const std::exception& e){std::cerr<<"[Vulkan] GPU minimap unavailable: "<<e.what()<<'\n';}
        std::cout<<"[Vulkan] logical chunk slots "<<stream_.plan().capacity()<<'\n';
        compactDraws_=runtime.supportsIndirectCount() && maxIndirectCount_>=stream_.plan().capacity();
        materials_.initialize(runtime.physicalDevice(),device_,catalog);
        atlas_.initialize(runtime.physicalDevice(),device_,atlasPng.string(),16,false,false,config.materialPalette);
        skyPipeline_.initialize(runtime.physicalDevice(),device_,runtime.renderPass(),shader("vignette.vert"),shader("sky.frag"));
        sceneLights_.initialize(runtime.physicalDevice(),device_,skyPipeline_.cloudMask());
        // Default to the vectorized row-mask experiment if subgroup ballots
        // are available on this physical device. The fallback is bit-exact,
        // uses no subgroup instructions, and shares the same GPU mesh ABI.
        VkPhysicalDeviceSubgroupProperties subgroup{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES};
        VkPhysicalDeviceProperties2 subgroupProperties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        subgroupProperties.pNext=&subgroup;
        vkGetPhysicalDeviceProperties2(runtime.physicalDevice(),&subgroupProperties);
        const char* ballotSetting=std::getenv("OPTICRAFT_VULKAN_MESH_BALLOT");
        const bool ballotEnabled=!(ballotSetting && std::string_view(ballotSetting)=="0") &&
            (subgroup.supportedStages & VK_SHADER_STAGE_COMPUTE_BIT)!=0u &&
            (subgroup.supportedOperations & VK_SUBGROUP_FEATURE_BASIC_BIT)!=0u &&
            (subgroup.supportedOperations & VK_SUBGROUP_FEATURE_BALLOT_BIT)!=0u &&
            subgroup.subgroupSize>=8u && subgroup.subgroupSize<=32u;
        std::cout<<"[Vulkan] opaque mesh row masks: "
                 <<(ballotEnabled?"subgroup ballot":"portable scalar")
                 <<" (subgroup "<<subgroup.subgroupSize<<")\n";
        auto oc=shader(ballotEnabled?"voxel_count_ballot.comp":"voxel_count.comp");
        auto oe=shader(ballotEnabled?"voxel_emit_ballot.comp":"voxel_emit.comp");
        auto of=shader("voxel_finalize.comp"),op=shader("voxel_publish.comp");
        auto mc=shader("voxel_misc_count.comp"),me=shader("voxel_misc_emit.comp");
        std::vector<uint32_t> firstMixed;
        const char* firstDrawFlag=std::getenv("OPTICRAFT_VULKAN_FIRST_DRAW");
        const char* firstMixedFlag=std::getenv("OPTICRAFT_VULKAN_FIRST_DRAW_MIXED");
        if(compactDraws_&&(!firstDrawFlag||firstDrawFlag[0]!='0')&&(!firstMixedFlag||firstMixedFlag[0]!='0')){
            try{firstMixed=shader("voxel_first_mixed.comp");}
            catch(const std::exception& e){std::cerr<<"[Vulkan] mixed first preview shader unavailable: "<<e.what()<<'\n';}
        }
        VulkanChunkMeshing::Shaders programs{oc,oe,of,op,mc,me,firstMixed};
        meshing_.initialize(runtime.physicalDevice(),device_,stream_,materials_,
                            config.meshing,programs,runtime.pipelineCache());
        const auto normalCuller=shader("voxel_cull.comp");
        const auto miscCuller=shader("voxel_misc_cull.comp");
        for(auto& f:indirect_){
            const VkDeviceSize bytes=VkDeviceSize(stream_.plan().capacity())*
                sizeof(VkDrawIndirectCommand);
            const auto usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|
                VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
            f.opaque.create(runtime.physicalDevice(),device_,bytes,usage,
                            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            const auto miscBytes=bytes*(stream_.plan().capacity()>2048u?2u:1u);
            f.misc.create(runtime.physicalDevice(),device_,miscBytes,usage,
                          VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            const auto counterUsage=usage|VK_BUFFER_USAGE_TRANSFER_DST_BIT|
                (Mesh_Trace::on()?VK_BUFFER_USAGE_TRANSFER_SRC_BIT:0u);
            f.opaqueCount.create(runtime.physicalDevice(),device_,4,counterUsage,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            f.miscCount.create(runtime.physicalDevice(),device_,4,counterUsage,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            if(compactDraws_)try{
                f.miscSubmitCount.create(runtime.physicalDevice(),device_,4,
                    VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            }catch(const VulkanBufferError& e){
                if(e.result==VK_ERROR_DEVICE_LOST)throw;
                f.miscSubmitCount.destroy(); // preserve the original draw path
            }catch(const std::exception&){f.miscSubmitCount.destroy();}
            VulkanCullerBuffers a{};a.compact=compactDraws_;
            const char* bins=std::getenv("OPTICRAFT_VULKAN_OPAQUE_BINS");
            a.opaqueDepthBins=!(bins && std::string(bins)=="0");
            a.buffers={stream_.opaqueSlots(),stream_.publishedDraws(),
                       stream_.liveSlotIndices(),f.opaque.buffer(),f.opaqueCount.buffer()};
            a.byteSizes={VkDeviceSize(stream_.plan().capacity())*sizeof(GpuChunkSlot),
                bytes,VkDeviceSize(stream_.plan().capacity())*4,bytes,4};
            f.opaqueCuller.initialize(runtime.physicalDevice(),device_,a,normalCuller);
            hizBuffers_[size_t(&f-indirect_.data())]=a;
            // Back-to-front raw list for alpha; the partition reverses the depth list.
            VulkanCullerBuffers b{};b.compact=false;b.depthSort=true;b.chunkSlotStride=sizeof(GpuMiscSlot);
            b.buffers={stream_.miscSlots(),meshing_.miscPublishedDraws(),
                       stream_.liveSlotIndices(),f.misc.buffer(),f.miscCount.buffer()};
            b.byteSizes={VkDeviceSize(stream_.plan().capacity())*sizeof(GpuMiscSlot),
                bytes,VkDeviceSize(stream_.plan().capacity())*4,miscBytes,4};
            f.miscCuller.initialize(runtime.physicalDevice(),device_,b,miscCuller);
        }
        const char* fullMixedFlag=std::getenv("OPTICRAFT_VULKAN_FIRST_DRAW_FULL_MIXED");
        if((!fullMixedFlag||fullMixedFlag[0]!='0')&&!firstMixed.empty()){
            try{
                const VkDeviceSize bytes=VkDeviceSize(stream_.plan().capacity())*sizeof(VkDrawIndirectCommand);
                for(auto& f:indirect_)f.previewMisc.create(runtime.physicalDevice(),device_,bytes,
                    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            }catch(const VulkanBufferError& e){
                if(e.result==VK_ERROR_DEVICE_LOST)throw;
                for(auto& f:indirect_)f.previewMisc.destroy();
                std::cerr<<"[Vulkan] full mixed first preview disabled: "<<e.what()<<'\n';
            }catch(const std::exception& e){
                for(auto& f:indirect_)f.previewMisc.destroy();
                std::cerr<<"[Vulkan] full mixed first preview disabled: "<<e.what()<<'\n';
            }
        }
        if(Mesh_Trace::on())for(auto& trace:traceReadback_)
            trace.buffer.create(runtime.physicalDevice(),device_,8,VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        std::array<VkBuffer,VulkanFrameRuntime::kFramesInFlight> alphaInputs{};
        for(size_t i=0;i<alphaInputs.size();++i)alphaInputs[i]=indirect_[i].misc.buffer();
        alphaSort_.initialize(runtime,alphaInputs,VkDeviceSize(stream_.plan().capacity())*sizeof(VkDrawIndirectCommand),meshing_.miscQuads(),meshing_.miscQuadBytes(),materials_.blockDescriptors(),materials_.blockDescriptorBytes(),shader("voxel_alpha_sort.comp"));
        createGraphics(runtime.renderPass());
        createHiZ();
        uiPipeline_.initialize(runtime,shader("ui.vert"),shader("ui.frag"));
        vignettePipeline_.initialize(device_,runtime.renderPass(),shader("vignette.vert"),shader("vignette.frag"));
        itemPipeline_.initialize(runtime,miscPipeline_.atlasSetLayout(),sceneLights_.layout(),shader("item.vert"),shader("item.frag"));
        if(Chunk_Residency::surface_proxy_mode()!=Chunk_Residency::SurfaceProxyMode::Off){
            try{
                proxyPipeline_.initialize(runtime,miscPipeline_.atlasSetLayout(),sceneLights_.layout(),shader("item.vert"),shader("item.frag"));
                proxyEnabled_=true;
            }catch(...){proxyPipeline_.shutdown();proxyEnabled_=false;}
        }
        if(Chunk_Residency::far_horizon_enabled())try{
            farHorizonPipeline_.initialize(runtime,miscPipeline_.atlasSetLayout(),sceneLights_.layout(),shader("item_far.vert"),shader("item.frag"));
            farHorizonEnabled_=true;
        }catch(const VulkanBufferError& e){farHorizonPipeline_.shutdown();farHorizonEnabled_=false;if(e.result==VK_ERROR_DEVICE_LOST)throw;}
        catch(...){farHorizonPipeline_.shutdown();farHorizonEnabled_=false;}
        if(farHorizonEnabled_)try{
            farSavedPipeline_.initialize(runtime,miscPipeline_.atlasSetLayout(),sceneLights_.layout(),shader("item_far.vert"),shader("item.frag"));
            farSavedEnabled_=true;
        }catch(...){farSavedPipeline_.shutdown();farSavedEnabled_=false;}
        rainPipeline_.initialize(runtime,miscPipeline_.atlasSetLayout(),sceneLights_.layout(),shader("item.vert"),shader("item.frag"));
        entityPipeline_.initialize(runtime,miscPipeline_.atlasSetLayout(),sceneLights_.layout(),shader("entity.vert"),shader("entity.frag"));
        const auto initial=config.meshing.workBudget?config.meshing.workBudget:config.meshing.batchLimit*8u;
        workBudget_.reset(std::min(initial,8u),initial*2u);
        // Timestamp queries are optional. If the queue cannot timestamp, keep the static work budget.
        uint32_t familyCount=0;
        vkGetPhysicalDeviceQueueFamilyProperties(runtime.physicalDevice(),&familyCount,nullptr);
        std::vector<VkQueueFamilyProperties> families(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(runtime.physicalDevice(),&familyCount,families.data());
        const auto family=runtime.graphicsQueueFamily();
        if(family<familyCount && families[family].timestampValidBits && props.limits.timestampPeriod>0){
            VkQueryPoolCreateInfo info{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            info.queryType=VK_QUERY_TYPE_TIMESTAMP;info.queryCount=kQueriesPerFrame*VulkanFrameRuntime::kFramesInFlight;
            VkQueryPool queries=VK_NULL_HANDLE;
            if(vkCreateQueryPool(device_,&info,nullptr,&queries)==VK_SUCCESS){
                meshQueries_=queries;timestampBits_=families[family].timestampValidBits;
                timestampNs_=props.limits.timestampPeriod;
            }
        }
    }catch(...){shutdown();throw;}
}
void VulkanLiveWorldRenderer::createHiZ(){
    hiz_.shutdown();
    const char* setting=std::getenv("OPTICRAFT_VULKAN_HIZ");
    const std::string_view hizSetting=setting?setting:"";
    if(!runtime_->supportsDepthPyramid() || hizSetting=="0")return;
    try{
        std::array<VkBuffer,VulkanFrameRuntime::kFramesInFlight> misc{};
        for(size_t i=0;i<misc.size();++i)misc[i]=indirect_[i].misc.buffer();
        hiz_.initialize(*runtime_,hizBuffers_,shader("voxel_hiz_build.comp"),shader("voxel_hiz.comp"),misc,meshing_.miscQuads(),meshing_.miscQuadBytes());
    }
    catch(const std::exception& e){std::cerr<<"[Vulkan] Hi-Z unavailable: "<<e.what()<<'\n';}
    std::cout<<"[Vulkan] Hi-Z "<<(hiz_.ready()?"available, min residents ":"disabled, threshold ")<<hizMinResidents_<<'\n';
}
void VulkanLiveWorldRenderer::createGraphics(VkRenderPass pass){
    if(!pass)throw std::invalid_argument("Vulkan render pass not ready");
    // Frame runtime waits for the entire device on the rare swapchain resize;
    // recreating pipelines here is safe after that transition, never per frame.
    opaquePipeline_.shutdown();miscPipeline_.shutdown();
    const auto mv=shader("voxel_misc.vert"),mf=shader("voxel_misc.frag");
    miscPipeline_.initialize(device_,pass,meshing_.miscLayout(),alphaSort_.layout(),sceneLights_.layout(),mv,mf,true);
    const auto ov=shader("voxel_textured.vert"),of=shader("voxel_textured.frag");
    opaquePipeline_.initialize(device_,pass,miscPipeline_.atlasSetLayout(),
                               stream_,meshing_,materials_,sceneLights_.layout(),ov,of);
    pipelineSwapchainGeneration_=runtime_->swapchainGeneration();
}
void VulkanLiveWorldRenderer::recordIndirect(VkCommandBuffer cmd,VkBuffer commands,
                                             uint32_t count,VkBuffer countBuffer)const{
    if(!count)return;
    if(countBuffer){
        vkCmdDrawIndirectCount(cmd,commands,0,countBuffer,0,count,sizeof(VkDrawIndirectCommand));
        return;
    }
    for(uint32_t first=0;first<count;){
        const uint32_t batch=multiDraw_?std::min(maxIndirectCount_,count-first):1u;
        vkCmdDrawIndirect(cmd,commands,VkDeviceSize(first)*sizeof(VkDrawIndirectCommand),
                          batch,sizeof(VkDrawIndirectCommand));
        first+=batch;
    }
}
bool VulkanLiveWorldRenderer::preferFarTerrain(int x,int z)const noexcept{
    if(!Chunk_Residency::far_continuous_enabled()||!Chunk_Residency::far_voxels_enabled()||
       !farHorizonEnabled_||!preparedFarHorizon_||!farWindow_.bounds(x,z))return false;
    const int cx=farWindow_.x+farWindow_.side/2,cz=farWindow_.z+farWindow_.side/2;
    if(std::max(std::abs(x-cx),std::abs(z-cz))<=Chunk_Residency::far_horizon_protected_radius)return false;
    const int side=Chunk_Residency::far_horizon_side;
    const int ox=preparedFarHorizon_->centerX-side/2,oz=preparedFarHorizon_->centerZ-side/2;
    return x>=ox&&z>=oz&&x<ox+side&&z<oz+side;
}
void VulkanLiveWorldRenderer::prepareSurfacePreview(const VulkanFrameRuntime::Frame& frame,bool drawWorld){
    if(!proxyEnabled_)return;
    const auto snapshot=drawWorld?surfacePreview_:std::shared_ptr<const Chunk_Residency::SurfaceFrame>{};
    if(!snapshot&&!preparedSurfacePreview_)return; // no proxy demand in a small view
    const bool usingFar=Chunk_Residency::far_continuous_enabled()&&Chunk_Residency::far_voxels_enabled()&&farHorizonEnabled_&&bool(farHorizon_)&&bool(preparedFarHorizon_);
    if(snapshot!=preparedSurfacePreview_||proxyDrawRevision_!=drawRevision_||usingFar!=proxyUsingFarTerrain_||
       (usingFar&&proxyFarTerrain_!=preparedFarHorizon_)){
        proxyUsingFarTerrain_=usingFar;proxyFarTerrain_=usingFar?preparedFarHorizon_:nullptr;
        proxyVertices_.clear();
        if(snapshot){
            // Conservative cell replacement: exact GPU publication of the
            // corresponding surface level wins; an empty authoritative
            // resident also suppresses a coarse cell. No GPU slot is allocated
            // for an approximation, and it can never be promoted or saved.
            const auto quad=[&](glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d,glm::vec3 n,glm::vec4 uv){
                const auto v=[&](glm::vec3 p,float u,float t){return ItemVertex{p.x,p.y,p.z,u,t,n.x,n.y,n.z,240.f};};
                const auto A=v(a,uv.x,uv.y),B=v(b,uv.z,uv.y),C=v(c,uv.z,uv.w),D=v(d,uv.x,uv.w);
                proxyVertices_.insert(proxyVertices_.end(),{A,B,C,A,C,D});
            };
            size_t superColumns=0;for(const auto& t:snapshot->tiles)if(t.span>=4)superColumns+=size_t(t.span)*t.span;
            proxyVertices_.reserve(snapshot->tiles.size()*4*30+superColumns*54);
            const auto acknowledged=snapshot->acknowledgements();
            std::array<uint8_t,Chunk_Residency::max_surface_tiles> visible{};
            std::array<uint64_t,Chunk_Residency::max_surface_tiles> superVisible{};
            std::unordered_map<uint64_t,float> parentTop;
            const auto key=[](int x,int z){return (uint64_t(uint32_t(x))<<32)|uint32_t(z);};
            const size_t tileCount=std::min<size_t>(snapshot->tiles.size(),visible.size());
            const auto sectionY=[](int y){return y>=0?y/32:(y+1)/32-1;};
            const auto structureVisible=[&](const Structure_Silhouette::Column& c,int y){
                const auto resident=stream_.plan().lookup({snapshot->dimension,c.x,y,c.z});
                return !resident||(resident->meshKinds!=0&&!meshing_.currentPublished(resident->slot,resident->generation));
            };
            const auto settlementDelegated=[&](const Structure_Silhouette::Column& c){
                return c.sources==1 && usingFar && preferFarTerrain(c.x,c.z) &&
                    farWindow_.contains(c.x,c.z) && preparedFarHorizon_->settlements &&
                    preparedFarHorizon_->settlements->covers(c.x,c.z);
            };
            const auto structuresPending=[&](const Chunk_Residency::SurfaceTile& tile){
                if(!tile.structures)return false;
                for(const auto& c:tile.structures->columns)if(tile.contains(c.x,c.z)&&!settlementDelegated(c))for(const auto& b:c.bins)if(b.occupied){
                    for(int y=sectionY(int(b.y0));y<=sectionY(int(b.y1)-1);++y)
                        if(structureVisible(c,y))return true;
                }
                return false;
            };
            size_t structureColumns=0,structureBins=0,structureQuads=0,structureSources=0,delegated=0;
            parentTop.reserve(tileCount*4+superColumns);
            size_t superDrawTiles=0,superDrawColumns=0,superTopQuads=0,superPartial=0,macroDrawTiles=0,macroDrawColumns=0;
            for(size_t tileIndex=0;tileIndex<tileCount;++tileIndex){
                if(Chunk_Residency::SurfaceFrame::acknowledged(acknowledged,tileIndex))continue;
                const auto& tile=snapshot->tiles[tileIndex];
                if(tile.span>=4&&!tile.superDetail)continue;
                bool terrainPending=false;
                if(tile.span>=4&&tile.superDetail){
                    using namespace Chunk_Residency;
                    for(int dz=0;dz<tile.span;++dz)for(int dx=0;dx<tile.span;++dx){
                        const auto k=super_column(dx,dz,tile.span);const int cx=tile.x+dx,cz=tile.z+dz;
                        if(!tile.contains(cx,cz))continue;
                        const int blockY=int(tile.superDetail->columnTop[k])-1;
                        const int y=blockY>=0?blockY/32:(blockY+1)/32-1;
                        const auto resident=stream_.plan().lookup({snapshot->dimension,cx,y,cz});
                        if(resident&&(resident->meshKinds==0||meshing_.currentPublished(resident->slot,resident->generation)))continue;
                        terrainPending=true;
                        if(preferFarTerrain(cx,cz)){++delegated;continue;}
                        superVisible[tileIndex]|=uint64_t{1}<<k;
                        const auto& cell=tile.cells[super_quadrant(dx,dz,tile.span)];
                        parentTop.emplace(key(cx,cz),float(cell.top)-(cell.water?.125f:0.f));
                    }
                    if(!terrainPending&&!structuresPending(tile))snapshot->acknowledge(tileIndex);
                    continue;
                }
                for(size_t i=0;i<tile.cells.size();++i){
                    const auto& cell=tile.cells[i];const auto [cx,cz]=tile.cellColumn(i);
                    if(!tile.contains(cx,cz))continue;
                    const int blockY=int(cell.top)-1;
                    const int y=blockY>=0?blockY/32:(blockY+1)/32-1;
                    const auto resident=stream_.plan().lookup({snapshot->dimension,cx,y,cz});
                    if(resident&&(resident->meshKinds==0||meshing_.currentPublished(resident->slot,resident->generation)))continue;
                    terrainPending=true;
                    if(preferFarTerrain(cx,cz)){++delegated;continue;}
                    visible[tileIndex]|=uint8_t(1u<<i);
                    if(tile.span==2)parentTop.emplace(key(cx,cz),float(cell.top)-(cell.water?.125f:0.f));
                }
                if(!terrainPending&&!structuresPending(tile))snapshot->acknowledge(tileIndex);
            }
            if(Mesh_Trace::on()){
                size_t footprint=0,drawn=0;
                for(size_t i=0;i<tileCount;++i){
                    const auto span=snapshot->tiles[i].span;
                    footprint+=std::popcount(snapshot->tiles[i].coverage_mask());
                    drawn+=span>=4?std::popcount(superVisible[i]):span==2?std::popcount(visible[i]):size_t(visible[i]!=0);
                }
                Mesh_Trace::event("org_surface_proxy_cols",drawn,footprint,snapshot->revision);
                if(delegated)Mesh_Trace::event("org_far_terrain_delegated",delegated,drawn,footprint,snapshot->revision);
            }
            constexpr int dx[4]={-1,1,0,0},dz[4]={0,0,-1,1};
            for(size_t tileIndex=0;tileIndex<tileCount;++tileIndex){
                if(Chunk_Residency::SurfaceFrame::acknowledged(acknowledged,tileIndex))continue;
                const auto& tile=snapshot->tiles[tileIndex];
                // Coarse building bins retain their own per-column vertical
                // sections even inside a high-tier terrain tile. Omit every
                // section already represented by authoritative geometry.
                if(tile.structures)for(const auto& c:tile.structures->columns)if(tile.contains(c.x,c.z)&&!settlementDelegated(c)){
                    bool drewColumn=false;
                    for(const auto& b:c.bins)if(b.occupied){
                        const float x=float(c.x)*32.f+b.x0,z=float(c.z)*32.f+b.z0,
                            X=float(c.x)*32.f+b.x1,Z=float(c.z)*32.f+b.z1;
                        const auto& props=get_block_props(static_cast<Block_Types>(b.material));
                        bool drewBin=false;
                        for(int cy=sectionY(int(b.y0));cy<=sectionY(int(b.y1)-1);++cy){
                            if(!structureVisible(c,cy))continue;
                            const float lo=float(std::max<int>(b.y0,cy*32)),hi=float(std::min<int>(b.y1,(cy+1)*32));
                            if(hi<=lo)continue;
                            quad({x,lo,z},{x,lo,Z},{x,hi,Z},{x,hi,z},{-1,0,0},props.uv_side);
                            quad({X,lo,Z},{X,lo,z},{X,hi,z},{X,hi,Z},{1,0,0},props.uv_side);
                            quad({X,lo,z},{x,lo,z},{x,hi,z},{X,hi,z},{0,0,-1},props.uv_side);
                            quad({x,lo,Z},{X,lo,Z},{X,hi,Z},{x,hi,Z},{0,0,1},props.uv_side);
                            structureQuads+=4;
                            if(hi==float(b.y1)){quad({x,hi,Z},{X,hi,Z},{X,hi,z},{x,hi,z},{0,1,0},props.uv_top);++structureQuads;}
                            drewBin=true;
                        }
                        if(drewBin){++structureBins;drewColumn=true;}
                    }
                    if(drewColumn){++structureColumns;structureSources|=c.sources;}
                }
                if(tile.span>=4&&!tile.superDetail)continue;
                if(tile.span>=4&&tile.superDetail){
                    using namespace Chunk_Residency;
                    const auto& detail=*tile.superDetail;
                    const auto mask=superVisible[tileIndex];
                    if(mask&&tile.span==8){++macroDrawTiles;macroDrawColumns+=std::popcount(mask);}
                    if(mask){++superDrawTiles;superDrawColumns+=std::popcount(mask);superPartial+=mask!=SurfaceTile::full_mask(tile.span);}
                    // Fully visible 64-block quadrant needs one top quad.
                    // If exact geometry has replaced a child, use only the
                    // still-visible 32-block columns; edges remain stitched.
                    const int half=tile.span/2;const float quadrantWidth=float(half)*32.f;
                    for(int sz=0;sz<tile.span;++sz)for(int sx=0;sx<tile.span;++sx){
                        const auto k=super_column(sx,sz,tile.span),q=super_quadrant(sx,sz,tile.span);
                        if(!(superVisible[tileIndex]&(uint64_t{1}<<k)))continue;
                        const auto& cell=tile.cells[q];
                        const int cx=tile.x+sx,cz=tile.z+sz;
                        const float x=float(cx)*32.f,z=float(cz)*32.f,X=x+32.f,Z=z+32.f;
                        const float h=float(cell.top)-(cell.water?.125f:0.f);
                        const auto& props=get_block_props(static_cast<Block_Types>(cell.material));
                        const uint64_t quadrantMask=super_quadrant_mask(tile.span,q);
                        if((mask&quadrantMask)==quadrantMask){
                            if((sx%half)==0&&(sz%half)==0){
                                quad({x,h,z+quadrantWidth},{x+quadrantWidth,h,z+quadrantWidth},{x+quadrantWidth,h,z},{x,h,z},{0,1,0},props.uv_top);
                                ++superTopQuads;
                            }
                        }else{
                            quad({x,h,Z},{X,h,Z},{X,h,z},{x,h,z},{0,1,0},props.uv_top);
                            ++superTopQuads;
                        }
                        const auto wall=[&](int d,float lo,float from,float to){
                            if(lo>=h)return;
                            switch(d){
                            case 0:quad({x,lo,z+from},{x,lo,z+to},{x,h,z+to},{x,h,z+from},{-1,0,0},props.uv_side);break;
                            case 1:quad({X,lo,z+to},{X,lo,z+from},{X,h,z+from},{X,h,z+to},{1,0,0},props.uv_side);break;
                            case 2:quad({x+to,lo,z},{x+from,lo,z},{x+from,h,z},{x+to,h,z},{0,0,-1},props.uv_side);break;
                            case 3:quad({x+from,lo,Z},{x+to,lo,Z},{x+to,h,Z},{x+from,h,Z},{0,0,1},props.uv_side);break;
                            }
                        };
                        for(int d=0;d<4;++d){
                            const auto parent=parentTop.find(key(cx+dx[d],cz+dz[d]));
                            if(parent!=parentTop.end()){wall(d,parent->second,0,32);continue;}
                            const int nx=sx+dx[d],nz=sz+dz[d];
                            if(nx>=0&&nx<tile.span&&nz>=0&&nz<tile.span){
                                const auto n=super_column(nx,nz,tile.span);
                                constexpr size_t f[4][2]={{1,3},{0,2},{2,3},{0,1}};
                                wall(d,super_fine_height(detail,n,f[d][0]),0,16);
                                wall(d,super_fine_height(detail,n,f[d][1]),16,32);
                            }else{
                                const auto offset=size_t((d<2?sz:sx)%half)*2;
                                wall(d,super_edge_height(detail,q,d,offset),0,16);
                                wall(d,super_edge_height(detail,q,d,offset+1),16,32);
                            }
                        }
                    }
                    continue;
                }
                for(size_t i=0;i<tile.cells.size();++i){
                    if(!(visible[tileIndex]&(1u<<i)))continue;
                    const auto& cell=tile.cells[i];const auto [cx,cz]=tile.cellColumn(i);
                    const float step=16.f*tile.span;
                    const float x=float(tile.x)*32.f+float(i%2)*step,z=float(tile.z)*32.f+float(i/2)*step;
                    const float h=float(cell.top)-(cell.water?.125f:0.f),X=x+step,Z=z+step;
                    const auto& props=get_block_props(static_cast<Block_Types>(cell.material));
                    quad({x,h,Z},{X,h,Z},{X,h,z},{x,h,z},{0,1,0},props.uv_top);
                    const auto wall=[&](int d,float lo,float from,float to){
                        if(lo>=h)return;
                        switch(d){
                            case 0:quad({x,lo,z+from},{x,lo,z+to},{x,h,z+to},{x,h,z+from},{-1,0,0},props.uv_side);break;
                            case 1:quad({X,lo,z+to},{X,lo,z+from},{X,h,z+from},{X,h,z+to},{1,0,0},props.uv_side);break;
                            case 2:quad({x+to,lo,z},{x+from,lo,z},{x+from,h,z},{x+to,h,z},{0,0,-1},props.uv_side);break;
                            case 3:quad({x+from,lo,Z},{x+to,lo,Z},{x+to,h,Z},{x+from,h,Z},{0,0,1},props.uv_side);break;
                        }
                    };
                    for(int d=0;d<4;++d){
                        const bool external=tile.span==2||(d==0&&i%2==0)||(d==1&&i%2==1)||
                            (d==2&&i/2==0)||(d==3&&i/2==1);
                        const auto neighbor=external?parentTop.find(key(cx+dx[d],cz+dz[d])):parentTop.end();
                        if(neighbor!=parentTop.end())wall(d,neighbor->second,0,step);
                        else if(tile.span==2){
                            // One parent side matches the two adjacent fine
                            // edge heights, rather than stretching a vertical
                            // face across both child edges.
                            wall(d,cell.fineNeighbor[d][0],0,step*.5f);
                            wall(d,cell.fineNeighbor[d][1],step*.5f,step);
                        }else wall(d,cell.neighbor[d],0,step);
                    }
                }
            }
            if(superDrawTiles&&Mesh_Trace::on())Mesh_Trace::event("org_surface_super_draw",superDrawTiles,superDrawColumns,superTopQuads,superPartial);
            if(macroDrawTiles&&Mesh_Trace::on())Mesh_Trace::event("org_surface_macro_draw",macroDrawTiles,macroDrawColumns);
            if(structureColumns&&Mesh_Trace::on())Mesh_Trace::event("org_surface_structure_draw",structureColumns,structureBins,structureQuads,structureSources);

        }
        preparedSurfacePreview_=snapshot;proxyDrawRevision_=drawRevision_;++proxyVertexRevision_;
        if(Mesh_Trace::on())Mesh_Trace::event("org_surface_proxy",snapshot?snapshot->tiles.size():0,proxyVertices_.size());
    }
    proxyPipeline_.prepareImmutable(frame,proxyVertices_,proxyVertexRevision_);
}
std::unique_ptr<VulkanLiveWorldRenderer::FarMeshData> VulkanLiveWorldRenderer::buildFarMesh(
        std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> snapshot,std::stop_token stop,bool compactSupported,
        std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> previous,
        std::shared_ptr<const Far_Cell_Owner_Map> previousOwner){
    if(!snapshot||stop.stop_requested())return {};
    auto data=std::make_unique<FarMeshData>();data->source=snapshot;
    static const bool compactY=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_COMPACT_Y");return !v||v[0]!='0';}();
    static const bool pagedY=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_PAGED_MESH");return !v||v[0]!='0';}();
    data->vertices.enableCompact(compactSupported&&compactY&&Chunk_Residency::far_voxels_enabled(),pagedY);
            // Dense owner map for the immutable square: equal-level
            // neighbors share exact endpoints, so emit skirts only at
            // nonmatching LOD edges or the outside boundary.
            constexpr int side=Chunk_Residency::far_horizon_side;
            const int originX=snapshot->centerX-side/2,originZ=snapshot->centerZ-side/2;
            static const bool compactOwner=[]{
                const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_COMPACT_OWNER");return !v||v[0]!='0';
            }();
            static const bool reuseOwner=[]{
                const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_OWNER_REUSE");return !v||v[0]!='0';
            }();
            const auto ownerStart=std::chrono::steady_clock::now();
            auto ownerMap=prepare_far_cell_owner(*snapshot,side,compactOwner,
                reuseOwner?previous.get():nullptr,reuseOwner?previousOwner:nullptr,stop);
            if(!ownerMap||stop.stop_requested())return {};
            const bool reused=ownerMap==previousOwner;
            const Far_Cell_Owner_Map& owner=*ownerMap;
            if(Mesh_Trace::on())Mesh_Trace::event("org_far_owner_prepare",reused,owner.bytes(),
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-ownerStart).count(),
                snapshot->centerX,snapshot->centerZ);
            const auto ownerAt=[&](int x,int z)->int32_t{
                x-=originX;z-=originZ;
                return x<0||z<0||x>=side||z>=side?-1:owner[size_t(z)*side+x];
            };
            const auto seam=[&](const auto& t,int direction){
                const bool alongZ=direction<2;
                const int nx=direction==0?t.x-1:direction==1?t.x+t.w:t.x;
                const int nz=direction==2?t.z-1:direction==3?t.z+t.d:t.z;
                const auto k=ownerAt(nx,nz);
                if(k<0)return true;
                const auto& adjacent=snapshot->cells[size_t(k)];
                return alongZ?(adjacent.z!=t.z||adjacent.d!=t.d):(adjacent.x!=t.x||adjacent.w!=t.w);
            };
            size_t estimate=snapshot->cells.size()*3;
            if(Chunk_Residency::far_voxels_enabled()){
                estimate=snapshot->trees.size()*18+(snapshot->sky?snapshot->sky->ranges.size()*8:0)+(snapshot->settlements?snapshot->settlements->patches.size()*10:0);
                for(const auto& c:snapshot->cells){
                    const int n=Chunk_Residency::far_voxel_subdivisions(*snapshot,c);estimate+=size_t(n)*n*2;
                }
            }
            data->vertices.reserve(estimate);
            const auto quad=[&](glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d,glm::vec3 n,glm::vec4 uv,float light=240.f){
                const uint32_t face=FarItemVertex::pack(n.x,n.y,n.z,light);
                const auto point=[](glm::vec3 p){return std::array<float,3>{p.x,p.y,p.z};};
                data->vertices.push_back(FarItemQuad::pack({point(a),point(b),point(c),point(d)},uv.x,uv.y,uv.z,uv.w,face));
            };
            constexpr float low=float(::Config::world_min_y);
            if(Chunk_Residency::far_voxels_enabled()){
                const auto start=std::chrono::steady_clock::now();
#if defined(__linux__)
                const auto threadMicros=[]()noexcept->int64_t{
                    timespec t{};return clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t)==0?
                        int64_t(t.tv_sec)*1000000+t.tv_nsec/1000:-1;
                };
                const auto cpuStart=Mesh_Trace::on()?threadMicros():-1;
#endif
                size_t patches=0,topQuads=0,shellTrees=0,shellFaces=0,fungalTrees=0,fungalFaces=0,iceSpires=0,iceFaces=0;
                size_t shelterCount=0,shelterTested=0;
                static const bool shelterEnabled=[]{
                    const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SHELTER");return !v||v[0]!='0';
                }();
                static const bool cachePatches=[]{
                    const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_PATCH_CACHE");return !v||v[0]!='0';
                }();
                static const bool localWalls=[]{
                    const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_GRID_WALLS");return !v||v[0]!='0';
                }();
                Chunk_Residency::Far_Voxel_Patch_Cache patchCache;
                if(cachePatches)patchCache.build(*snapshot,stop);
                if(stop.stop_requested())return {};
                const auto lookup=[&](int x,int z,Chunk_Residency::Far_Voxel_Patch& p){
                    return cachePatches?patchCache.at(*snapshot,ownerAt,x,z,p):
                        Chunk_Residency::far_voxel_at(*snapshot,ownerAt,x,z,p);
                };
                const auto centerUV=[](glm::vec4 uv){const glm::vec2 m=(glm::vec2(uv.x,uv.y)+glm::vec2(uv.z,uv.w))*.5f;return glm::vec4(m,m);};
                static const bool canonicalTerrain=[]{
                    const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_CANONICAL_QUAD");return !v||v[0]!='0';
                }();
                size_t canonicalQuads=0;
                const auto rect=[&](float x,float X,float z,float Z,float lo,float hi,uint32_t dir,uint32_t scale8,glm::vec4 uv,uint32_t light){
                    const auto face=FarItemQuad::canonical_face(dir,scale8,light);
                    data->vertices.push_back(FarItemQuad::canonical_rect(x,X,z,Z,lo,hi,uv.x,uv.y,uv.z,uv.w,face));
                    ++canonicalQuads;
                };
                static const bool canonicalDetails=[]{
                    const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_CANONICAL_DETAILS");return !v||v[0]!='0';
                }();
                size_t detailQuads=0;
                const auto detailFace=[&](float x,float X,float z,float Z,float lo,float hi,uint32_t dir,float scale,glm::vec4 uv){
                    if(canonicalDetails&&x<=X&&z<=Z&&lo<=hi){
                        rect(x,X,z,Z,lo,hi,dir,uint32_t(scale*8.f),uv,240u);
                        ++detailQuads;return;
                    }
                    switch(dir){
                        case 0:quad({X,lo,Z},{X,lo,z},{X,hi,z},{X,hi,Z},{scale,0,0},uv);break;
                        case 1:quad({x,lo,z},{x,lo,Z},{x,hi,Z},{x,hi,z},{-scale,0,0},uv);break;
                        case 2:quad({x,hi,Z},{X,hi,Z},{X,hi,z},{x,hi,z},{0,scale,0},uv);break;
                        case 3:quad({x,lo,z},{X,lo,z},{X,lo,Z},{x,lo,Z},{0,-scale,0},uv);break;
                        case 4:quad({x,lo,Z},{X,lo,Z},{X,hi,Z},{x,hi,Z},{0,0,scale},uv);break;
                        case 5:quad({X,lo,z},{x,lo,z},{x,hi,z},{X,hi,z},{0,0,-scale},uv);break;
                    }
                };
                // The source quadtree visits its aligned nodes contiguously.
                // Keep each small spatial band contiguous in the triangle
                // list; the index compactor retains the same index intervals.
                int bx=-1,bz=-1;size_t first=0,firstIndex=0;
                const auto finishBand=[&]{
                    const size_t end=data->vertices.size(),endIndex=data->indexCount();
                    if(end==first)return;
                    FarDrawBand band{{uint32_t(firstIndex),uint32_t(endIndex-firstIndex)},
                        {INFINITY,INFINITY,INFINITY},{-INFINITY,-INFINITY,-INFINITY}};
                    for(size_t k=first;k<end;++k){
                        const auto& v=data->vertices[k];
                        const auto [ymin,ymax]=std::minmax_element(v.y.begin(),v.y.end());
                        const std::array<float,3> lo{v.x0,*ymin,v.z0},hi{v.x1,*ymax,v.z1};
                        for(int d=0;d<3;++d){band.lo[d]=std::min(band.lo[d],lo[d]);band.hi[d]=std::max(band.hi[d],hi[d]);}
                    }
                    data->bands.push_back(band);first=end;firstIndex=endIndex;
                };
                static const bool mergeWalls=[]{
                    const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_WALL_RUNS");return !v||v[0]!='0';
                }();
                static const bool wallProof=Mesh_Trace::on()&&std::getenv("OPTICRAFT_ORGASM_FAR_WALL_PROOF");
                size_t rawWallRuns=0,mergedWallRuns=0,rawWallUnits=0,mergedWallUnits=0;
                uint64_t rawWallHash=0,mergedWallHash=0;
                const auto wallReceipt=[](uint64_t& sum,size_t& units,const auto& p,int dir,int a,int b,float lo){
                    uint64_t h=1469598103934665603ull;
                    const int plane=dir==0?p.x:dir==1?p.x+p.w:dir==2?p.z:p.z+p.d;
                    for(uint32_t v:{uint32_t(dir),uint32_t(plane),std::bit_cast<uint32_t>(lo),std::bit_cast<uint32_t>(p.top),
                        uint32_t(p.material),uint32_t(p.water),uint32_t(p.caveFloor),uint32_t(p.w),uint32_t(p.d)})
                        h=(h^v)*1099511628211ull;
                    for(int u=a;u<b;++u){uint64_t k=(h^uint32_t(u))*1099511628211ull;k^=k>>33;k*=0xff51afd7ed558ccdull;k^=k>>33;sum+=k;++units;}
                };
                Chunk_Residency::Far_Wall_Run_Merger wallMerger;
                std::array<Chunk_Residency::Far_Voxel_Patch,1024> fallback;
                std::array<uint8_t,1024> shelterBuffer;
                for(size_t cellIndex=0;cellIndex<snapshot->cells.size();++cellIndex){
                    const auto& t=snapshot->cells[cellIndex];
                    if(stop.stop_requested())return {};
                    const int xBand=(t.x-snapshot->centerX+256)/8,zBand=(t.z-snapshot->centerZ+256)/8;
                    if(xBand!=bx||zBand!=bz){finishBand();bx=xBand;bz=zBand;}
                    const int n=Chunk_Residency::far_voxel_subdivisions(*snapshot,t);
                    std::span<const Chunk_Residency::Far_Voxel_Patch> grid;
                    if(cachePatches)grid=patchCache.grid(cellIndex);
                    else{
                        for(int j=0;j<n;++j)for(int i=0;i<n;++i)fallback[j*n+i]=Chunk_Residency::far_voxel_patch(*snapshot,t,i,j);
                        grid=std::span<const Chunk_Residency::Far_Voxel_Patch>(fallback.data(),size_t(n)*n);
                    }
                    patches+=size_t(n)*n;
                    std::span<const uint8_t> shelter;
                    const int shelterExtent=t.w*32/n;
                    if(shelterEnabled&&far_shading_enabled()&&snapshot->refined&&snapshot->requestedSamples>=160000u&&
                       shelterExtent<=16&&shelterExtent==t.d*32/n&&!(shelterExtent&(shelterExtent-1))&&
                       Chunk_Residency::far_horizon_distance(snapshot->detailCenterX,snapshot->detailCenterZ,t.x,t.z,t.w,t.d)<64){
                        shelterTested+=size_t(n)*n;
                        // Flat cells still merge exactly as before; only tops
                        // with different local shelter require separate faces.
                        for(int j=0;j<n;++j)for(int i=0;i<n;++i){
                            const auto shade=Chunk_Residency::far_voxel_top_shelter(grid,n,i,j,lookup);
                            shelterBuffer[j*n+i]=shade;
                            shelterCount+=shade!=0;
                        }
                        shelter=std::span<const uint8_t>(shelterBuffer.data(),size_t(n)*n);
                    }
                    topQuads+=Chunk_Residency::far_voxel_greedy_tops(grid,n,[&](const auto& p,int w,int d){
                        const float x=p.x,z=p.z,X=x+p.w*w,Z=z+p.d*d,y=p.top;
                        const auto& props=get_block_props(static_cast<Block_Types>(p.material));
                        const float scale=std::clamp(float(std::max(p.w,p.d))/8.f,1.f,32.f);
                        static const bool waterShading=[]{
                            const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_WATER_SHADING");return !v||v[0]!='0';
                        }();
                        const auto uv=centerUV(props.uv_top);
                        const float light=p.water&&waterShading&&far_shading_enabled()?Chunk_Residency::far_water_light_tag(p.waterDepth):p.caveFloor?128.f:
                             Chunk_Residency::far_shelter_light_tag(shelter.empty()?0:shelter[size_t(&p-grid.data())],p.w);
                        if(canonicalTerrain&&x<=X&&z<=Z)rect(x,X,z,Z,y,y,2u,uint32_t(scale*8.f),uv,uint32_t(light));
                        else quad({x,y,Z},{X,y,Z},{X,y,z},{x,y,z},{0,scale,0},uv,light);
                    },shelter);
                    const auto emitRun=[&](const Chunk_Residency::Far_Voxel_Patch& p,int dir,int a,int b,float lo){
                        ++mergedWallRuns;
                        if(wallProof)wallReceipt(mergedWallHash,mergedWallUnits,p,dir,a,b,lo);
                        const float x=p.x,z=p.z,X=x+p.w,Z=z+p.d,y=p.top;
                        const float scale=std::clamp(float(std::max(p.w,p.d))/8.f,1.f,32.f);
                        const float A=a,B=b;
                        const auto layer=[&](float bottom,float top,Block_Types material,float texScale,bool topCover=false){
                            if(top<=bottom)return;
                            const auto& props=get_block_props(material);
                            const auto uv=centerUV(topCover?props.uv_top:props.uv_side);
                            if(canonicalTerrain&&A<=B&&x<=X&&z<=Z){
                                const uint32_t s=uint32_t(texScale*8.f);
                                if(dir==0||dir==1){rect(x,X,A,B,bottom,top,dir==0?1u:0u,s,uv,240u);return;}
                                if(dir==2||dir==3){rect(A,B,z,Z,bottom,top,dir==2?5u:4u,s,uv,240u);return;}
                            }
                            if(dir==0)quad({x,bottom,A},{x,bottom,B},{x,top,B},{x,top,A},{-texScale,0,0},uv);
                            if(dir==1)quad({X,bottom,B},{X,bottom,A},{X,top,A},{X,top,B},{texScale,0,0},uv);
                            if(dir==2)quad({B,bottom,z},{A,bottom,z},{A,top,z},{B,top,z},{0,0,-texScale},uv);
                            if(dir==3)quad({A,bottom,Z},{B,bottom,Z},{B,top,Z},{A,top,Z},{0,0,texScale},uv);
                        };
                        const auto surface=static_cast<Block_Types>(p.material);
                        // A tall bank is not made of repeating grass tops:
                        // the top skin transitions to soil then rock.
                        static const bool slopeCover=[]{
                            const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SLOPE_COVER");return !v||v[0]!='0';
                        }();
                        const bool covered=surface==Block_Types::Grass||surface==Block_Types::Snow_Block;
                        if(slopeCover&&far_shading_enabled()&&
                           far_terrace_ground_cover(covered,p.water,p.caveFloor,dir<2?p.w:p.d,y-lo)){
                            // A coarse gentle slope represents vegetated or snowy
                            // terrain. Treating each artificial riser as a
                            // one-block slice creates repeated stone stripes.
                            layer(lo,y,surface,scale,true);
                        }else if(far_shading_enabled()&&!p.water&&covered){
                            const float skin=std::max(lo,y-1.f);
                            const bool soil=surface==Block_Types::Grass&&y-lo<=4.f;
                            layer(lo,skin,soil?Block_Types::Dirt:Block_Types::Stone,scale);
                            layer(skin,y,surface,1.f);
                        }else layer(lo,y,surface,scale);

                    };
                    for(int j=0;j<n;++j)for(int i=0;i<n;++i){
                        const auto& p=grid[j*n+i];
                        const auto emitWall=[&](int dir,int a,int b,float lo){
                            ++rawWallRuns;
                            if(wallProof)wallReceipt(rawWallHash,rawWallUnits,p,dir,a,b,lo);
                            if(mergeWalls)wallMerger.add(p,i,j,dir,a,b,lo,emitRun);
                            else emitRun(p,dir,a,b,lo);
                        };
                        if(localWalls)Chunk_Residency::far_voxel_grid_walls(grid,n,i,j,lookup,emitWall);
                        else Chunk_Residency::far_voxel_walls_lookup(p,lookup,emitWall);
                    }
                    if(mergeWalls)wallMerger.finish(emitRun);
                    // A small number of read-only tree silhouettes per cell;
                    // box extents and materials come from the real variant.
                    // The root follows the same visual terrace, never floats
                    // on a mismatched approximate height.
                    if(t.treeCount){
                        const auto& shapes=visual_tree_shapes();
                        for(size_t k=t.firstTree;k<size_t(t.firstTree)+t.treeCount&&k<snapshot->trees.size();++k){
                            const auto& tree=snapshot->trees[k];
                            // A representative forest anchor must not grow
                            // through the observed footprint of a real roof.
                            if(snapshot->settlements&&snapshot->settlements->covers(
                                    Chunk_Residency::far_voxel_column(tree.x),Chunk_Residency::far_voxel_column(tree.z))){
                                const auto& patches=snapshot->settlements->patches;
                                const auto key=std::pair{Chunk_Residency::far_settlement_floor(tree.x,2),Chunk_Residency::far_settlement_floor(tree.z,2)};
                                const auto it=std::lower_bound(patches.begin(),patches.end(),key,[](const auto& p,const auto& key){
                                    return std::pair{Chunk_Residency::far_settlement_floor(p.x,2),Chunk_Residency::far_settlement_floor(p.z,2)}<key;});
                                if(it!=patches.end()&&tree.x>=it->x&&tree.x<it->X&&tree.z>=it->z&&tree.z<it->Z)continue;
                            }
                            Chunk_Residency::Far_Voxel_Patch ground{};
                            if(!lookup(tree.x,tree.z,ground)||ground.water)continue;
                            if(Mushroom_Growth::far_kind(tree.species)){
                                // Visual stem begins exactly at the terrace top.
                                // The occupied faces are shared with the procedural shape.
                                const auto& mushroomFaces=Chunk_Residency::far_mushroom_faces(tree.species);
                                ++fungalTrees;fungalFaces+=mushroomFaces.size();
                                for(const auto& f:mushroomFaces){
                                    const auto& props=get_block_props(f.material);
                                    const float x=tree.x+f.lo[0],X=tree.x+f.hi[0],
                                        y=ground.top+f.lo[1],Y=ground.top+f.hi[1],
                                        z=tree.z+f.lo[2],Z=tree.z+f.hi[2];
                                    const auto side=centerUV(props.uv_side);
                                    switch(f.direction){
                                        case -1:detailFace(x,X,z,Z,y,Y,1,1.f,side);break;
                                        case  1:detailFace(x,X,z,Z,y,Y,0,1.f,side);break;
                                        case -2:detailFace(x,X,z,Z,y,Y,3,1.f,centerUV(props.uv_bottom));break;
                                        case  2:detailFace(x,X,z,Z,y,Y,2,1.f,centerUV(props.uv_top));break;
                                        case -3:detailFace(x,X,z,Z,y,Y,5,1.f,side);break;
                                        case  3:detailFace(x,X,z,Z,y,Y,4,1.f,side);break;
                                    }
                                }
                                continue;
                            }
                            if(tree.species==Ice_Spire::far_kind){
                                const auto& faces=Chunk_Residency::far_ice_spire_faces(tree.variant);
                                const auto& props=get_block_props(Packed_Ice::block);
                                ++iceSpires;iceFaces+=faces.size();
                                const auto side=centerUV(props.uv_side);
                                for(const auto& f:faces){
                                    const float x=tree.x+f.lo[0],X=tree.x+f.hi[0],
                                        y=ground.top+f.lo[1],Y=ground.top+f.hi[1],
                                        z=tree.z+f.lo[2],Z=tree.z+f.hi[2];
                                    switch(f.direction){
                                        case -1:detailFace(x,X,z,Z,y,Y,1,1.f,side);break;
                                        case  1:detailFace(x,X,z,Z,y,Y,0,1.f,side);break;
                                        case -2:detailFace(x,X,z,Z,y,Y,3,1.f,centerUV(props.uv_bottom));break;
                                        case  2:detailFace(x,X,z,Z,y,Y,2,1.f,centerUV(props.uv_top));break;
                                        case -3:detailFace(x,X,z,Z,y,Y,5,1.f,side);break;
                                        case  3:detailFace(x,X,z,Z,y,Y,4,1.f,side);break;
                                    }
                                }
                                continue;
                            }
                            const size_t index=size_t(tree.species)*36+tree.variant;
                            if(index>=shapes.size())continue;
                            const auto& shape=shapes[index];
                            const float root=ground.top-1.f;
                            const auto box=[&](const VisualTreeBox& b){
                                if(!b.valid())return;
                                const float x=tree.x+b.x0,X=tree.x+b.x1,z=tree.z+b.z0,Z=tree.z+b.z1,
                                    lo=root+b.y0,hi=root+b.y1;
                                const auto& props=get_block_props(b.material);
                                const auto side=centerUV(props.uv_side),top=centerUV(props.uv_top);
                                detailFace(x,X,z,Z,lo,hi,2,1.f,top);
                                detailFace(x,X,z,Z,lo,hi,1,1.f,side);
                                detailFace(x,X,z,Z,lo,hi,0,1.f,side);
                                detailFace(x,X,z,Z,lo,hi,5,1.f,side);
                                detailFace(x,X,z,Z,lo,hi,4,1.f,side);
                                detailFace(x,X,z,Z,lo,hi,3,1.f,side);
                            };
                            box(shape.trunk);
                            const int coarseDist=Chunk_Residency::far_horizon_distance(snapshot->centerX,snapshot->centerZ,t.x,t.z,t.w,t.d);
                            static const bool voxelCrowns=[]{
                                const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_VOXEL_CROWNS");return !v||v[0]!='0';
                            }();
                            const int dist=voxelCrowns?Chunk_Residency::far_tree_shape_distance(coarseDist,
                                Chunk_Residency::far_horizon_distance(snapshot->detailCenterX,snapshot->detailCenterZ,t.x,t.z,t.w,t.d),
                                snapshot->refined):coarseDist;
                            // Preserve the template's vertical canopy silhouette:
                            // narrow conifer tips and layered broadleaf crowns,
                            // instead of the same solid box at every distance.
                            const std::vector<Chunk_Residency::Far_Tree_Face>* shell=nullptr;
                            if(voxelCrowns&&snapshot->refined&&far_tree_tiers_enabled()&&dist<8)
                                shell=&visual_tree_crowns()[index];
                            if(shell&&!shell->empty()){
                                ++shellTrees;shellFaces+=shell->size();
                                const auto& props=get_block_props(shape.lower.valid()?shape.lower.material:shape.upper.material);
                                const auto side=centerUV(props.uv_side),topUV=centerUV(props.uv_top),bottom=centerUV(props.uv_bottom);
                                for(const auto& f:*shell){
                                    const float x=tree.x+f.lo[0],X=tree.x+f.hi[0],y=root+f.lo[1],Y=root+f.hi[1],
                                                z=tree.z+f.lo[2],Z=tree.z+f.hi[2];
                                    switch(f.direction){
                                        case -1:detailFace(x,X,z,Z,y,Y,1,1.f,side);break;
                                        case  1:detailFace(x,X,z,Z,y,Y,0,1.f,side);break;
                                        case -2:detailFace(x,X,z,Z,y,Y,3,1.f,bottom);break;
                                        case  2:detailFace(x,X,z,Z,y,Y,2,1.f,topUV);break;
                                        case -3:detailFace(x,X,z,Z,y,Y,5,1.f,side);break;
                                        case  3:detailFace(x,X,z,Z,y,Y,4,1.f,side);break;
                                    }
                                }
                            }else if(far_tree_tiers_enabled()&&dist<16){
                                for(const auto& tier:shape.tiers)box(tier);
                            }else if(dist<16||(far_tree_tiers_enabled()&&dist<32)){
                                box(shape.lower);box(shape.upper);
                            }
                            else {
                                auto crown=shape.lower;
                                if(!crown.valid())crown=shape.upper;
                                else if(shape.upper.valid()){
                                    crown.x0=std::min(crown.x0,shape.upper.x0);crown.y0=std::min(crown.y0,shape.upper.y0);
                                    crown.z0=std::min(crown.z0,shape.upper.z0);crown.x1=std::max(crown.x1,shape.upper.x1);
                                    crown.y1=std::max(crown.y1,shape.upper.y1);crown.z1=std::max(crown.z1,shape.upper.z1);
                                }
                                box(crown);
                            }
                        }
                    }
                }
                finishBand();
                if(snapshot->sky&&!snapshot->sky->footprints.empty()){
                    const auto skyStart=std::chrono::steady_clock::now();
                    const auto& sky=*snapshot->sky;
                    Chunk_Residency::Far_Sky_Lookup skyLookup(sky);
                    const auto grass=centerUV(get_block_props(Block_Types::Grass).uv_top);
                    const auto stone=centerUV(get_block_props(Block_Types::Cloud_Stone).uv_side);
                    const auto bottom=centerUV(get_block_props(Block_Types::Cloud_Stone).uv_bottom);
                    const size_t firstSky=data->indexCount();
                    bx=-1;bz=-1;
                    for(const auto& p:sky.footprints){
                        if(stop.stop_requested())return {};
                        const int xBand=(Chunk_Residency::far_voxel_column(p.x)-snapshot->centerX+256)/8,
                                  zBand=(Chunk_Residency::far_voxel_column(p.z)-snapshot->centerZ+256)/8;
                        if(xBand!=bx||zBand!=bz){finishBand();bx=xBand;bz=zBand;}
                        const float x=p.x,z=p.z,X=x+p.w,Z=z+p.d;
                        const float scale=std::clamp(float(std::max(p.w,p.d))/8.f,1.f,8.f);
                        for(size_t k=p.first;k<size_t(p.first)+p.count;++k){
                            const auto r=sky.ranges[k];const float lo=r.low,hi=float(r.high)+1.f;
                            detailFace(x,X,z,Z,lo,hi,2,scale,grass);
                            detailFace(x,X,z,Z,lo,hi,3,scale,bottom);
                            Chunk_Residency::far_sky_walls(skyLookup,p,r,[&](int dir,int a,int b,int lower,int upper){
                                const float A=a,B=b,L=lower,U=upper;
                                if(dir==0||dir==1)detailFace(x,X,A,B,L,U,dir==0?1u:0u,scale,stone);
                                if(dir==2||dir==3)detailFace(A,B,z,Z,L,U,dir==2?5u:4u,scale,stone);
                            });
                        }
                    }
                    finishBand();
                    if(Mesh_Trace::on())Mesh_Trace::event("org_far_sky_mesh",sky.footprints.size(),sky.ranges.size(),
                        data->indexCount()-firstSky,std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-skyStart).count());
                }
                if(snapshot->settlements&&!snapshot->settlements->patches.empty()){
                    const auto firstSettlement=data->indexCount();
                    bx=-1;bz=-1;
                    using Patch=Chunk_Residency::Far_Building_Patch;
                    const auto key=[](int x,int z){return (uint64_t(uint32_t(Chunk_Residency::far_settlement_floor(x,2)))<<32)|
                        uint32_t(Chunk_Residency::far_settlement_floor(z,2));};
                    std::unordered_map<uint64_t,const Patch*> settlementOwner;settlementOwner.reserve(snapshot->settlements->patches.size());
                    std::vector<const Patch*> order;order.reserve(snapshot->settlements->patches.size());
                    for(const auto& p:snapshot->settlements->patches){settlementOwner.emplace(key(p.x,p.z),&p);order.push_back(&p);}
                    const auto bandKey=[](const Patch* p){return std::pair{Chunk_Residency::far_settlement_floor(p->x,256),
                        Chunk_Residency::far_settlement_floor(p->z,256)};};
                    std::stable_sort(order.begin(),order.end(),[&](const auto* a,const auto* b){return bandKey(a)<bandKey(b);});
                    for(const Patch* ptr:order){
                        const auto& p=*ptr;
                        if(stop.stop_requested())return {};
                        const int xBand=(Chunk_Residency::far_voxel_column(p.x)-snapshot->centerX+256)/8,
                                  zBand=(Chunk_Residency::far_voxel_column(p.z)-snapshot->centerZ+256)/8;
                        if(xBand!=bx||zBand!=bz){finishBand();bx=xBand;bz=zBand;}
                        const float x=p.x,z=p.z,X=p.X,Z=p.Z,lo=p.low,hi=p.high;
                        const auto& roof=get_block_props(static_cast<Block_Types>(p.roof));
                        const auto& wall=get_block_props(static_cast<Block_Types>(p.wall));
                        const auto roofTop=centerUV(roof.uv_top),roofSide=centerUV(roof.uv_side),wallSide=centerUV(wall.uv_side);
                        detailFace(x,X,z,Z,lo,hi,2,1.f,roofTop);
                        // The observed uppermost material owns one block of
                        // the visible roof. Keep true world coordinates and
                        // use a foundation only when the coarse terrain is low.
                        const auto sides=[&](float L,float U,glm::vec4 uv){
                            if(L>=U)return;
                            for(int dir=0;dir<4;++dir){
                                const bool alongZ=dir<2;
                                const float A=alongZ?z:x,B=alongZ?Z:X;
                                const auto emit=[&](float a,float b,float l,float u){
                                    if(a>=b||l>=u)return;
                                    if(dir==0||dir==1)detailFace(x,X,a,b,l,u,dir==0?1u:0u,1.f,uv);
                                    if(dir==2||dir==3)detailFace(a,b,z,Z,l,u,dir==2?5u:4u,1.f,uv);
                                };
                                const int nx=dir==0?p.x-1:dir==1?p.X:p.x;
                                const int nz=dir==2?p.z-1:dir==3?p.Z:p.z;
                                auto it=settlementOwner.find(key(nx,nz));
                                if(it==settlementOwner.end()||it->second==&p){emit(A,B,L,U);continue;}
                                const auto& q=*it->second;
                                const bool touches=dir==0?q.X==p.x:dir==1?q.x==p.X:dir==2?q.Z==p.z:q.z==p.Z;
                                const float a=std::max(A,float(alongZ?q.z:q.x)),b=std::min(B,float(alongZ?q.Z:q.X));
                                if(!touches||a>=b){emit(A,B,L,U);continue;}
                                emit(A,a,L,U);emit(b,B,L,U);
                                emit(a,b,L,std::min(U,float(q.low)));emit(a,b,std::max(L,float(q.high)),U);
                            }
                        };
                        Chunk_Residency::Far_Voxel_Patch terrain{};
                        float bottom=lo;
                        if(lookup(p.x+(p.X-p.x)/2,p.z+(p.Z-p.z)/2,terrain)&&!terrain.water)
                            bottom=std::min(lo,std::max(lo-8.f,terrain.top));
                        sides(bottom,std::max(lo,hi-1.f),wallSide);
                        sides(std::max(lo,hi-1.f),hi,roofSide);
                    }
                    finishBand();
                    if(Mesh_Trace::on())Mesh_Trace::event("org_far_settlement_mesh",snapshot->settlements->sites,
                        snapshot->settlements->buildings,snapshot->settlements->patches.size(),data->indexCount()-firstSettlement);
                }
                if(Mesh_Trace::on()&&iceSpires)Mesh_Trace::event("org_far_ice_spire_shell",iceSpires,iceFaces,snapshot->detailCenterX,snapshot->detailCenterZ);
                if(Mesh_Trace::on()&&fungalTrees)Mesh_Trace::event("org_far_mushroom_shell",fungalTrees,fungalFaces,snapshot->detailCenterX,snapshot->detailCenterZ);
                if(Mesh_Trace::on()&&snapshot->refined)Mesh_Trace::event("org_far_crown_shell",shellTrees,shellFaces,snapshot->detailCenterX,snapshot->detailCenterZ);
                if(Mesh_Trace::on()){
                    Mesh_Trace::event("org_far_canonical_quads",canonicalQuads,data->vertices.size(),snapshot->centerX,snapshot->centerZ,detailQuads);
                    Mesh_Trace::event("org_far_shelter",shelterCount,shelterTested,patches);
                    Mesh_Trace::event("org_far_wall_runs",rawWallRuns,mergedWallRuns,snapshot->centerX,snapshot->centerZ);
                    if(wallProof)Mesh_Trace::event("org_far_wall_proof",rawWallUnits,mergedWallUnits,int64_t(rawWallHash),int64_t(mergedWallHash),snapshot->centerX,snapshot->centerZ);
                    Mesh_Trace::event("org_far_voxel_mesh",patches,data->indexCount(),
                        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count(),topQuads);
                }
#if defined(__linux__)
                if(cpuStart>=0){const auto end=threadMicros();if(end>=cpuStart)
                    Mesh_Trace::event("org_far_voxel_cpu",patches,data->indexCount(),end-cpuStart,topQuads);}
#endif
            }else for(const auto& t:snapshot->cells){
                if(stop.stop_requested())return {};
                const float x=float(t.x)*32.f,z=float(t.z)*32.f,X=x+float(t.w)*32.f,Z=z+float(t.d)*32.f;
                const float drop=t.water?.125f:0.f;
                const float a=float(t.top[0])-drop,b=float(t.top[1])-drop,c=float(t.top[2])-drop,d=float(t.top[3])-drop;
                const auto& props=get_block_props(static_cast<Block_Types>(t.material));
                quad({x,c,Z},{X,d,Z},{X,b,z},{x,a,z},{0,1,0},props.uv_top);
                // Closed skirts bridge a fine edge to a coarse interpolated
                // edge. The inner cut is performed in the fragment shader.
                if(seam(t,0))quad({x,low,z},{x,low,Z},{x,c,Z},{x,a,z},{-1,0,0},props.uv_side);
                if(seam(t,1))quad({X,low,Z},{X,low,z},{X,b,z},{X,d,Z},{1,0,0},props.uv_side);
                if(seam(t,2))quad({X,low,z},{x,low,z},{x,a,z},{X,b,z},{0,0,-1},props.uv_side);
                if(seam(t,3))quad({x,low,Z},{X,low,Z},{X,d,Z},{x,c,Z},{0,0,1},props.uv_side);
            }
            if(Mesh_Trace::on())Mesh_Trace::event("org_far_owner_map",owner.size(),owner.bytes(),owner.compact(),snapshot->centerX,snapshot->centerZ);
            data->cellOwner=std::move(ownerMap);
    if(stop.stop_requested())return {};
    // Four corners are reconstructed by the shader from each instance.
    // Six logical indices per face preserve existing spatial draw ranges.
    if(data->indexCount()>UINT32_MAX||
       !FarQuadIndexPlan::valid(0,uint32_t(data->indexCount()),uint32_t(data->indexCount())))
        throw std::length_error("far mesh index range");
    data->sourceCount=uint32_t(data->indexCount());
    if(stop.stop_requested())return {};
    if(Mesh_Trace::on())Mesh_Trace::event("org_far_mesh_packed",data->sourceCount,data->vertices.size()*4,data->indexCount(),snapshot->centerX,snapshot->centerZ);
    // Opt-in byte-exact geometry receipt; deliberately outside mesh timing.
    if(Mesh_Trace::on()&&std::getenv("OPTICRAFT_ORGASM_FAR_MESH_HASH")){
        uint64_t hash=1469598103934665603ull;
        for(size_t k=0;k<data->vertices.size();++k){
            const auto v=data->vertices[k];
            for(auto b:std::as_bytes(std::span<const FarItemQuad>(&v,1)))
                hash=(hash^std::to_integer<uint8_t>(b))*1099511628211ull;
        }
        Mesh_Trace::event("org_far_mesh_hash",snapshot->centerX,snapshot->centerZ,snapshot->refined,
            data->vertices.size(),int64_t(hash),data->bands.size());
    }
    return data;
}
void VulkanLiveWorldRenderer::cancelFarMeshWork()noexcept{
    if(farMeshWorker_.joinable()){farMeshWorker_.request_stop();farMeshWorker_.join();}
    farMeshPending_.reset();farMeshRequested_.reset();farMeshFailed_.reset();farIntermediateDeadline_={};farMeshDone_.store(false,std::memory_order_relaxed);
}
void VulkanLiveWorldRenderer::stashFarMeshRecall(const std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame>& next){
    static const bool enabled=[]{
        for(const char* key:{"OPTICRAFT_ORGASM_FAR_MESH_RECALL","OPTICRAFT_ORGASM_FAR_RELEASE_CPU_MESH"})
            if(const char* v=std::getenv(key);v&&v[0]=='0')return false;
        return true;
    }();
    farRecall_={};
    if(!enabled||!preparedFarHorizon_||!next||
       !far_mesh_recall_family(*preparedFarHorizon_,*next)||
       preparedFarHorizon_->detailViewOctant==next->detailViewOctant||
       !farHorizonPipeline_.hasPackedRevision(farHorizonRevision_,farHorizonSourceCount_,farHorizonVertices_.compact()))return;
    farRecall_.source=preparedFarHorizon_;farRecall_.owner=std::move(farCellOwner_);
    farRecall_.bands=std::move(farVoxelBands_);farRecall_.revision=farHorizonRevision_;
    farRecall_.count=farHorizonSourceCount_;farRecall_.compact=farHorizonVertices_.compact();
}
bool VulkanLiveWorldRenderer::restoreFarMeshRecall(const std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame>& target,
        const DeviceMemoryUsage* budget){
    if(!farRecall_.source||!target||!far_mesh_recall_equal(*farRecall_.source,*target)||
       !farHorizonPipeline_.activatePackedRevision(farRecall_.revision,farRecall_.count,farRecall_.compact,budget))return false;
    auto old=std::move(farRecall_);
    stashFarMeshRecall(target);
    preparedFarHorizon_=target;farHorizonVertices_.release();farHorizonVertices_.enableCompact(old.compact);
    farCellOwner_=std::move(old.owner);farVoxelBands_=std::move(old.bands);
    farHorizonSourceCount_=old.count;farHorizonRevision_=old.revision;
    if(Mesh_Trace::on())Mesh_Trace::event("org_far_mesh_recall",target->centerX,target->centerZ,target->detailViewOctant,
        farHorizonRevision_,farHorizonSourceCount_,old.compact);
    return true;
}
void VulkanLiveWorldRenderer::installFarMesh(std::unique_ptr<FarMeshData> data){
    if(!data)return;
    stashFarMeshRecall(data->source);
    preparedFarHorizon_=std::move(data->source);
    farHorizonVertices_=std::move(data->vertices);
    if(Mesh_Trace::on())Mesh_Trace::event("org_far_compact_y",farHorizonVertices_.compact(),farHorizonVertices_.size(),farHorizonVertices_.capacityBytes(),farHorizonVertices_.paged(),farHorizonVertices_.pageCount());
    farVoxelBands_=std::move(data->bands);farCellOwner_=std::move(data->cellOwner);
    farHorizonSourceCount_=data->sourceCount;farHorizonRevision_=++farHorizonSerial_;
    if(Mesh_Trace::on())Mesh_Trace::event("org_far_horizon_mesh",preparedFarHorizon_->coveredColumns,
        preparedFarHorizon_->cells.size(),farHorizonSourceCount_);
}
void VulkanLiveWorldRenderer::retireLoadingFarMesh()noexcept{
    if(loadingFarMesh_)loadingFarMesh_->active.store(false,std::memory_order_release);
    loadingFarMesh_.reset();
}
Chunk_Residency::Far_Loading_Mesh_Sink VulkanLiveWorldRenderer::loadingFarMeshSink(){
    retireLoadingFarMesh();
    const char* enabled=std::getenv("OPTICRAFT_ORGASM_FAR_PRODUCER_MESH");
    const char* prewarm=std::getenv("OPTICRAFT_ORGASM_FAR_LOADING_PREWARM");
    const char* async=std::getenv("OPTICRAFT_ORGASM_FAR_ASYNC_MESH");
    if(!farHorizonEnabled_||(enabled&&enabled[0]=='0')||(prewarm&&prewarm[0]=='0')||(async&&async[0]=='0'))return {};
    try{
        auto receipt=std::make_shared<LoadingFarMeshReceipt>();loadingFarMesh_=receipt;
        const bool compact=farHorizonPipeline_.compactSupported();
        return [receipt,compact](auto frame,std::stop_token stop){
        if(!frame||stop.stop_requested()||!receipt->active.load(std::memory_order_acquire))return;
        const auto time=std::chrono::steady_clock::now();
        auto data=buildFarMesh(frame,stop,compact);
        if(!data||stop.stop_requested()||!receipt->active.load(std::memory_order_acquire))return;
        {std::lock_guard lock(receipt->mutex);if(!receipt->active.load(std::memory_order_relaxed))return;receipt->ready=std::move(data);}
        if(Mesh_Trace::on())Mesh_Trace::event("org_far_producer_mesh_ready",frame->centerX,frame->centerZ,
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-time).count());
        };
    }catch(...){retireLoadingFarMesh();return {};}
}
bool VulkanLiveWorldRenderer::adoptLoadingFarMesh(const std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame>& frame){
    if(!loadingFarMesh_||!frame||preparedFarHorizon_==frame)return false;
    auto receipt=loadingFarMesh_;
    std::unique_ptr<FarMeshData> data;
    {std::lock_guard lock(receipt->mutex);if(!receipt->ready)return false;data=std::move(receipt->ready);}
    retireLoadingFarMesh();
    if(data->source!=frame||(data->vertices.compact()&&!farHorizonPipeline_.compactSupported()))return false;
    cancelFarMeshWork();
    installFarMesh(std::move(data));
    if(Mesh_Trace::on())Mesh_Trace::event("org_far_producer_mesh_adopt",frame->centerX,frame->centerZ,farHorizonSourceCount_);
    return true;
}
void VulkanLiveWorldRenderer::setFarHorizon(std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> frame,int nearRadius,const Chunk_Residency::Far_Horizon_Window& window){
    // The first playing snapshots may still have no distant source. Retain
    // the private prewarm geometry without using it until the exact source
    // identity is present in the published world frame.
    if(frame&&farPrewarmTarget_){
        const auto base=frame->coarseSource?frame->coarseSource:frame;
        if(base==farPrewarmTarget_){
            if(Mesh_Trace::on())Mesh_Trace::event("org_far_loading_handoff",base->centerX,base->centerZ,
                preparedFarHorizon_==base,farMeshRequested_==base);
        }else{
            cancelFarMeshWork();farRecall_={};
            preparedFarHorizon_.reset();farHorizonVertices_.clear();farVoxelBands_.clear();
            farCellOwner_.reset();farHorizonSourceCount_=0;farHorizonRevision_=++farHorizonSerial_;
        }
        farPrewarmTarget_.reset();
    }
    if(frame&&loadingFarMesh_)adoptLoadingFarMesh(frame->coarseSource?frame->coarseSource:frame);
    farHorizon_=std::move(frame);farNearRadius_=nearRadius;farWindow_=window;
}
void VulkanLiveWorldRenderer::prewarmFarHorizon(std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame> frame){
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_LOADING_PREWARM");
        const char* async=std::getenv("OPTICRAFT_ORGASM_FAR_ASYNC_MESH");return (!v||v[0]!='0')&&(!async||async[0]!='0');}();
    if(!enabled||!farHorizonEnabled_)return;
    if(!frame){if(farPrewarmTarget_){farPrewarmTarget_.reset();cancelFarMeshWork();}return;}
    if(frame->coarseSource)frame=frame->coarseSource;
    if(frame!=farPrewarmTarget_){farPrewarmTarget_=std::move(frame);farPrewarmStart_=std::chrono::steady_clock::now();
        if(Mesh_Trace::on())Mesh_Trace::event("org_far_loading_prewarm",farPrewarmTarget_->centerX,farPrewarmTarget_->centerZ);}
    try{adoptLoadingFarMesh(farPrewarmTarget_);updateFarMesh(false);}catch(...){farPrewarmTarget_.reset();cancelFarMeshWork();retireLoadingFarMesh();}
}
bool VulkanLiveWorldRenderer::farPrewarmReady()const noexcept{
    return !farHorizonEnabled_||!farPrewarmTarget_||preparedFarHorizon_==farPrewarmTarget_||
        farMeshFailed_==farPrewarmTarget_||std::chrono::steady_clock::now()-farPrewarmStart_>=std::chrono::milliseconds(1200);
}
void VulkanLiveWorldRenderer::updateFarMesh(bool drawWorld,const DeviceMemoryUsage* budget){
    if(farRecall_.source&&!farHorizonPipeline_.hasPackedRevision(farRecall_.revision,farRecall_.count,farRecall_.compact))
        farRecall_={};
    const bool prewarm=bool(farPrewarmTarget_)&&(!drawWorld||!farHorizon_)&&
        (!drawWorld||std::chrono::steady_clock::now()-farPrewarmStart_<std::chrono::seconds(3));
    auto target=farHorizonEnabled_?(drawWorld&&farHorizon_?farHorizon_:(prewarm?farPrewarmTarget_:nullptr)):
        std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame>{};
    // A fine source may finish during the loading screen before the first
    // draw. Publish the smaller complete overview first rather than delaying
    // first presentation on the larger optional mesh.
    if(target&&!preparedFarHorizon_&&target->coarseSource)target=target->coarseSource;
    if(!target){
        farRecall_={};farPrewarmTarget_.reset();
        if(!farMaskWords_.empty())std::vector<uint32_t>{}.swap(farMaskWords_);
        if(farMeshWorker_.joinable())cancelFarMeshWork();
        if(preparedFarHorizon_){
            preparedFarHorizon_.reset();farHorizonVertices_.clear();farVoxelBands_.clear();
            farCellOwner_.reset();farHorizonSourceCount_=0;farHorizonRevision_=++farHorizonSerial_;
        }
        return;
    }
    if(farMeshWorker_.joinable()&&farMeshDone_.load(std::memory_order_acquire)){
        farMeshWorker_.join();
        std::unique_ptr<FarMeshData> ready;
        {std::lock_guard lock(farMeshMutex_);ready=std::move(farMeshPending_);}
        const bool intermediate=ready&&drawWorld&&!prewarm&&far_intermediate_mesh_enabled()&&
            far_intermediate_mesh_eligible(ready->source,target,preparedFarHorizon_);
        if(ready&&(ready->source==target||intermediate)){
            const auto start=std::chrono::steady_clock::now();
            if(intermediate&&Mesh_Trace::on())Mesh_Trace::event("org_far_mesh_intermediate_publish",
                ready->source->centerX,ready->source->centerZ,ready->source->requestedSamples,target->requestedSamples,
                ready->source->carriedSamples);
            installFarMesh(std::move(ready));
            if(Mesh_Trace::on())Mesh_Trace::event("org_far_mesh_async_publish",target->centerX,target->centerZ,
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count());
        }else if(!ready&&farMeshRequested_==target)farMeshFailed_=target;
        farMeshRequested_.reset();farIntermediateDeadline_={};
    }
    if(target==preparedFarHorizon_||target==farMeshFailed_)return;
    if(farMeshWorker_.joinable()){
        if(farMeshRequested_!=target){
            const bool eligible=drawWorld&&!prewarm&&far_intermediate_mesh_enabled()&&
                far_intermediate_mesh_eligible(farMeshRequested_,target,preparedFarHorizon_);
            const bool keep=eligible&&far_intermediate_mesh_grace(farIntermediateDeadline_,std::chrono::steady_clock::now());
            if(!keep){
                if(eligible&&!farMeshWorker_.get_stop_token().stop_requested()&&Mesh_Trace::on())
                    Mesh_Trace::event("org_far_mesh_intermediate_timeout",target->centerX,target->centerZ);
                farMeshWorker_.request_stop();
            }
        }
        return;
    }
    if(drawWorld&&!prewarm&&restoreFarMeshRecall(target,budget))return;
    static const bool async=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_ASYNC_MESH");return !v||v[0]!='0';
    }();
    // First picture is required before entering the world. On movement, keep
    // the previous coherent mesh until the replacement is fully constructed.
    const bool compactSupported=farHorizonPipeline_.compactSupported();
    if((!preparedFarHorizon_&&!prewarm)||!async){
        const auto start=std::chrono::steady_clock::now();
        installFarMesh(buildFarMesh(target,{},compactSupported,preparedFarHorizon_,farCellOwner_));
        if(Mesh_Trace::on())Mesh_Trace::event("org_far_mesh_owner_build",target->centerX,target->centerZ,
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count());
        return;
    }
    farMeshRequested_=target;farIntermediateDeadline_={};farMeshDone_.store(false,std::memory_order_relaxed);
    farMeshWorker_=std::jthread([this,target,compactSupported,previous=preparedFarHorizon_,owner=farCellOwner_](std::stop_token stop){
        const auto start=std::chrono::steady_clock::now();
        std::unique_ptr<FarMeshData> ready;
        try{ready=buildFarMesh(target,stop,compactSupported,previous,owner);}catch(...){}
        if(Mesh_Trace::on())Mesh_Trace::event("org_far_mesh_worker_build",target->centerX,target->centerZ,
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count(),bool(ready));
        {std::lock_guard lock(farMeshMutex_);farMeshPending_=std::move(ready);}
        farMeshDone_.store(true,std::memory_order_release);
    });
    if(Mesh_Trace::on())Mesh_Trace::event("org_far_mesh_async_schedule",target->centerX,target->centerZ,
        preparedFarHorizon_?preparedFarHorizon_->centerX:target->centerX,
        preparedFarHorizon_?preparedFarHorizon_->centerZ:target->centerZ);
}
void VulkanLiveWorldRenderer::prepareFarSaved(const VulkanFrameRuntime::Frame& frame,bool drawWorld,const DeviceMemoryUsage& budget){
    if(!farSavedEnabled_)return;
    if(farSaved_!=preparedFarSaved_){
        farSavedVertices_.clear();farSavedBands_.clear();farSavedSourceCount_=0;
        preparedFarSaved_=farSaved_;++farSavedRevision_;
        if(farSaved_){
            farSavedVertices_.reserve(farSaved_->boxes*6+farSaved_->faces);
            const auto centerUV=[](glm::vec4 u){const glm::vec2 m=(glm::vec2(u.x,u.y)+glm::vec2(u.z,u.w))*.5f;return glm::vec4(m,m);};
            const auto quad=[&](glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d,glm::vec3 n,glm::vec4 uv){
                const auto point=[](glm::vec3 v){return std::array<float,3>{v.x,v.y,v.z};};
                const auto face=FarItemVertex::pack(n.x,n.y,n.z,240.f);
                farSavedVertices_.push_back(FarItemQuad::pack({point(a),point(b),point(c),point(d)},uv.x,uv.y,uv.z,uv.w,face));
            };
            for(const auto& section:farSaved_->sections){
                const size_t first=farSavedVertices_.size();
                for(const auto& p:section.boxes){
                    const float x=section.x*32+p.x,X=section.x*32+p.X,y=section.y*32+p.y,Y=section.y*32+p.Y,z=section.z*32+p.z,Z=section.z*32+p.Z;
                    const auto& props=get_block_props(static_cast<Block_Types>(p.material));
                    const auto side=centerUV(props.uv_side),top=centerUV(props.uv_top),bottom=centerUV(props.uv_bottom);
                    quad({x,y,z},{x,y,Z},{x,Y,Z},{x,Y,z},{-1,0,0},side);
                    quad({X,y,Z},{X,y,z},{X,Y,z},{X,Y,Z},{1,0,0},side);
                    quad({x,y,z},{X,y,z},{X,y,Z},{x,y,Z},{0,-1,0},bottom);
                    quad({x,Y,Z},{X,Y,Z},{X,Y,z},{x,Y,z},{0,1,0},top);
                    quad({X,y,z},{x,y,z},{x,Y,z},{X,Y,z},{0,0,-1},side);
                    quad({x,y,Z},{X,y,Z},{X,Y,Z},{x,Y,Z},{0,0,1},side);
                }
                for(const auto& p:section.faces){
                    const float x=section.x*32+p.x,X=section.x*32+p.X,y=section.y*32+p.y,Y=section.y*32+p.Y,z=section.z*32+p.z,Z=section.z*32+p.Z;
                    const auto& props=get_block_props(static_cast<Block_Types>(p.material));
                    const auto side=centerUV(props.uv_side),top=centerUV(props.uv_top),bottom=centerUV(props.uv_bottom);
                    switch(p.normal){
                    case 0:quad({x,y,z},{x,y,Z},{x,Y,Z},{x,Y,z},{-1,0,0},side);break;
                    case 1:quad({X,y,Z},{X,y,z},{X,Y,z},{X,Y,Z},{1,0,0},side);break;
                    case 2:quad({x,y,z},{X,y,z},{X,y,Z},{x,y,Z},{0,-1,0},bottom);break;
                    case 3:quad({x,Y,Z},{X,Y,Z},{X,Y,z},{x,Y,z},{0,1,0},top);break;
                    case 4:quad({X,y,z},{x,y,z},{x,Y,z},{X,Y,z},{0,0,-1},side);break;
                    case 5:quad({x,y,Z},{X,y,Z},{X,Y,Z},{x,Y,Z},{0,0,1},side);break;
                    }
                }
                farSavedBands_.push_back({{uint32_t(first*6),uint32_t((farSavedVertices_.size()-first)*6)},
                    {float(section.x*32),float(section.y*32),float(section.z*32)},
                    {float(section.x*32+32),float(section.y*32+32),float(section.z*32+32)}});
            }
            farSavedSourceCount_=uint32_t(farSavedVertices_.size()*6);
            if(Mesh_Trace::on())Mesh_Trace::event("org_far_saved_mesh",farSaved_->sections.size(),farSaved_->boxes,farSavedSourceCount_);
        }
    }
    if(!drawWorld)return;
    const bool shared=farSavedPipeline_.preparePackedImmutable(frame,farSavedVertices_,farSavedSourceCount_,farSavedRevision_,&budget);
    if(shared&&!farSavedVertices_.empty())std::vector<FarItemQuad>{}.swap(farSavedVertices_);
    const std::array<uint32_t,4> outsideOnly{0x4f434648u,0,0,0};
    farSavedPipeline_.prepareVisualMask(frame,outsideOnly);
}
bool VulkanLiveWorldRenderer::farSavedEligible(int x,int y,int z){
    if(!preparedFarSaved_||!preparedFarSaved_->has_record(farSavedFrameMask_,x,y,z))return false;
    if(!farWindow_.bounds(x,z))return true;
    if(!Chunk_Residency::far_section_mask_enabled()||farWindow_.side>257||
       !farWindow_.allows_below(x,y,z))return false;
    const auto resident=stream_.plan().lookup({0,x,y,z});
    if(resident&&(resident->meshKinds==0||meshing_.hasPublishedDraw(resident->slot,resident->generation)))return false;
    for(const auto& key:meshing_.firstPreviewKeys())
        if(key.dimension==0&&key.x==x&&key.y==y&&key.z==z)return false;
    return true;
}
void VulkanLiveWorldRenderer::prepareFarHorizon(const VulkanFrameRuntime::Frame& frame,bool drawWorld,const DeviceMemoryUsage& budget){
    if(!farHorizonEnabled_)return;
    const auto snapshot=drawWorld&&farHorizon_?preparedFarHorizon_:std::shared_ptr<const Chunk_Residency::Far_Horizon_Frame>{};
    const auto start=std::chrono::steady_clock::now();
    const bool sharedGeometry=farHorizonVertices_.compact()?
        farHorizonPipeline_.prepareCompactImmutable(frame,farHorizonVertices_,farHorizonSourceCount_,farHorizonRevision_,&budget):
        farHorizonPipeline_.preparePackedImmutable(frame,farHorizonVertices_.wide(),farHorizonSourceCount_,farHorizonRevision_,&budget);
    static const bool releaseGeometry=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_RELEASE_CPU_MESH");return !v||v[0]!='0';
    }();
    if(sharedGeometry&&releaseGeometry&&!farHorizonVertices_.empty()){
        // The immutable pool retains the current version independently of
        // frame-slot references. The next slot binds it without CPU data.
        const auto bytes=farHorizonVertices_.capacityBytes();
        farHorizonVertices_.release();
        if(Mesh_Trace::on())Mesh_Trace::event("org_far_cpu_mesh_release",farHorizonRevision_,bytes,farHorizonSourceCount_);
    }
    if(Mesh_Trace::on()&&snapshot)Mesh_Trace::event("org_far_mesh_upload_us",farHorizonRevision_,
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count());
    if(snapshot&&farWindow_.side>0){
        auto mask=farWindow_;
        size_t approved=0,covered=0,exact=0;
        // Bound per-frame storage even if a massive exact radius is forced.
        const bool sectionMode=Chunk_Residency::far_section_mask_enabled()&&mask.side<=257;
        static const bool directMask=[]{
            const char* v=std::getenv("OPTICRAFT_ORGASM_DIRECT_FAR_MASK");return !v||v[0]!='0';
        }();
        std::vector<uint32_t> temporaryWords;
        auto& words=directMask?farMaskWords_:temporaryWords;
        Chunk_Residency::Far_Section_Mask sectionMask(mask,sectionMode,directMask?&words:nullptr);
        const size_t belowColumns=sectionMask.enable_below(mask);
        size_t exactSections=0,exactColumns=0;
        const auto markExact=[&](int x,int y,int z){
            if(!mask.contains(x,z))return;
            if(sectionMode){
                const auto i=mask.index(x,z);
                if(!sectionMask.any_ready(i))++exactColumns;
                if(sectionMask.set(x,y,z))++exactSections;
            }else{mask.erase(x,z);++exact;}
        };
        for(uint32_t w:mask.bits)approved+=std::popcount(w);
        // Local geometry has priority over the broad backdrop. Coarse masks
        // retain their own per-column holes, which can use the backdrop.
        if(proxyEnabled_&&preparedSurfacePreview_)for(const auto& tile:preparedSurfacePreview_->tiles)
            for(int dz=0;dz<tile.span;++dz)for(int dx=0;dx<tile.span;++dx){
                const int x=tile.x+dx,z=tile.z+dz;
                if(tile.contains(x,z)&&mask.contains(x,z)&&!preferFarTerrain(x,z)){mask.erase(x,z);++covered;}
            }
        // Exact current OR previous still-drawn revisions take priority,
        // independent of the coarse estimated height. Read a dense resident
        // snapshot once, not thousands of per-column planner locks.
        for(const auto& resident:stream_.plan().residentSnapshot()){
            if(resident.key.dimension!=0||!mask.contains(resident.key.x,resident.key.z))continue;
            if(meshing_.hasPublishedDraw(resident.slot,resident.generation)){
                markExact(resident.key.x,resident.key.y,resident.key.z);
            }else if(sectionMode&&snapshot->sky&&!snapshot->sky->footprints.empty()&&
                     resident.meshKinds==0&&resident.key.y>=200/::Config::chunk_height){
                // A known empty upper section supersedes a sampled island
                // edge too; never remove the lower terrain column with it.
                markExact(resident.key.x,resident.key.y,resident.key.z);
            }else if(sectionMode&&snapshot->settlements&&resident.meshKinds==0&&
                     snapshot->settlements->covers(resident.key.x,resident.key.z)){
                // Empty authoritative sections also retire the distant
                // village image, including a building removed by the player.
                markExact(resident.key.x,resident.key.y,resident.key.z);
            }
        }
        // Same-submission first appearances are also real geometry.
        for(const auto& key:meshing_.firstPreviewKeys()){
            if(key.dimension==0)markExact(key.x,key.y,key.z);
        }
        // Only the protected ring treats a known empty expected surface as
        // an exclusion; distant terrain is a visual approximation until an
        // actual drawable publication replaces it.
        const int side=Chunk_Residency::far_horizon_side,ox=snapshot->centerX-side/2,oz=snapshot->centerZ-side/2;
        const int cx=mask.x+mask.side/2,cz=mask.z+mask.side/2;
        for(int dz=-Chunk_Residency::far_horizon_protected_radius;dz<=Chunk_Residency::far_horizon_protected_radius;++dz)
          for(int dx=-Chunk_Residency::far_horizon_protected_radius;dx<=Chunk_Residency::far_horizon_protected_radius;++dx){
            const int x=cx+dx,z=cz+dz;if(!mask.contains(x,z))continue;
            const int ix=x-ox,iz=z-oz;if(ix<0||iz<0||ix>=side||iz>=side)continue;
            const auto k=(*farCellOwner_)[size_t(iz)*side+ix];if(k<0)continue;
            const auto& c=snapshot->cells[size_t(k)];
            const float u=(float(x-c.x)+.5f)/c.w,v=(float(z-c.z)+.5f)/c.d;
            const float top=(1-v)*((1-u)*c.top[0]+u*c.top[1])+v*((1-u)*c.top[2]+u*c.top[3]);
            const int blockY=int(std::floor(top))-1,level=blockY>=0?blockY/32:(blockY+1)/32-1;
            const auto resident=stream_.plan().lookup({0,x,level,z});
            if(resident&&resident->meshKinds==0)markExact(x,level,z);
        }
        sectionMask.exclude_above_below(mask);
        if(sectionMode){
            if(directMask)sectionMask.finalize_encoded(mask);
            else words=sectionMask.encode(mask);
        }else{
            words.clear();words.reserve(4+mask.bits.size());
            words.insert(words.end(),{0x4f434648u,uint32_t(mask.x),uint32_t(mask.z),uint32_t(mask.side)});
            words.insert(words.end(),mask.bits.begin(),mask.bits.end());
        }
        if(farSavedEnabled_&&preparedFarSaved_&&farSavedFrameMask_!=0){
            std::vector<Chunk_Residency::Far_Saved_Empty> empty;
            std::vector<const Chunk_Residency::Far_Saved_Cut*> cuts;
            for(const auto& e:preparedFarSaved_->empty)if(farSavedEligible(e.x,e.y,e.z))empty.push_back(e);
            for(const auto& c:preparedFarSaved_->cuts)if(farSavedEligible(c.x,c.y,c.z))cuts.push_back(&c);
            if(Chunk_Residency::append_far_cut_mask(words,empty,cuts,sectionMode)){
                if(Mesh_Trace::on())Mesh_Trace::event("org_far_saved_cut_mask",cuts.size(),preparedFarSaved_->faces,empty.size());
            }else if(Chunk_Residency::append_far_empty_mask(words,empty,sectionMode)&&Mesh_Trace::on())
                Mesh_Trace::event("org_far_saved_empty_mask",empty.size());
        }
        if(Mesh_Trace::on()&&std::getenv("OPTICRAFT_ORGASM_FAR_MASK_HASH")){
            uint64_t hash=1469598103934665603ull;
            for(auto word:words)hash=(hash^word)*1099511628211ull;
            Mesh_Trace::event("org_far_mask_hash",mask.x,mask.z,mask.side,words.size(),int64_t(hash),exactSections);
        }
        farHorizonPipeline_.prepareVisualMask(frame,words);
        if(Mesh_Trace::on()){
            Mesh_Trace::event("org_far_horizon_mask",approved,covered,exact,approved-covered-exact,mask.side);
            if(sectionMode)Mesh_Trace::event("org_far_section_mask",exactSections,exactColumns,words.size()*4,mask.side);
            if(belowColumns)Mesh_Trace::event("org_far_below_mask",belowColumns,mask.belowExclusive,mask.side);
        }
    }else if(snapshot){
        const std::array<uint32_t,4> noMask{};
        farHorizonPipeline_.prepareVisualMask(frame,noMask);
    }
}
void VulkanLiveWorldRenderer::recordFrame(VulkanFrameRuntime& runtime,
     const VulkanFrameRuntime::Frame& frame,const WorldViewParams& view,const GpuFrustum& frustum,
     bool drawWorld,float vignetteStrength,int fxaa,float grain,const SkyScreenBodies& skyBodies,const std::array<float,4>& clearColor,const UiBatch& ui,std::span<const ItemVertex> items,std::span<const EntityDraw> entities,std::span<const ScenePointLight> lights,uint32_t floraDistance,float chunkFade,std::span<const ItemVertex> rain,const Wet_Surface::Frame& wet,std::span<const glm::ivec4> chestClip,std::span<const Wall_Map_Visual::Tile_Ptr> wallMaps){
    if(!device_||&runtime!=runtime_||!frame.cmd)
        throw std::invalid_argument("VulkanLiveWorldRenderer invalid frame");
    if(runtime.swapchainGeneration()!=pipelineSwapchainGeneration_){
        for(auto& cache:miscCache_)cache.invalidate();
        createGraphics(frame.renderPass);
        createHiZ();
        uiPipeline_.recreate(frame.renderPass,shader("ui.vert"),shader("ui.frag"));
        vignettePipeline_.recreate(frame.renderPass,shader("vignette.vert"),shader("vignette.frag"));
        skyPipeline_.recreate(frame.renderPass,shader("vignette.vert"),shader("sky.frag"));
        if(postPipeline_.ready()){
            try{postPipeline_.recreate(frame.renderPass,shader("vignette.vert"),shader("post.frag"));}
            catch(const VulkanBufferError& e){if(e.result==VK_ERROR_DEVICE_LOST)throw;postUnavailable_=true;}
        }
        itemPipeline_.recreate(frame.renderPass,shader("item.vert"),shader("item.frag"));
        if(proxyEnabled_)try{proxyPipeline_.recreate(frame.renderPass,shader("item.vert"),shader("item.frag"));}
        catch(const std::exception& e){proxyEnabled_=false;std::cerr<<"[Vulkan] surface preview disabled: "<<e.what()<<'\n';}
        if(farSavedEnabled_)try{farSavedPipeline_.recreate(frame.renderPass,shader("item_far.vert"),shader("item.frag"));}catch(...){farSavedEnabled_=false;}
        if(farHorizonEnabled_)try{
            const bool hadCompact=farHorizonPipeline_.compactSupported();
            farHorizonPipeline_.recreate(frame.renderPass,shader("item_far.vert"),shader("item.frag"));
            if(hadCompact&&!farHorizonPipeline_.compactSupported()){
                // A previously published compact GPU-only version cannot
                // bind to the wide pipeline. Invalidate it and any pending
                // compact work; the same immutable source rebuilds wide.
                cancelFarMeshWork();retireLoadingFarMesh();farRecall_={};
                preparedFarHorizon_.reset();farHorizonVertices_.release();farHorizonVertices_.enableCompact(false);
                farVoxelBands_.clear();farCellOwner_.reset();farHorizonSourceCount_=0;farHorizonRevision_=++farHorizonSerial_;
                if(Mesh_Trace::on())Mesh_Trace::event("org_far_compact_pipeline_downgrade",farHorizonRevision_);
            }
        }catch(const VulkanBufferError& e){
            if(e.result==VK_ERROR_DEVICE_LOST)throw;
            farHorizonEnabled_=false;std::cerr<<"[Vulkan] far horizon disabled: "<<e.what()<<'\n';
        }catch(const std::exception& e){farHorizonEnabled_=false;std::cerr<<"[Vulkan] far horizon disabled: "<<e.what()<<'\n';}
        rainPipeline_.recreate(frame.renderPass,shader("item.vert"),shader("item.frag"));
        entityPipeline_.recreate(frame.renderPass,shader("entity.vert"),shader("entity.frag"));
    }
    // VulkanFrameRuntime has already waited this frame slot's fence.
    // Read ONLY the completed frame-slot queries. Never WAIT on a timestamp.
    const uint32_t query=frame.frameSlot*kQueriesPerFrame;
    auto& flags=timestampFlags_[frame.frameSlot];
    if(meshQueries_){
        const uint64_t mask=timestampBits_>=64?UINT64_MAX:((uint64_t(1)<<timestampBits_)-1u);
        auto elapsed=[&](uint32_t offset,double& ms){
            uint64_t ticks[2]{};
            const auto result=runtime.observeResult(vkGetQueryPoolResults(device_,meshQueries_,query+offset,2,sizeof(ticks),ticks,
                                    sizeof(uint64_t),VK_QUERY_RESULT_64_BIT));
            // Missing profiling data is optional; a lost device is not.
            runtime.requireDeviceAvailable();
            if(result!=VK_SUCCESS)return false;
            ms=double((ticks[1]-ticks[0])&mask)*timestampNs_/1e6;return true;
        };
        if(flags){
            for(uint32_t i=0;i<gpuTimes_.size();++i){
                gpuTimes_[i]=0;
                if((flags&(1u<<i)) && !elapsed(2+2*i,gpuTimes_[i]))gpuTimes_[i]=-1;
            }
        }
        if(flags && gpuTimes_[0]>0)workBudget_.observeFrame(gpuTimes_[0]);
        const auto tracedMeshFrame=timestampFrames_[frame.frameSlot];
        const auto sampleWork=timestampWork_[frame.frameSlot];
        const auto published=timestampPublished_[frame.frameSlot];
        if(sampleWork || tracedMeshFrame){
            double ms=0;
            const bool available=elapsed(0,ms);
            if(available && sampleWork)workBudget_.sample(ms,sampleWork,timestampCount_[frame.frameSlot]);
            if(tracedMeshFrame && (sampleWork||published)){
                // Device command interval, not CPU queue latency or physical scanout.
                Mesh_Trace::event("vk_device_mesh_us",tracedMeshFrame,available?int64_t(ms*1000.0+.5):-1,
                                  sampleWork,timestampCount_[frame.frameSlot]?1:0,published,frame.frameSlot);
            }
        }
        timestampFrames_[frame.frameSlot]=0;timestampPublished_[frame.frameSlot]=0;
        // Apply the completed frame's pressure even when it did not mesh.
        if(flags)meshing_.setWorkBudget(workBudget_.budget());
        timestampWork_[frame.frameSlot]=0;timestampCount_[frame.frameSlot]=false;flags=1u;
        vkCmdResetQueryPool(frame.cmd,meshQueries_,query,kQueriesPerFrame);
        vkCmdWriteTimestamp(frame.cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,meshQueries_,query+2);
    }
    auto stamp=[&](uint32_t offset){if(meshQueries_)vkCmdWriteTimestamp(frame.cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,meshQueries_,query+offset);};
    auto& meshTrace=traceReadback_[frame.frameSlot];
    uint64_t tracedFrame=0;
    if(Mesh_Trace::on()){
        if(meshTrace.frame){
            std::array<uint32_t,2> counts{};
            meshTrace.buffer.read(0,counts.data(),sizeof(counts));
            Mesh_Trace::event("vk_cull",meshTrace.frame,compactDraws_?int64_t(counts[0]):0,counts[1]);
            meshTrace.frame=0;
        }
        tracedFrame=1+Mesh_Trace::vkFrame.fetch_add(1,std::memory_order_relaxed);
        Mesh_Trace::event("vk_frame",tracedFrame,drawWorld);
    }
    // BeginFrame has waited this slot fence; no GPU/CPU stall for the light list.
    const float opticalFarRange=drawWorld&&farHorizonEnabled_&&farHorizon_&&farHorizonSourceCount_&&
        far_shading_enabled()&&far_water_bed_enabled()?float(std::max(1,farNearRadius_)*32):0.f;
    sceneLights_.upload(frame.frameSlot,drawWorld?lights:std::span<const ScenePointLight>{},skyBodies.sunDirection[3],floraDistance,chunkFade,skyBodies.extra[3],wet,drawWorld?chestClip:std::span<const glm::ivec4>{},opticalFarRange);
    static const bool earlyFence=[]{const char* v=std::getenv("OPTICRAFT_VULKAN_EARLY_MESH_FENCE");return !v||v[0]!='0';}();
    const uint32_t waiting=meshing_.waitingFrameSlots();
    const uint32_t current=uint32_t(1)<<frame.frameSlot;
    const uint32_t completed=earlyFence&&(waiting&~current)?runtime.completedFrameSlots(frame,waiting):current;
    meshing_.beginFrame(frame.frameSlot,completed);
    if(initialUploadsRecorded_ && !staticStagingReleased_ && frame.frameSlot==uploadFrameSlot_){
        materials_.releaseStagingAfterCompletion();
        atlas_.releaseStagingAfterCompletion();
        skyPipeline_.releaseStagingAfterCompletion();
        staticStagingReleased_=true;
    }
    if(!initialUploadsRecorded_){
        materials_.recordUpload(frame.cmd);
        atlas_.recordUpload(frame.cmd);
        skyPipeline_.recordUpload(frame.cmd);
        atlasSet_=atlas_.createDescriptorSet(miscPipeline_.atlasSetLayout());
        initialUploadsRecorded_=true;uploadFrameSlot_=frame.frameSlot;
    }
    const bool allowUploads=meshing_.acceptsUploads();
    // Budget optional arena growth, not updates fitting existing arenas or
    // retirement. Keep the exact snapshot alive through synchronous recording.
    const auto memoryBudget=runtime.deviceMemoryUsage();
    // Idle far buffers are reproducible; return their actual heap allocations
    // before admitting exact chunk transfers. Current and in-flight versions
    // cannot be reclaimed.
    farHorizonPipeline_.reclaimPackedIdle(memoryBudget);
    farSavedPipeline_.reclaimPackedIdle(memoryBudget);
    if(drawWorld && tracedFrame)Orgasm_Trace::gpu(tracedFrame,memoryBudget);
    static const bool adaptiveStream=[]{
        const char* flag=std::getenv("OPTICRAFT_VULKAN_STREAM_PACING");
        return !flag || std::string_view(flag)!="0";
    }();
    const auto uploadStart=std::chrono::steady_clock::now();
    streamUploadLimit_=workBudget_.transferLimit(stream_.uploadCapacity());
    auto changed=stream_.record(frame.cmd,frame.frameSlot,allowUploads,&memoryBudget,
                                streamUploadLimit_,adaptiveStream);
    if(Mesh_Trace::on()){
        for(const auto& release:changed.releases)
            Mesh_Trace::point("org_vk_drop",release.key,release.key.dimension);
        for(const auto& up:changed.uploads)
            if(const auto resident=stream_.plan().slotInfo(up.slot)){
                if(up.resetDraw || up.newResident)
                    Mesh_Trace::point("org_vk_drop",resident->key,resident->key.dimension);
                Mesh_Trace::point("vk_gpu_voxels",resident->key,up.slot,up.newResident);
            }
    }
    streamRecordCpuMs_=std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now()-uploadStart).count();
    if(adaptiveStream && allowUploads && !changed.uploads.empty())
        workBudget_.observeTransferCpu(streamRecordCpuMs_,uint32_t(changed.uploads.size()));
    minimap_.record(stream_,frame.cmd,frame.frameSlot);
    // Voxel light is uploaded with the CPU snapshot. Never dispatch a second
    // light solver here; keep GPU meshing and visibility independent.
    meshing_.selectVoxelFrame(frame.frameSlot);
    opaquePipeline_.selectVoxelFrame(frame.frameSlot,stream_.voxelEpoch(),stream_.voxelBuffers(),stream_.voxelSizes());
    const bool measure=meshQueries_ && meshing_.mayDispatch(changed);
    if(measure){
        vkCmdWriteTimestamp(frame.cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,meshQueries_,query);
    }
    const auto publishedBefore=meshing_.publicationCount();
    // Proxies are immutable visual hints; only suppress premature exact
    // draws in columns that may overlap one. Unrelated first meshes need not
    // wait on coarse tiles; an overflow cannot remove a proxy.
    const bool allowFirstDraw=drawWorld&&compactDraws_&&chunkFade<=0.f;
    std::array<VulkanChunkMeshing::FirstPreviewExclusion,Chunk_Residency::max_surface_tiles> exclusions{};size_t exclusionCount=0;
    if(allowFirstDraw&&proxyEnabled_&&surfacePreview_){
        const auto& snapshot=*surfacePreview_;
        const auto ack=snapshot.acknowledgements();
        const auto count=std::min(snapshot.tiles.size(),exclusions.size());
        for(size_t n=0;n<count;++n)if(!Chunk_Residency::SurfaceFrame::acknowledged(ack,n)){
            const auto& t=snapshot.tiles[n];
            exclusions[exclusionCount++]={snapshot.dimension,t.x,t.z,std::max(uint8_t(1),t.span),t.coverage_mask()};
        }
    }
    static const bool preferFirst=[]{
        const char* v=std::getenv("OPTICRAFT_VULKAN_FIRST_APPEARANCE_PRIORITY");
        return v&&v[0]=='1';
    }();
    meshing_.setPreferFirstAppearance(preferFirst&&drawWorld&&surfacePreview_&&surfacePreview_->tiles.size()>=8);
    static const bool fastRefinement=[]{
        const char* v=std::getenv("OPTICRAFT_ORGASM_FAST_REFINEMENT");return !v||v[0]!='0';
    }();
    const bool refine=fastRefinement&&farHorizonEnabled_&&farHorizon_&&drawWorld&&meshing_.pendingCount()>=8;
    const uint32_t activeMeshBudget=refine?workBudget_.refinementBudget():workBudget_.budget();
    // Set every frame so a completed burst cannot leak its budget into an
    // unrelated dimension or ordinary background processing.
    if(fastRefinement)meshing_.setWorkBudget(activeMeshBudget);
    if(refine&&Mesh_Trace::on())Mesh_Trace::event("org_refinement_budget",activeMeshBudget,workBudget_.budget(),
        int64_t(workBudget_.refinementCost()*1000),meshing_.pendingCount());
    const uint32_t work=meshing_.record(frame.cmd,frame.frameSlot,changed,skyBodies.sunDirection[3],allowFirstDraw,
        std::span(exclusions).first(exclusionCount),&frustum);
    if(!changed.empty() || meshing_.publicationCount()!=publishedBefore)++drawRevision_;
    if(Mesh_Trace::on() && drawWorld)Mesh_Trace::event("vk_work",tracedFrame,meshing_.pendingCount(),
            meshing_.inFlightCount(),activeMeshBudget,work,meshing_.publicationCount());
    if(measure){
        vkCmdWriteTimestamp(frame.cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,meshQueries_,query+1);
        timestampWork_[frame.frameSlot]=work;
        timestampCount_[frame.frameSlot]=meshing_.lastDispatchWasCount();
        timestampFrames_[frame.frameSlot]=tracedFrame;
        timestampPublished_[frame.frameSlot]=meshing_.publicationCount()-publishedBefore;
    }
    const uint32_t live=stream_.liveSlotCount();
    auto& f=indirect_[frame.frameSlot];
    const bool useHiZ=drawWorld && live>=hizMinResidents_ && hiz_.ready();
    const bool previewMisc=drawWorld&&live&&f.previewMisc.buffer()&&chunkFade<=0.f&&compactDraws_&&
        meshing_.recordFirstMiscShadow(frame.cmd,f.previewMisc.buffer(),f.previewMisc.size());
    const VkDeviceSize slotsBytes=VkDeviceSize(stream_.plan().capacity())*sizeof(VkDrawIndirectCommand);
    const bool changedMiscSource=f.miscCuller.setDrawSource(previewMisc?f.previewMisc.buffer():meshing_.miscPublishedDraws(),slotsBytes);
    auto& cache=miscCache_[frame.frameSlot];
    if(changedMiscSource||previewMisc)cache.invalidate();
    reusedMisc_=drawWorld && live && !useHiZ && !previewMisc && cache.matches(view.vp,drawRevision_,live);
    if(useHiZ || !drawWorld || !live)cache.invalidate();
    if(previewMisc&&Mesh_Trace::on())Mesh_Trace::event("vk_mesh_first_full_mixed",tracedFrame,frame.frameSlot,live);
    auto sortAlpha=[&](){
        stamp(6);
        alphaSort_.record(frame,live,{view.vp[3],view.vp[7],view.vp[11],view.vp[15]});
        stamp(7);flags|=4u;
    };
    if(drawWorld && live){
        stamp(4);
        // Same frame-local revision/VP key covers all three draw lists.
        // Hi-Z rewrites opaque commands, so it never reuses the static lists.
        const std::array<float,4> depthDirection{view.vp[3],view.vp[7],view.vp[11],view.vp[15]};
        if(!reusedMisc_ || !opaqueCacheEnabled_)
            f.opaqueCuller.record(frame.cmd,live,frustum,useHiZ?view.eyeAmbient:depthDirection,useHiZ?1u:0u);
        if(!reusedMisc_)f.miscCuller.record(frame.cmd,live,frustum,{view.vp[3],view.vp[7],view.vp[11],view.vp[15]});
        stamp(5);flags|=2u;
        if(!useHiZ && !reusedMisc_){sortAlpha();if(!previewMisc)cache.store(view.vp,drawRevision_,live);}
    }
    uiPipeline_.prepare(frame,ui);
    try{updateFarMesh(drawWorld,&memoryBudget);}
    catch(const std::exception& e){farHorizonEnabled_=false;cancelFarMeshWork();std::cerr<<"[Vulkan] far mesh disabled: "<<e.what()<<'\n';}
    try{prepareSurfacePreview(frame,drawWorld&&(chunkFade<=0.f||
        Chunk_Residency::surface_proxy_mode()==Chunk_Residency::SurfaceProxyMode::Force));}
    catch(const std::exception& e){proxyEnabled_=false;std::cerr<<"[Vulkan] surface preview disabled: "<<e.what()<<'\n';}
    try{prepareFarSaved(frame,drawWorld,memoryBudget);}catch(...){farSavedEnabled_=false;}
    // Both terrain cuts and saved draw bands consume the same per-record proof.
    // Capture once before recording; no mixed positive/negative revision within a frame.
    farSavedFrameMask_=farSavedEnabled_&&drawWorld&&preparedFarSaved_?
        preparedFarSaved_->visibleRecords.load(std::memory_order_acquire):0;
    try{prepareFarHorizon(frame,drawWorld,memoryBudget);}
    catch(const std::exception& e){farHorizonEnabled_=false;std::cerr<<"[Vulkan] far horizon disabled: "<<e.what()<<'\n';}
    itemPipeline_.prepare(frame,drawWorld?items:std::span<const ItemVertex>{},wallMaps);
    rainPipeline_.prepare(frame,drawWorld?rain:std::span<const ItemVertex>{});
    entityPipeline_.prepare(frame,drawWorld?entities:std::span<const EntityDraw>{},frustum);
    const auto drawOpaque=[&](const VulkanFrameRuntime::Frame& target,bool previewPass){
        const VkViewport viewport{0,0,float(target.extent.width),float(target.extent.height),0,1};
        const VkRect2D scissor{{0,0},target.extent};
        vkCmdSetViewport(target.cmd,0,1,&viewport);
        vkCmdSetScissor(target.cmd,0,1,&scissor);
        // Draw opaque first; then shaped/cutout, then translucent objects.
        vkCmdBindPipeline(target.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,opaquePipeline_.pipeline());
        const VkDescriptorSet opaqueSets[2]{opaquePipeline_.descriptorSet(),atlasSet_};
        vkCmdBindDescriptorSets(target.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
            opaquePipeline_.layout(),0,2,opaqueSets,0,nullptr);
        const VkDescriptorSet lights=sceneLights_.set(target.frameSlot);
        vkCmdBindDescriptorSets(target.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
            opaquePipeline_.layout(),2,1,&lights,0,nullptr);
        vkCmdPushConstants(target.cmd,opaquePipeline_.layout(),VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(view),&view);
        recordIndirect(target.cmd,f.opaque.buffer(),live,compactDraws_?f.opaqueCount.buffer():VK_NULL_HANDLE);
        // Preview is only visual, first appearance, and never overlaps an
        // old mesh or the conservative proxy exclusion columns. The first depth/color
        // pass (before Hi-Z) is the only preview pass; resumed color uses
        // the loaded depth and color and never draws a candidate twice.
        if(previewPass&&chunkFade<=0.f&&compactDraws_)for(const auto& preview:meshing_.firstDraws()){
            vkCmdDrawIndirectCount(target.cmd,preview.commands,16,preview.commands,0,preview.count,sizeof(VkDrawIndirectCommand));
            if(Mesh_Trace::on())Mesh_Trace::event("vk_mesh_first_draw",tracedFrame,target.frameSlot,preview.count,useHiZ?1u:0u);
        }

    };
    bool post=drawWorld&&(fxaa==1||grain>0.f)&&runtime.supportsSceneCopy()&&!postUnavailable_;
    if(post){
        try{
            if(!postPipeline_.ready())postPipeline_.initialize(runtime,shader("vignette.vert"),shader("post.frag"));
            postPipeline_.prepare(runtime,frame);
        }catch(const VulkanBufferError& e){
            if(e.result==VK_ERROR_DEVICE_LOST)throw;
            post=false;postUnavailable_=true;std::cerr<<"[Vulkan] Optional post effects unavailable: "<<e.what()<<'\n';
        }catch(const std::exception& e){
            post=false;postUnavailable_=true;std::cerr<<"[Vulkan] Optional post effects unavailable: "<<e.what()<<'\n';
        }
    }
    // Explicit indirect-count also keeps misc draws visible after the Hi-Z
    // split pass on Mesa. Both paths use the same sorted command buffer;
    // the count is the bounded live list, not a claim that every slot is visible.
    // The alpha-sort output contains exactly live command slots per pass,
    // including zero commands. Keep one draw API across ordinary and mixed
    // first-preview frames: Mesa can lose the misc layer when alternating
    // fixed-count and indirect-count commands. The logical submission bound
    // is not the culler's counter. A frame-local separate buffer prevents
    // aliasing cull writes and preserves the existing fallback.
    static const bool alwaysCountMisc=[]{
        const char* v=std::getenv("OPTICRAFT_VULKAN_MISC_ALWAYS_COUNT");return !v||v[0]!='0';
    }();
    const bool supportedCount=drawWorld&&compactDraws_&&live&&live<=maxIndirectCount_;
    const bool separateCount=supportedCount&&alwaysCountMisc&&f.miscSubmitCount.buffer();
    const bool legacyCount=supportedCount&&!separateCount&&(previewMisc||useHiZ);
    const auto miscCountBuffer=separateCount?f.miscSubmitCount.buffer():(legacyCount?f.miscCount.buffer():VK_NULL_HANDLE);
    if(miscCountBuffer){
        // Record the four-byte bound each submission. Never cache a recorded
        // value before successful submission (a frame can be aborted).
        if(legacyCount){
            VkMemoryBarrier before{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            before.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_TRANSFER_READ_BIT;
            before.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(frame.cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&before,0,nullptr,0,nullptr);
        }
        vkCmdUpdateBuffer(frame.cmd,miscCountBuffer,0,4,&live);
        VkBufferMemoryBarrier ready{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
        ready.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;ready.dstAccessMask=VK_ACCESS_INDIRECT_COMMAND_READ_BIT;
        ready.srcQueueFamilyIndex=ready.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        ready.buffer=miscCountBuffer;ready.offset=0;ready.size=4;
        vkCmdPipelineBarrier(frame.cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,0,0,nullptr,1,&ready,0,nullptr);
    }
    if(Mesh_Trace::on())Mesh_Trace::event("vk_misc_submit_mode",tracedFrame,live,alwaysCountMisc,
        miscCountBuffer!=VK_NULL_HANDLE,separateCount,previewMisc);
    const bool parallel=drawWorld && live>=64 && parallelPass_.available();
    if(useHiZ){
        runtime.beginColorPass(frame,clearColor,false,true);
        if(view.fogColorStart[3]>=0.f)skyPipeline_.draw(frame,skyBodies);
        drawOpaque(frame,true);
        runtime.endColorPass(frame);
        stamp(8);hiz_.record(runtime,frame,view,live);stamp(9);flags|=8u;
        sortAlpha();runtime.resumeColorPass(frame,parallel);
    }else runtime.beginColorPass(frame,clearColor,parallel,false);
    const auto drawGroup=[&](size_t group,const VulkanFrameRuntime::Frame& target){
        if(group==0){
            if(drawWorld && !useHiZ && view.fogColorStart[3]>=0.f)skyPipeline_.draw(target,skyBodies);
            if(drawWorld && live)drawOpaque(target,!useHiZ);
        }else if(group==1){
            if(drawWorld && live)miscPipeline_.recordDraws(target.cmd,meshing_.miscSet(),atlasSet_,alphaSort_.set(target.frameSlot),view,
                alphaSort_.commands(target.frameSlot),alphaSort_.depthCommandOffset(target.frameSlot),live,false,multiDraw_,maxIndirectCount_,sceneLights_.set(target.frameSlot),miscCountBuffer);
        }else if(group==2){
            if(drawWorld){
                if(farHorizonEnabled_&&farHorizon_&&farHorizonSourceCount_!=0){
                    auto horizonView=view;horizonView.heldLight[3]=-float((farNearRadius_+1)*32);
                    if(Chunk_Residency::far_voxels_enabled()){
                        horizonView.heldLight[0]=-1.f;
                        if(far_shading_enabled()){
                            horizonView.heldLight[1]=-1.f;
                            // The far pass uses negative w, so held-light RGB
                            // cannot contribute illumination. z is an optical flag.
                            horizonView.heldLight[2]=far_water_bed_enabled()?-1.f:0.f;
                        }
                    }
                    static const bool cull=[]{
                        const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_VOXEL_CULL");return !v||v[0]!='0';
                    }();
                    if(cull&&Chunk_Residency::far_voxels_enabled()&&!farVoxelBands_.empty()){
                        std::vector<ItemDrawRange> visible;visible.reserve(128);
                        size_t count=0,bands=0;
                        for(const auto& band:farVoxelBands_){
                            bool keep=true;
                            for(const auto& p:frustum.planes){
                                double sum=p[3],mag=std::abs(double(p[3]));
                                for(size_t d=0;d<3;++d){const double t=double(p[d])*(p[d]>=0?band.hi[d]:band.lo[d]);sum+=t;mag+=std::abs(t);}
                                if(sum< -128.0*std::numeric_limits<float>::epsilon()*(mag+1.0)){keep=false;break;}
                            }
                            if(!keep)continue;
                            ++bands;count+=band.range.count;
                            if(!visible.empty()&&visible.back().first+visible.back().count==band.range.first)visible.back().count+=band.range.count;
                            else visible.push_back(band.range);
                        }
                        farHorizonPipeline_.drawRanges(target,atlasSet_,horizonView,sceneLights_.set(target.frameSlot),visible);
                        if(Mesh_Trace::on())Mesh_Trace::event("org_far_voxel_cull",bands,farVoxelBands_.size(),count,farHorizonSourceCount_,visible.size());
                    }else farHorizonPipeline_.draw(target,atlasSet_,horizonView,sceneLights_.set(target.frameSlot));
                }
                if(farSavedEnabled_&&preparedFarSaved_&&farSavedSourceCount_&&farHorizon_&&farHorizonSourceCount_&&
                    farSavedFrameMask_!=0){
                    std::vector<ItemDrawRange> visible;
                    for(size_t i=0;i<farSavedBands_.size();++i){
                        const auto& section=preparedFarSaved_->sections[i];const auto& band=farSavedBands_[i];
                        if(!farSavedEligible(section.x,section.y,section.z))continue;
                        bool keep=true;
                        for(const auto& p:frustum.planes){
                            double sum=p[3],mag=std::abs(double(p[3]));
                            for(size_t d=0;d<3;++d){const double t=double(p[d])*(p[d]>=0?band.hi[d]:band.lo[d]);sum+=t;mag+=std::abs(t);}
                            if(sum< -128.0*std::numeric_limits<float>::epsilon()*(mag+1.0)){keep=false;break;}
                        }
                        if(keep)visible.push_back(band.range);
                    }
                    auto savedView=view;savedView.heldLight[3]=-float((farNearRadius_+1)*32);savedView.heldLight[0]=-1.f;
                    if(far_shading_enabled())savedView.heldLight[1]=-1.f;
                    farSavedPipeline_.drawRanges(target,atlasSet_,savedView,sceneLights_.set(target.frameSlot),visible);
                    if(Mesh_Trace::on())Mesh_Trace::event("org_far_saved_draw_mask",std::popcount(farSavedFrameMask_),
                        preparedFarSaved_->records.size(),visible.size(),int64_t(farSavedFrameMask_));
                }
                if(proxyEnabled_&&!proxyVertices_.empty())proxyPipeline_.draw(target,atlasSet_,view,sceneLights_.set(target.frameSlot));
                entityPipeline_.draw(target,view,sceneLights_.set(target.frameSlot));itemPipeline_.draw(target,atlasSet_,view,sceneLights_.set(target.frameSlot));
            }
        }else if(group==3){
            if(drawWorld && live){
                miscPipeline_.recordDraws(target.cmd,meshing_.miscSet(),atlasSet_,alphaSort_.set(target.frameSlot),view,
                    alphaSort_.commands(target.frameSlot),0,live,true,multiDraw_,maxIndirectCount_,sceneLights_.set(target.frameSlot),miscCountBuffer);
                // The additional lifted water mist layer terminates at the exact
                // mesh boundary, exposing its individual triangles against the
                // continuous far surface. Both surfaces already shade water mist.
                static const bool liftedFarMist=[]{
                    const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_LIFTED_WATER_MIST");
                    return v&&v[0]!='0';
                }();
                const bool continuousWater=farHorizonEnabled_&&farHorizon_&&farHorizonSourceCount_!=0&&far_shading_enabled();
                if((!continuousWater||liftedFarMist)&&view.fogColorStart[3]>=0.f && view.fogEnd[1]>0.f && view.fogEnd[2]>-.12f && view.fogEnd[2]<.40f){
                    auto mist=view;mist.heldLight[3]=-1.f; // dedicated alpha draw mode; ABI stays 128 bytes
                    miscPipeline_.recordDraws(target.cmd,meshing_.miscSet(),atlasSet_,alphaSort_.set(target.frameSlot),mist,
                        alphaSort_.commands(target.frameSlot),0,live,true,multiDraw_,maxIndirectCount_,sceneLights_.set(target.frameSlot),miscCountBuffer);
                }
            }
            if(drawWorld)rainPipeline_.draw(target,atlasSet_,view,sceneLights_.set(target.frameSlot));
        }else if(!post){
            if(drawWorld)vignettePipeline_.draw(target,vignetteStrength);
            uiPipeline_.draw(target,ui,atlasSet_);
        }
    };
    if(parallel){
        parallelPass_.record(frame,useHiZ?runtime.resumeRenderPass():frame.renderPass,drawGroup);
        if(!parallelDrawLogged_){parallelDrawLogged_=true;std::cout<<"[Vulkan] Production parallel graphics recording active\n";}
    }else for(size_t group=0;group<5;++group)drawGroup(group,frame);
    runtime.endColorPass(frame);
    if(post){
        postPipeline_.copy(runtime,frame);
        runtime.beginPostColorPass(frame);
        postPipeline_.draw(runtime,frame,fxaa,grain,skyBodies.sunDirection[3]);
        vignettePipeline_.draw(frame,vignetteStrength);
        uiPipeline_.draw(frame,ui,atlasSet_);
        runtime.endColorPass(frame);
        if(!postLogged_){postLogged_=true;std::cout<<"[Vulkan] FXAA/film grain post effects active\n";}
    }
    if(tracedFrame && drawWorld && live){
        // Observe compact opaque count and the bounded misc command list size.
        // The depth-sorted misc culler does not write its optional counter.
        // Resolve after this slot's fence, not by stalling presentation.
        VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        b.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
        b.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
        vkCmdPipelineBarrier(frame.cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                             0,1,&b,0,nullptr,0,nullptr);
        const VkBufferCopy a{0,0,4};
        if(compactDraws_)vkCmdCopyBuffer(frame.cmd,f.opaqueCount.buffer(),meshTrace.buffer.buffer(),1,&a);
        vkCmdUpdateBuffer(frame.cmd,meshTrace.buffer.buffer(),4,4,&live);
        b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;b.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(frame.cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                             0,1,&b,0,nullptr,0,nullptr);
        meshTrace.frame=tracedFrame;
    }
    // Optional speculative height work only when no visible mesh/transfer
    // work competes this frame. Never part of current mesh owner budget.
    static const bool ridgeOptIn=[]{const char* v=std::getenv("OPTICRAFT_GPU_RIDGE_PREFETCH");return v&&v[0]=='1';}();
    if(ridgeOptIn)pumpRidgeHeight(frame,work==0&&changed.empty()&&meshing_.pendingCount()==0&&meshing_.inFlightCount()==0&&
                    workBudget_.budget()>=4&&(gpuTimes_[0]<0||gpuTimes_[0]<13.0));
    stamp(3);
}
void VulkanLiveWorldRenderer::attachWorld(Chunk_Manager& manager){
    // CPU remains authoritative; only a bounded height-candidate mailbox is
    // shared, not Chunk_Manager, chunk objects, light or save ownership.
    const auto generator=manager.world_generator_snapshot();
    auto mailbox=generator?generator->ridge_height_prefetch():nullptr;
    if(mailbox)mailbox->attach();
    auto old=ridgeTarget_.exchange(mailbox,std::memory_order_acq_rel);
    if(old&&old!=mailbox)old->detach();
}
void VulkanLiveWorldRenderer::pumpRidgeHeight(const VulkanFrameRuntime::Frame& frame,bool allowRecord){
    auto target=ridgeTarget_.load(std::memory_order_acquire);
    if(ridgeFailed_){if(target&&target->attached())target->detach();return;}
    if(!target&&!ridgeHeight_.busy()&&!ridgePending_)return;
    try{
        if(ridgeHeight_.busy()){
            Worldgen_Ridge::Height_Result result;
            if(!ridgeHeight_.tryComplete(result))return; // exact fence not ready, no wait
            if(Mesh_Trace::on())Mesh_Trace::event("org_gpu_ridge_candidate",result.request.worldEpoch,result.request.requestId,result.request.x,result.request.z,result.heights.size());
            ridgePending_=std::move(result);
        }
        if(ridgePending_){
            if(ridgeMailbox_&&!ridgeMailbox_->submitGpu(*ridgePending_))return;
            ridgePending_.reset();
        }
        ridgeMailbox_=std::move(target);
        if(!allowRecord||!ridgeMailbox_||!ridgeMailbox_->attached())return;
        if(!ridgeInitialized_){
            static const bool exactDivide=[]{const char* v=std::getenv("OPTICRAFT_GPU_RIDGE_EXACT");return v&&v[0]=='1';}();
            static const bool strictRequested=[]{const char* v=std::getenv("OPTICRAFT_GPU_RIDGE_STRICT");return v&&v[0]=='1';}();
            const char* shader=(exactDivide||strictRequested)?"worldgen_ridge_height_exact.comp.spv":"worldgen_ridge_height.comp.spv";
            ridgeHeight_.initialize(runtime_->physicalDevice(),device_,shaderDirectory_/shader,runtime_->pipelineCache(),strictRequested);
            if(strictRequested)std::cerr<<"[Vulkan] Ridge strict FP32 "<<(ridgeHeight_.strictFloat32()?"active":"unsupported, verified exact fallback")<<'\n';
            ridgeInitialized_=true;
        }
        if(auto req=ridgeMailbox_->takeGpu()){
            if(ridgeHeight_.record(frame.cmd,*req)){
                ridgeRecorded_=true;
                if(Mesh_Trace::on())Mesh_Trace::event("org_gpu_ridge_record",req->worldEpoch,req->requestId,req->x,req->z,req->width,req->height);
            }else{
                // Consume this optional failed admission without blocking.
                ridgePending_=Worldgen_Ridge::Height_Result{*req,{}};
            }
        }
    }catch(const VulkanBufferError& e){
        if(e.result==VK_ERROR_DEVICE_LOST)throw;
        ridgeFailed_=true;if(ridgeMailbox_)ridgeMailbox_->detach();
        std::cerr<<"[Vulkan] optional Ridge height disabled: "<<e.what()<<'\n';
    }catch(const std::exception& e){
        ridgeFailed_=true;if(ridgeMailbox_)ridgeMailbox_->detach();
        std::cerr<<"[Vulkan] optional Ridge height disabled: "<<e.what()<<'\n';
    }
}
void VulkanLiveWorldRenderer::ridgeHeightSubmitted(VkFence fence){
    if(ridgeRecorded_){ridgeHeight_.submitted(fence);ridgeRecorded_=false;}
}
void VulkanLiveWorldRenderer::pumpWorldgen(){
    // Compatibility hook; CPU-column material work is pumped by Chunk_Manager.
}
void VulkanLiveWorldRenderer::detachWorldIdle(bool /*destroyingStream*/){
    if(auto target=ridgeTarget_.exchange({},std::memory_order_acq_rel))target->detach();
    if(ridgeMailbox_)ridgeMailbox_->detach();
    ridgeHeight_.retire();ridgeMailbox_.reset();ridgePending_.reset();ridgeRecorded_=false;
    surfacePreview_.reset();preparedSurfacePreview_.reset();proxyVertices_.clear();proxyDrawRevision_=UINT64_MAX;++proxyVertexRevision_;
    cancelFarMeshWork();retireLoadingFarMesh();proxyFarTerrain_.reset();farRecall_={};
    farPrewarmTarget_.reset();farHorizon_.reset();preparedFarHorizon_.reset();farHorizonVertices_.clear();
    farHorizonSourceCount_=0;farVoxelBands_.clear();farCellOwner_.reset();std::vector<uint32_t>{}.swap(farMaskWords_);farWindow_={};farHorizonRevision_=++farHorizonSerial_;
    farSaved_.reset();preparedFarSaved_.reset();farSavedVertices_.clear();farSavedBands_.clear();farSavedSourceCount_=0;++farSavedRevision_;
    minimap_.resetIdle();
}
void VulkanLiveWorldRenderer::shutdown()noexcept{
    detachWorldIdle();
    ridgeHeight_.shutdown();ridgeInitialized_=false;ridgeFailed_=false;
    parallelPass_.shutdown();parallelDrawLogged_=false;
    // Owner must unregister Game callbacks, then wait for GPU idle before this.
    if(meshQueries_ && device_)vkDestroyQueryPool(device_,meshQueries_,nullptr);
    meshQueries_=VK_NULL_HANDLE;timestampBits_=0;timestampNs_=0;timestampWork_.fill(0);timestampCount_.fill(false);timestampFrames_.fill(0);timestampPublished_.fill(0);timestampFlags_.fill(0);gpuTimes_.fill(-1);
    for(auto& cache:miscCache_)cache.invalidate();drawRevision_=0;reusedMisc_=false;
    hiz_.shutdown();
    entityPipeline_.shutdown();
    rainPipeline_.shutdown();
    proxyPipeline_.shutdown();proxyEnabled_=false;surfacePreview_.reset();preparedSurfacePreview_.reset();proxyVertices_.clear();
    farSavedPipeline_.shutdown();farSavedEnabled_=false;farSaved_.reset();preparedFarSaved_.reset();farSavedVertices_.clear();farSavedBands_.clear();farSavedSourceCount_=0;++farSavedRevision_;farHorizonPipeline_.shutdown();farHorizonEnabled_=false;farPrewarmTarget_.reset();farHorizon_.reset();preparedFarHorizon_.reset();farHorizonVertices_.clear();farVoxelBands_.clear();farCellOwner_.reset();farWindow_={};
    itemPipeline_.shutdown();
    postPipeline_.shutdown();postUnavailable_=false;postLogged_=false;
    vignettePipeline_.shutdown();
    uiPipeline_.shutdown();
    opaquePipeline_.shutdown();miscPipeline_.shutdown();alphaSort_.shutdown();
    sceneLights_.shutdown();
    skyPipeline_.shutdown();
    for(auto& trace:traceReadback_){trace.buffer.destroy();trace.frame=0;}
    for(auto& frame:indirect_){
        frame.miscCuller.shutdown();frame.opaqueCuller.shutdown();
        frame.misc.destroy();frame.opaque.destroy();frame.previewMisc.destroy();
        frame.miscCount.destroy();frame.opaqueCount.destroy();frame.miscSubmitCount.destroy();
    }
    minimap_.shutdown();meshing_.shutdown();atlas_.shutdown();materials_.shutdown();stream_.shutdown();
    device_=VK_NULL_HANDLE;runtime_=nullptr;atlasSet_=VK_NULL_HANDLE;
    initialUploadsRecorded_=false;staticStagingReleased_=false;
    pipelineSwapchainGeneration_=0;uploadFrameSlot_=UINT32_MAX;
}
} // namespace OptiCraft::Vulkan
