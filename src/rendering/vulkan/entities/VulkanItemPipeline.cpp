#include "rendering/vulkan/entities/VulkanItemPipeline.h"
#include "utils/profiling/Mesh_Trace.h"
#include <cstdlib>
#include <algorithm>
#include <array>
#include <cstddef>
#include <stdexcept>
#include <string>
namespace OptiCraft::Vulkan {
namespace {
void check(VkResult r,const char* where){if(r!=VK_SUCCESS)throw std::runtime_error(std::string(where)+": "+std::to_string(r));}
VkShaderModule makeShader(VkDevice device,std::span<const uint32_t> code){
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize=code.size_bytes();ci.pCode=code.data();VkShaderModule shader=VK_NULL_HANDLE;
    check(vkCreateShaderModule(device,&ci,nullptr,&shader),"Item shader");return shader;
}
}
void VulkanItemPipeline::initialize(VulkanFrameRuntime& rt,VkDescriptorSetLayout atlasLayout,VkDescriptorSetLayout sceneLightLayout,std::span<const uint32_t> vs,std::span<const uint32_t> fs){
    initialize(rt.physicalDevice(),rt.device(),rt.renderPass(),atlasLayout,sceneLightLayout,vs,fs);
}
void VulkanItemPipeline::initialize(VkPhysicalDevice physical,VkDevice device,VkRenderPass renderPass,VkDescriptorSetLayout atlasLayout,VkDescriptorSetLayout sceneLightLayout,std::span<const uint32_t> vs,std::span<const uint32_t> fs){
    if(device_||!physical||!device||!renderPass)throw std::invalid_argument("Invalid graphics pipeline device");
    device_=device;physical_=physical;
    try {
        VkPushConstantRange push{VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(WorldViewParams)};
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        const VkDescriptorSetLayoutBinding binding{0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo ml{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        ml.bindingCount=1;ml.pBindings=&binding;
        check(vkCreateDescriptorSetLayout(device_,&ml,nullptr,&mapLayout_),"Wall map layout");
        const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,static_cast<uint32_t>(buffers_.size())};
        VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pool.maxSets=size.descriptorCount;pool.poolSizeCount=1;pool.pPoolSizes=&size;
        check(vkCreateDescriptorPool(device_,&pool,nullptr,&mapPool_),"Wall map pool");
        for(auto& f:buffers_){
            VkDescriptorSetAllocateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            set.descriptorPool=mapPool_;set.descriptorSetCount=1;set.pSetLayouts=&mapLayout_;
            check(vkAllocateDescriptorSets(device_,&set,&f.mapSet),"Wall map set");
        }
        const VkDescriptorSetLayout layouts[]{atlasLayout,sceneLightLayout,mapLayout_};
        pl.setLayoutCount=3;pl.pSetLayouts=layouts;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&push;
        check(vkCreatePipelineLayout(device_,&pl,nullptr,&layout_),"Item pipeline layout");
        if(farFormat_){
            constexpr auto indices=FarQuadIndexPlan::quad(0);
            farQuadIndices_.create(physical_,device_,sizeof(indices),VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            farQuadIndices_.write(0,indices.data(),sizeof(indices));
            if(Mesh_Trace::on())Mesh_Trace::event("org_far_index_pattern",sizeof(indices),1);
        }
        recreate(renderPass,vs,fs);
    }catch(...){shutdown();throw;}
}
void VulkanItemPipeline::recreate(VkRenderPass pass,std::span<const uint32_t> vsCode,std::span<const uint32_t> fsCode){
    if(pipeline_)vkDestroyPipeline(device_,pipeline_,nullptr);
    if(compactPipeline_)vkDestroyPipeline(device_,compactPipeline_,nullptr);
    pipeline_=compactPipeline_=VK_NULL_HANDLE;
    VkShaderModule vs=VK_NULL_HANDLE,fs=VK_NULL_HANDLE;
    try {
        vs=makeShader(device_,vsCode);fs=makeShader(device_,fsCode);
        std::array<VkPipelineShaderStageCreateInfo,2> stages{};
        for(auto& s:stages){s.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;s.pName="main";}
        stages[0].stage=VK_SHADER_STAGE_VERTEX_BIT;stages[0].module=vs;
        stages[1].stage=VK_SHADER_STAGE_FRAGMENT_BIT;stages[1].module=fs;
        VkVertexInputBindingDescription binding{0,uint32_t(farFormat_?sizeof(FarItemQuad):sizeof(ItemVertex)),farFormat_?VK_VERTEX_INPUT_RATE_INSTANCE:VK_VERTEX_INPUT_RATE_VERTEX};
        const std::array<VkVertexInputAttributeDescription,5> attributes{{
            {0,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(ItemVertex,x)},
            {1,0,VK_FORMAT_R32G32_SFLOAT,offsetof(ItemVertex,u)},
            {2,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(ItemVertex,nx)},
            {3,0,VK_FORMAT_R32_SFLOAT,offsetof(ItemVertex,light)},
            {4,0,VK_FORMAT_R32_UINT,offsetof(ItemVertex,pigment)}}};
        std::array<VkVertexInputAttributeDescription,4> farAttributes{{
            {0,0,VK_FORMAT_R32G32B32A32_SFLOAT,offsetof(FarItemQuad,x0)},
            {1,0,VK_FORMAT_R32G32B32A32_SFLOAT,offsetof(FarItemQuad,y)},
            {2,0,VK_FORMAT_R32G32B32A32_SFLOAT,offsetof(FarItemQuad,u0)},
            {3,0,VK_FORMAT_R32_UINT,offsetof(FarItemQuad,face)}}};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount=1;vi.pVertexBindingDescriptions=&binding;
        vi.vertexAttributeDescriptionCount=uint32_t(farFormat_?farAttributes.size():attributes.size());
        vi.pVertexAttributeDescriptions=farFormat_?farAttributes.data():attributes.data();
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};vp.viewportCount=1;vp.scissorCount=1;
        const std::array<VkDynamicState,2> states{VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};dy.dynamicStateCount=2;dy.pDynamicStates=states.data();
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};rs.polygonMode=VK_POLYGON_MODE_FILL;rs.cullMode=VK_CULL_MODE_NONE;rs.lineWidth=1.f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable=VK_TRUE;ds.depthWriteEnable=translucent_?VK_FALSE:VK_TRUE;ds.depthCompareOp=VK_COMPARE_OP_LESS_OR_EQUAL;
        VkPipelineColorBlendAttachmentState attachment{};
        attachment.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
        attachment.blendEnable=translucent_?VK_TRUE:VK_FALSE;attachment.srcColorBlendFactor=VK_BLEND_FACTOR_SRC_ALPHA;attachment.dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;attachment.colorBlendOp=VK_BLEND_OP_ADD;
        attachment.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;attachment.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;attachment.alphaBlendOp=VK_BLEND_OP_ADD;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};cb.attachmentCount=1;cb.pAttachments=&attachment;
        VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};gp.stageCount=2;gp.pStages=stages.data();gp.pVertexInputState=&vi;gp.pInputAssemblyState=&ia;gp.pViewportState=&vp;gp.pDynamicState=&dy;gp.pRasterizationState=&rs;gp.pMultisampleState=&ms;gp.pDepthStencilState=&ds;gp.pColorBlendState=&cb;gp.layout=layout_;gp.renderPass=pass;
        check(vkCreateGraphicsPipelines(device_,VK_NULL_HANDLE,1,&gp,nullptr,&pipeline_),"Item graphics pipeline");
        const char* compactEnv=std::getenv("OPTICRAFT_ORGASM_FAR_COMPACT_Y");
        const char* compactDriverEnv=std::getenv("OPTICRAFT_ORGASM_FAR_COMPACT_PIPELINE");
        if(farFormat_&&compactAllowed_&&(!compactEnv||compactEnv[0]!='0')&&(!compactDriverEnv||compactDriverEnv[0]!='0')){
            binding.stride=sizeof(FarItemQuadCompact);
            farAttributes[1].format=VK_FORMAT_R32G32_SFLOAT;
            farAttributes[1].offset=offsetof(FarItemQuadCompact,y);
            farAttributes[2].offset=offsetof(FarItemQuadCompact,u0);
            farAttributes[3].offset=offsetof(FarItemQuadCompact,face);
            const uint32_t compact=1;
            const VkSpecializationMapEntry entry{0,0,sizeof(compact)};
            const VkSpecializationInfo info{1,&entry,sizeof(compact),&compact};
            stages[0].pSpecializationInfo=&info;
            VkFormatProperties yFormat{};vkGetPhysicalDeviceFormatProperties(physical_,VK_FORMAT_R32G32_SFLOAT,&yFormat);
            const auto result=(yFormat.bufferFeatures&VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT)?
                vkCreateGraphicsPipelines(device_,VK_NULL_HANDLE,1,&gp,nullptr,&compactPipeline_):VK_ERROR_FORMAT_NOT_SUPPORTED;
            if(result==VK_ERROR_DEVICE_LOST)throw VulkanBufferError(result,"Compact far quad pipeline");
            if(result!=VK_SUCCESS){
                if(compactPipeline_)vkDestroyPipeline(device_,compactPipeline_,nullptr);
                compactPipeline_=VK_NULL_HANDLE;
                if(Mesh_Trace::on())Mesh_Trace::event("org_far_compact_pipeline_unavailable",result);
            }
        }
    }catch(...){if(vs)vkDestroyShaderModule(device_,vs,nullptr);if(fs)vkDestroyShaderModule(device_,fs,nullptr);throw;}
    vkDestroyShaderModule(device_,vs,nullptr);vkDestroyShaderModule(device_,fs,nullptr);
}
void VulkanItemPipeline::prepare(const VulkanFrameRuntime::Frame& frame,std::span<const ItemVertex> items,
                                std::span<const Wall_Map_Visual::Tile_Ptr> maps){
    auto& f=buffers_.at(frame.frameSlot);packedVersions_.release(frame.frameSlot);
    f.immutableRevision=UINT64_MAX;f.count=0;f.indexed=false;stats_={};
    if(items.empty())return;
    // beginFrame already waited for this slot. No write or descriptor change
    // can race a submitted read on a different frame slot.
    const VkDeviceSize mapBytes=maps.empty()?sizeof(uint32_t):Wall_Map_Visual::buffer_bytes;
    if(f.mapPixels.size()<mapBytes){
        f.mapPixels.destroy();f.mapUploads.clear();
        f.mapPixels.create(physical_,device_,mapBytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                           VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        constexpr uint32_t empty=Wall_Map_Visual::paper;
        f.mapPixels.write(0,&empty,sizeof(empty));
        const VkDescriptorBufferInfo info{f.mapPixels.buffer(),0,mapBytes};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet=f.mapSet;write.descriptorCount=1;write.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        write.pBufferInfo=&info;vkUpdateDescriptorSets(device_,1,&write,0,nullptr);
    }
    f.mapUploads.refresh(maps,[&](size_t at,const Wall_Map_Visual::Pixels& pixels){
        f.mapPixels.write(at,pixels.data(),sizeof(pixels));
    });
    if(items.size()>UINT32_MAX)throw std::length_error("Item vertex count");
    if(items.size()%3==0){scratch_.build(items);f.indexed=scratch_.savesBytes();}
    const auto vertices=f.indexed?std::span<const ItemVertex>(scratch_.vertices):items;
    auto upload=[&](VulkanDeviceBuffer& buffer,const void* data,VkDeviceSize bytes,VkBufferUsageFlags usage){
        if(buffer.size()<bytes){buffer.destroy();buffer.create(physical_,device_,std::max<VkDeviceSize>(bytes,256*1024),usage,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);}
        buffer.write(0,data,bytes);
    };
    upload(f.vertices,vertices.data(),vertices.size_bytes(),VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    if(f.indexed)upload(f.indices,scratch_.indices.data(),scratch_.indices.size()*sizeof(uint32_t),VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    f.count=uint32_t(items.size());
    stats_={items.size_bytes(),vertices.size_bytes()+(f.indexed?scratch_.indices.size()*sizeof(uint32_t):0),f.indexed};
}
void VulkanItemPipeline::prepareImmutable(const VulkanFrameRuntime::Frame& frame,std::span<const ItemVertex> vertices,uint64_t revision){
    auto& f=buffers_.at(frame.frameSlot);
    if(f.immutableRevision==revision)return;
    prepare(frame,vertices);f.immutableRevision=revision;
}
namespace {
bool farPackedShareEnabled() noexcept {
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_SHARED_GPU");return !v||v[0]!='0';}();
    return enabled;
}
bool farPackedPressureEnabled() noexcept {
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_ORGASM_FAR_PRESSURE_RECLAIM");return !v||v[0]!='0';}();
    return enabled;
}
}
bool VulkanItemPipeline::hasPackedRevision(uint64_t revision,uint32_t sourceCount,bool compact)const noexcept{
    if(!farFormat_||!farPackedShareEnabled()||!sourceCount||(compact&&!compactSupported()))return false;
    const auto* v=packedVersions_.findRevision(revision);
    return v&&v->vertices&&v->count==sourceCount&&v->compact==compact;
}
bool VulkanItemPipeline::activatePackedRevision(uint64_t revision,uint32_t sourceCount,bool compact,const DeviceMemoryUsage* budget)noexcept{
    if(!hasPackedRevision(revision,sourceCount,compact))return false;
    const auto* v=packedVersions_.findRevision(revision);
    if(budget&&farPackedPressureEnabled()&&heapUnderPressure(*budget,v->vertices.heapIndex()))return false;
    return packedVersions_.activateRevision(revision);
}
void VulkanItemPipeline::reclaimPackedIdle(const DeviceMemoryUsage& budget){
    if(!farFormat_||!farPackedPressureEnabled())return;
    uint64_t bytes=0;
    const auto removed=packedVersions_.trimIdleIf([&](const PackedMesh& v){
        if(!v.vertices||!heapUnderPressure(budget,v.vertices.heapIndex()))return false;
        bytes+=v.vertices.allocationBytes();return true;
    });
    if(removed&&Mesh_Trace::on())Mesh_Trace::event("org_far_gpu_idle_reclaim",removed,bytes,packedVersions_.size(),
        packedVersions_.current()?packedVersions_.current()->revision:0);
}
bool VulkanItemPipeline::preparePackedImmutable(const VulkanFrameRuntime::Frame& frame,std::span<const FarItemQuad> vertices,
    uint32_t sourceCount,uint64_t revision,const DeviceMemoryUsage* budget){
    return prepareFarImmutable(frame,std::as_bytes(vertices),vertices.size(),false,sourceCount,revision,budget);
}
bool VulkanItemPipeline::prepareCompactImmutable(const VulkanFrameRuntime::Frame& frame,const FarQuadStorage& vertices,
    uint32_t sourceCount,uint64_t revision,const DeviceMemoryUsage* budget){
    if(!vertices.paged())return prepareFarImmutable(frame,std::as_bytes(std::span(vertices.small())),vertices.size(),true,sourceCount,revision,budget);
    // A revision remains contiguous on GPU, but worker-owned upload storage
    // consists of fixed-size pages; no flattening buffer is necessary.
    std::vector<std::span<const std::byte>> segments;
    segments.reserve(vertices.pageCount());
    for(size_t p=0;p<vertices.pageCount();++p)segments.push_back(std::as_bytes(vertices.page(p)));
    return prepareFarImmutable(frame,{},vertices.size(),true,sourceCount,revision,budget,segments);
}
bool VulkanItemPipeline::prepareFarImmutable(const VulkanFrameRuntime::Frame& frame,std::span<const std::byte> vertices,
    size_t quadCount,bool compact,uint32_t sourceCount,uint64_t revision,const DeviceMemoryUsage* budget,std::span<const std::span<const std::byte>> segments){
    if(!farFormat_||(compact&&!compactPipeline_))throw std::logic_error("unsupported far geometry format");
    auto& f=buffers_.at(frame.frameSlot);
    if(!farPackedPressureEnabled())budget=nullptr;
    const bool share=farPackedShareEnabled();
    if(f.immutableRevision==revision){
        if(f.compact!=compact)throw std::invalid_argument("far revision format mismatch");
        const auto* current=packedVersions_.current();
        return share&&current&&current->revision==revision&&current->count==sourceCount;
    }
    // A shared current version may be rebound after CPU upload storage was
    // released. Its metadata, not now-empty upload spans, describes the draw.
    if(share&&sourceCount){
        const auto* current=packedVersions_.current();
        if(current&&current->revision==revision){
            if(current->count!=sourceCount||current->compact!=compact)throw std::invalid_argument("shared packed item count/format");
            packedVersions_.release(frame.frameSlot);
            if(!packedVersions_.bindCurrent(frame.frameSlot,revision))throw std::logic_error("shared packed version lost");
            f.count=current->count;f.indexed=current->indexed;f.compact=current->compact;f.immutableRevision=revision;
            if(budget)reclaimPackedIdle(*budget);
            stats_={uint64_t(sourceCount)*sizeof(FarItemVertex),0,f.indexed};
            if(Mesh_Trace::on())Mesh_Trace::event("org_far_shared_mesh_reuse",revision,frame.frameSlot,packedVersions_.size());
            return true;
        }
    }
    if(quadCount*6!=sourceCount||!FarQuadIndexPlan::valid(0,sourceCount,sourceCount))
        throw std::invalid_argument("packed item count");
    auto ensure=[&](VulkanDeviceBuffer& buffer,VkDeviceSize bytes,VkBufferUsageFlags usage,bool grow,const DeviceMemoryUsage* strictlyOptional=nullptr){
        if(!bytes||buffer.size()>=bytes)return;
        buffer.destroy();
        const VkDeviceSize capacity=std::max<VkDeviceSize>(grow?bytes+bytes/3:bytes,256*1024);
        // Growth slack is useful for fast recentering, but not mandatory.
        // Failed optional admission falls back to the exact current size.
        if(grow&&budget&&!strictlyOptional&&capacity>std::max<VkDeviceSize>(bytes,256*1024)){
            try{
                buffer.create(physical_,device_,capacity,usage,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,budget);
                return;
            }catch(const VulkanBufferError& e){
                if(e.result!=VK_ERROR_OUT_OF_DEVICE_MEMORY&&e.result!=VK_ERROR_OUT_OF_HOST_MEMORY)throw;
                if(Mesh_Trace::on())Mesh_Trace::event("org_far_gpu_growth_exact",capacity,std::max<VkDeviceSize>(bytes,256*1024));
            }
            buffer.create(physical_,device_,std::max<VkDeviceSize>(bytes,256*1024),usage,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            return;
        }
        buffer.create(physical_,device_,capacity,usage,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,strictlyOptional);
    };
    const VkDeviceSize vb=quadCount*(compact?sizeof(FarItemQuadCompact):sizeof(FarItemQuad));
    VkDeviceSize total=vertices.size_bytes();
    for(auto s:segments){if(total>vb||s.size_bytes()>vb-total)throw std::invalid_argument("far segment bytes");total+=s.size_bytes();}
    if(total!=vb||(!vertices.empty()&&!segments.empty()))throw std::invalid_argument("far byte count");
    auto upload=[&](VulkanDeviceBuffer& buffer,bool grow){
        if(!vb)return;ensure(buffer,vb,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,grow);
        if(segments.empty())buffer.write(0,vertices.data(),vb);
        else buffer.writeSegments(0,segments);
    };
    if(share){
        // The caller has waited this slot's fence. Its old reference can be
        // retired, but the other slot and current published version still
        // own their immutable buffers.
        packedVersions_.release(frame.frameSlot);
        if(!sourceCount){
            packedVersions_.clearCurrent();packedVersions_.trimIdle(0);
        }else{
            const bool first=packedVersions_.size()==0;
            auto p=packedVersions_.acquire([&](const PackedMesh& m){return m.vertices.size()>=vb;});
            const bool allocated=p->vertices.size()<vb;
            upload(p->vertices,true);
            p->count=sourceCount;p->indexed=sourceCount!=0;p->compact=compact;p->revision=revision;
            packedVersions_.publish(frame.frameSlot,p);
            if(first){
                // Reserve one reusable next generation during the first
                // picture, not on the first subsequent streaming move.
                try{
                    auto spare=std::make_shared<PackedMesh>();
                    ensure(spare->vertices,p->vertices.size(),VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,false,budget);
                    packedVersions_.addIdle(std::move(spare));
                }catch(const VulkanBufferError& e){if(e.result==VK_ERROR_DEVICE_LOST)throw;}
                catch(const std::exception&){}
            }
            packedVersions_.trimIdle(2);
            if(budget)reclaimPackedIdle(*budget);
            if(Mesh_Trace::on())Mesh_Trace::event("org_far_shared_mesh_upload",revision,vb,allocated,
                packedVersions_.size(),p->vertices.size());
        }
    }else{
        upload(f.vertices,false);
    }
    f.count=sourceCount;f.indexed=sourceCount!=0;f.compact=compact;f.immutableRevision=revision;
    stats_={uint64_t(sourceCount)*sizeof(FarItemVertex),vb,f.indexed};
    return share&&sourceCount!=0;
}
void VulkanItemPipeline::prepareVisualMask(const VulkanFrameRuntime::Frame& frame,std::span<const uint32_t> words){
    // This is the dedicated far-terrain pipeline's otherwise-unused map
    // descriptor. Frame-slot fence already completed, other passes are
    // separate pipeline instances and cannot observe these bytes.
    auto& f=buffers_.at(frame.frameSlot);
    if(words.empty()||!f.count)return;
    const VkDeviceSize bytes=words.size_bytes();
    if(f.mapPixels.size()<bytes){
        f.mapPixels.destroy();f.mapUploads.clear();
        f.mapPixels.create(physical_,device_,bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        const VkDescriptorBufferInfo info{f.mapPixels.buffer(),0,bytes};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet=f.mapSet;write.descriptorCount=1;write.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        write.pBufferInfo=&info;vkUpdateDescriptorSets(device_,1,&write,0,nullptr);
    }
    f.mapPixels.write(0,words.data(),bytes);
}
void VulkanItemPipeline::draw(const VulkanFrameRuntime::Frame& frame,VkDescriptorSet atlas,const WorldViewParams& view,VkDescriptorSet sceneLights)const{
    const ItemDrawRange all{0,buffers_.at(frame.frameSlot).count};
    drawRanges(frame,atlas,view,sceneLights,std::span<const ItemDrawRange>(&all,1));
}
void VulkanItemPipeline::drawRanges(const VulkanFrameRuntime::Frame& frame,VkDescriptorSet atlas,const WorldViewParams& view,VkDescriptorSet sceneLights,std::span<const ItemDrawRange> ranges)const{
    const auto& f=buffers_.at(frame.frameSlot);if(!f.count||ranges.empty())return;
    const VkViewport vp{0,0,float(frame.extent.width),float(frame.extent.height),0,1};const VkRect2D sc{{0,0},frame.extent};
    vkCmdSetViewport(frame.cmd,0,1,&vp);vkCmdSetScissor(frame.cmd,0,1,&sc);
    vkCmdBindPipeline(frame.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,farFormat_&&f.compact?compactPipeline_:pipeline_);
    const auto* shared=packedVersions_.bound(frame.frameSlot);
    const VkBuffer buffer=shared?shared->vertices.buffer():f.vertices.buffer();const VkDeviceSize zero=0;vkCmdBindVertexBuffers(frame.cmd,0,1,&buffer,&zero);
    const VkDescriptorSet sets[]{atlas,sceneLights,f.mapSet};
    vkCmdBindDescriptorSets(frame.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,layout_,0,3,sets,0,nullptr);
    vkCmdPushConstants(frame.cmd,layout_,VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(view),&view);
    if(farFormat_){
        // One four-vertex indexed instance per source face; firstInstance
        // addresses the matching contiguous band without any index copies.
        vkCmdBindIndexBuffer(frame.cmd,farQuadIndices_.buffer(),0,VK_INDEX_TYPE_UINT16);
        uint32_t calls=0;
        for(const auto r:ranges)if(r.count&&FarQuadIndexPlan::valid(r.first,r.count,f.count)){
            vkCmdDrawIndexed(frame.cmd,6,r.count/6,0,0,r.first/6);++calls;
        }
        if(Mesh_Trace::on())Mesh_Trace::event("org_far_index_draws",ranges.size(),calls,f.count);
        return;
    }
    if(f.indexed)vkCmdBindIndexBuffer(frame.cmd,f.indices.buffer(),0,VK_INDEX_TYPE_UINT32);
    // The compact index plan retains all source triangle positions.
    for(auto r:ranges){
        if(!r.count||r.first>f.count||r.count>f.count-r.first)continue;
        if(f.indexed)vkCmdDrawIndexed(frame.cmd,r.count,1,r.first,0,0);
        else vkCmdDraw(frame.cmd,r.count,1,r.first,0);
    }
}
void VulkanItemPipeline::shutdown()noexcept{
    packedVersions_.clear();farQuadIndices_.destroy();
    for(auto& frame:buffers_)frame.immutableRevision=UINT64_MAX;
    if(!device_)return;
    stats_={};
    for(auto& b:buffers_){b.vertices.destroy();b.indices.destroy();b.mapPixels.destroy();b.mapUploads.clear();b.mapSet=VK_NULL_HANDLE;b.count=0;b.indexed=false;}
    if(pipeline_)vkDestroyPipeline(device_,pipeline_,nullptr);
    if(compactPipeline_)vkDestroyPipeline(device_,compactPipeline_,nullptr);
    if(layout_)vkDestroyPipelineLayout(device_,layout_,nullptr);
    if(mapPool_)vkDestroyDescriptorPool(device_,mapPool_,nullptr);
    if(mapLayout_)vkDestroyDescriptorSetLayout(device_,mapLayout_,nullptr);
    mapPool_=VK_NULL_HANDLE;mapLayout_=VK_NULL_HANDLE;
    pipeline_=compactPipeline_=VK_NULL_HANDLE;layout_=VK_NULL_HANDLE;device_=VK_NULL_HANDLE;physical_=VK_NULL_HANDLE;
}
}
