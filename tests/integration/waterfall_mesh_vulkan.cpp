// Standalone Vulkan compute integration smoke. Give the directory containing
// compiled voxel_misc_{count,emit}.comp.spv as the only argument.
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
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
int main(int argc,char** argv) try {
    require(argc==2||argc==3,"usage: waterfall_mesh_vulkan SPIRV_DIRECTORY [--baseline]");
    const bool baseline=argc==3;
    const uint32_t cap=baseline?65535u:57343u, packedCap=cap|(cap<<16u);
    Context context;context.init();
    using Quad=std::array<uint32_t,8>;
    constexpr uint32_t capacity=1024;
    std::vector<uint32_t> words(2*16384),meta(2*8192);
    auto liquid=[&](unsigned x,unsigned y,unsigned z,unsigned state,unsigned id=7u,unsigned page=0u){
        unsigned i=index(x,y,z);
        words[page*16384+i/2]|=id<<((i%2)*16);
        meta[page*8192+i/4]|=state<<((i%4)*8);
    };
    for(unsigned y=10;y<=13;++y)liquid(12,y,14,y==13?0:8);
    for(unsigned y=10;y<=12;++y)liquid(13,y,14,5);
    liquid(20,10,14,0); liquid(21,10,14,5);
    liquid(26,11,14,0,44); liquid(26,10,14,8,44); liquid(27,10,14,6,44);
    for(unsigned i=0;i<7;++i)liquid(10+i,9,19,i==0?8:i==6?4:0,182+i);
    liquid(9,9,19,0); liquid(10,10,19,8);
    liquid(24,10,14,0); liquid(25,10,14,0,5); // water against a solid bank
    liquid(25,9,9,0,182); liquid(27,9,9,0,186);
    liquid(22,9,9,8);
    liquid(20,12,14,0,44);
    liquid(25,10,4,0); liquid(25,11,4,128,1119);
    liquid(31,9,5,0); liquid(0,9,5,0,187,1);
    liquid(3,11,6,128,226); liquid(6,11,6,128,225); liquid(9,11,6,128,1119);
    liquid(13,11,6,128,1119); liquid(13,12,6,8); liquid(15,11,6,160,226);
    // Unknown -X edge: a two-block-deep source-water body must not create
    // a false curtain, while the known +X air edge remains a real face.
    for(unsigned y=10;y<=11;++y){
        liquid(0,y,25,0);liquid(1,y,25,0);
        liquid(31,y,25,0);liquid(30,y,25,0);
    }
    liquid(0,10,27,0);liquid(1,10,27,0); // thin sheet
    liquid(0,10,29,5);liquid(0,9,29,0);liquid(1,10,29,0); // flow
    liquid(0,10,31,8);liquid(0,9,31,0);liquid(1,10,31,0); // falling
    std::array<GpuMiscSlot,2> slots{};
    slots[0].source={0,0,0,capacity};slots[1].source={16384,8192,capacity,capacity};
    std::array<VulkanDeviceBuffer,11> alloc;
    GpuMiscBuffers buffers;
    buffers.byteSizes={words.size()*4,meta.size()*4,sizeof(slots),65536*16,33*256*8,4*8,8,2*capacity*sizeof(Quad),8,32,4};
    for(unsigned i=0;i<alloc.size();++i){
        alloc[i].create(context.physical,context.device,buffers.byteSizes[i],
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        buffers.buffers[i]=alloc[i].buffer();
        std::vector<char> zero(buffers.byteSizes[i]);alloc[i].write(0,zero.data(),zero.size());
    }
    const uint32_t liquidFlag=8;
    alloc[0].write(0,words.data(),words.size()*4);alloc[1].write(0,meta.data(),meta.size()*4);
    const std::array<uint32_t,2> jobs{{0,1}};
    alloc[8].write(0,jobs.data(),sizeof(jobs));
    const uint32_t opaqueFlag=33u;
    alloc[3].write(5*16+12,&opaqueFlag,4);
    const auto shape=[&](unsigned id,unsigned shapeId,unsigned first,unsigned boxes){
        const std::array<uint32_t,2> material{{shapeId,16}};
        alloc[3].write(id*16+8,material.data(),8);
        const std::array<uint32_t,2> range{{first,boxes}};
        alloc[4].write(shapeId*256*8,range.data(),8);
        if(shapeId==1){ // upper-slab entry
            const std::array<uint32_t,2> upper{{3,1}};
            alloc[4].write((shapeId*256+32)*8,upper.data(),8);
        }
    };
    const auto point=[](unsigned x,unsigned y,unsigned z){return x|(y<<7u)|(z<<14u);};
    const std::array<uint32_t,8> boxes{{0,point(64,32,64), point(0,32,0),point(64,64,32),
        point(24,0,24),point(40,64,40),point(0,32,0),point(64,64,64)}};
    alloc[5].write(0,boxes.data(),sizeof(boxes));
    shape(226,1,0,1);shape(225,2,0,2);shape(1119,6,2,1);
    alloc[3].write(7*16+12,&liquidFlag,4);alloc[3].write(44*16+12,&liquidFlag,4);
    const uint32_t floraFlag=4;
    for(unsigned i=182;i<=188;++i)alloc[3].write(i*16+12,&floraFlag,4);
    auto directory=std::filesystem::path(argv[1]);
    VulkanMiscMesher mesher;
    auto countCode=readSpv(directory/"voxel_misc_count.comp.spv");
    auto emitCode=readSpv(directory/"voxel_misc_emit.comp.spv");
    mesher.initialize(context.physical,context.device,buffers,countCode,emitCode);
    // Exercise both production resident-slot links and the legacy dense
    // direct-page fallback; each meshes the same two adjacent chunks.
    for(const bool indirect:{true,false}){
    slots[0].origin[3]=slots[1].origin[3]=indirect?32:0;
    slots[0].neighborBlocksA[1]=indirect?1:16384;
    slots[0].neighborMetaA[1]=indirect?1:8192;
    slots[1].neighborBlocksA[0]=slots[1].neighborMetaA[0]=0;
    alloc[2].write(0,slots.data(),sizeof(slots));
    context.run([&](VkCommandBuffer cmd){mesher.recordCount(cmd,2);});
    std::array<uint32_t,2> count{},emitted{};alloc[6].read(0,count.data(),sizeof(count));
    require(count[0]>0&&count[0]<=capacity&&count[1]>0&&count[1]<=capacity,"missing geometry or overflow");
    context.run([&](VkCommandBuffer cmd){mesher.recordEmit(cmd,2);});
    alloc[6].read(0,emitted.data(),sizeof(emitted));require(emitted==count,"count and emit disagree");
    std::vector<Quad> quads(count[0]);alloc[7].read(0,quads.data(),quads.size()*sizeof(Quad));
    for(unsigned i=0;i<7;++i){
        unsigned sprites=0,sides=0,inner=0;
        for(const auto& q:quads)if(q[2]==index(10+i,9,19)){
            const auto face=q[3]&7u;
            if(q[1]==182+i&&(face==6u||face==7u))++sprites;
            if(q[1]!=7u)continue;
            inner+=face==1u||(face==0u&&i<6u)||(face==2u&&i==0u);
            if(face==4u){
                ++sides;
                require(((q[3]>>11)&1u)==unsigned(i==0),"wrong falling plant flag");
                if(i==0)require(q[7]==0xffffffffu,"waterfall hole at plant");
                if(i==6)require((q[7]>>16)<65535u,"plant flow rendered as source");
            }
        }
        require(sprites==2&&sides==1&&!inner,"missing plant/water or interior wall");
    }
    std::cout<<"PASS Vulkan all seven flora and water materials, level, falling and internal culling\n";
    auto face=[&](unsigned x,unsigned y,unsigned f,unsigned z=14){
        auto it=std::find_if(quads.begin(),quads.end(),[&](const Quad& q){return q[2]==index(x,y,z)&&(q[3]&7u)==f&&(q[1]==7u||q[1]==44u);});
        require(it!=quads.end(),"expected face missing");return *it;
    };
    for(unsigned y=10;y<=12;++y){
        const auto water=face(12,y,4),lateral=face(13,y,4);
        require(water[7]==0xffffffffu,"waterfall gap");
        require(water[1]==7u&&((water[3]>>8u)&8u)!=0u,"missing falling water metadata");
        require(((lateral[3]>>8u)&8u)==0u,"lateral water tagged as falling");
    }
    require(((face(12,13,4)[3]>>8u)&8u)==0u,"source lip tagged as falling");
    auto a=face(20,10,2),b=face(21,10,2);
    require((a[6]>>16u)==(b[6]&65535u)&&(a[7]>>16u)==(b[7]&65535u)&&
            (a[6]&65535u)>(a[6]>>16u)&&(b[6]&65535u)>(b[6]>>16u),"broken shared edge or free slope");
    require(face(26,10,4)[1]==44u&&face(26,10,4)[7]==0xffffffffu,"lava gap or material lost");
    const auto bank=face(24,10,2);
    require(bank[6]==packedCap&&bank[7]==packedCap,"flat source against full-height bank");
    require(face(25,9,2,9)[7]==packedCap&&face(27,9,2,9)[7]==packedCap,"kelp/coral share free waterline");
    require(face(22,9,2,9)[7]==packedCap,"exposed falling lip");
    require(face(25,10,4,4)[7]==(baseline?packedCap:0xffffffffu),"plain water joins wet fence above");
    require(face(20,12,2)[7]==0xffffffffu,"lava surface unchanged");
    const auto seam=face(31,9,2,5);
    std::vector<Quad> right(count[1]);alloc[7].read(capacity*sizeof(Quad),right.data(),right.size()*sizeof(Quad));
    const auto rightTop=std::find_if(right.begin(),right.end(),[](const Quad& q){return q[1]==7u&&q[2]==index(0,9,5)&&(q[3]&7u)==2u;});
    require(seam[7]==packedCap&&rightTop!=right.end()&&(*rightTop)[7]==packedCap,"same height both sides of chunk boundary");
    for(const unsigned x:{3u,6u,9u,13u,15u}){
        const unsigned expected=x==15?32:x==13?unsigned(baseline?63:64):
            baseline?(x==9?63u:64u):56u;
        unsigned sides=0,tops=0;
        for(const auto& q:quads)if(q[2]==index(x,11,6)&&q[1]==7u&&(q[3]&7u)!=3u){
            const auto f=q[3]&7u;
            require(q[3]&(1u<<27u),"wet shape lost fixed-box tag");
            require(((q[5]>>7u)&127u)==expected,"wet shape clips at wrong height");
            sides+=f!=2u; tops+=f==2u;
        }
        require(sides>0&&(tops>0)==(x!=13&&x!=15),"wet shape incorrectly culled/exposed");
    }
    const auto hasFace=[&](unsigned x,unsigned y,unsigned z,unsigned f){
        return std::any_of(quads.begin(),quads.end(),[&](const Quad& q){
            return q[1]==7u&&q[2]==index(x,y,z)&&(q[3]&7u)==f;
        });
    };
    for(unsigned y=10;y<=11;++y){
        require(!hasFace(0,y,25,1),"false curtain against unknown page");
        require(hasFace(31,y,25,0),"known air shoreline suppressed");
    }
    require(hasFace(0,11,25,2),"source surface lost");
    require(hasFace(0,10,27,1),"thin water sheet hidden");
    require(hasFace(0,10,29,1),"flowing edge suppressed");
    require(hasFace(0,10,31,1),"falling edge suppressed");
    std::cout<<"PASS unknown source-water curtain suppressed; known shore, top, thin sheet and flow retained\n";
    std::cout << "PASS Vulkan " << (indirect?"resident-slot":"direct-page fallback") << " count/emit "
        << count[0]+count[1] << " quads, free U16=" << cap << ", joined shafts, waterlogged faces and shared banks/seams.\n";
    }
    return 0;
} catch(const std::exception& error){
    std::cerr<<error.what()<<"\n";return 1;
}
