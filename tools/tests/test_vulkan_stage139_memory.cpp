#include "rendering/vulkan/core/VulkanAllocationLedger.h"
#include "rendering/vulkan/core/VulkanDeviceBuffer.h"
#include <cassert>
#include <iostream>
#include <thread>
#include <vector>
#include <atomic>
#include <utility>
using namespace OptiCraft::Vulkan;
namespace {
std::atomic<unsigned> live{0}; bool failAlloc=false,failBind=false,failMap=false;bool uma=false;
struct Buffer {VkDeviceSize size;};
struct Mem {std::vector<char> bytes;};
}
extern "C" {
void vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice,VkPhysicalDeviceMemoryProperties* p){
    p->memoryTypeCount=2;p->memoryHeapCount=uma?1:2;
    p->memoryHeaps[0]={1024ull<<20,VK_MEMORY_HEAP_DEVICE_LOCAL_BIT};p->memoryHeaps[1]={2048ull<<20,0};
    p->memoryTypes[0]={VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,0};
    p->memoryTypes[1]={VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT|(uma?VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT:0u),uma?0u:1u};
}
VkResult vkAllocateMemory(VkDevice,const VkMemoryAllocateInfo* i,const void*,VkDeviceMemory* m){
    if(failAlloc)return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    *m=new Mem{std::vector<char>(i->allocationSize)};++live;return VK_SUCCESS;
}
void vkFreeMemory(VkDevice,VkDeviceMemory m,const void*){delete static_cast<Mem*>(m);--live;}
VkResult vkCreateBuffer(VkDevice,const VkBufferCreateInfo* i,const void*,VkBuffer* b){*b=new Buffer{i->size};return VK_SUCCESS;}
void vkGetBufferMemoryRequirements(VkDevice,VkBuffer b,VkMemoryRequirements* r){r->size=(static_cast<Buffer*>(b)->size+63)&~63ull;r->alignment=64;r->memoryTypeBits=3;}
VkResult vkBindBufferMemory(VkDevice,VkBuffer,VkDeviceMemory,VkDeviceSize){return failBind?VK_ERROR_OUT_OF_DEVICE_MEMORY:VK_SUCCESS;}
VkResult vkMapMemory(VkDevice,VkDeviceMemory m,VkDeviceSize,VkDeviceSize,uint32_t,void** p){if(failMap)return VK_ERROR_OUT_OF_HOST_MEMORY;*p=static_cast<Mem*>(m)->bytes.data();return VK_SUCCESS;}
void vkUnmapMemory(VkDevice,VkDeviceMemory){}
void vkDestroyBuffer(VkDevice,VkBuffer b,const void*){delete static_cast<Buffer*>(b);}
void vkGetPhysicalDeviceProperties(VkPhysicalDevice,VkPhysicalDeviceProperties* p){p->limits.nonCoherentAtomSize=64;}
VkResult vkFlushMappedMemoryRanges(VkDevice,uint32_t,const VkMappedMemoryRange*){return VK_SUCCESS;}
VkResult vkInvalidateMappedMemoryRanges(VkDevice,uint32_t,const VkMappedMemoryRange*){return VK_SUCCESS;}
}
int main(){
    int a,b,c;VkDevice d=&a,other=&b;VkPhysicalDevice p=&c;
    auto create=[&](VulkanDeviceBuffer& buf,VkDevice dev,uint64_t n,bool host){buf.create(p,dev,n,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,host?VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT:VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);};
    {
        VulkanDeviceBuffer gpu,host,retired,second;
        create(gpu,d,65,false);create(host,d,1,true);create(second,other,1,false);
        auto s=trackedMemory(d);assert(s.total()==192&&s.local()==128&&s.allocations==2&&s.count==2);
        assert(trackedMemory(other).total()==64);
        retired=std::move(gpu);create(gpu,d,129,false);
        s=trackedMemory(d);assert(s.total()==384&&s.local()==320&&s.allocations==3);
        retired.destroy();assert(trackedMemory(d).total()==256);
        VkMemoryAllocateInfo image{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};image.allocationSize=512;image.memoryTypeIndex=0;
        VkDeviceMemory memory{};assert(allocateTrackedMemory(p,d,image,memory)==VK_SUCCESS);
        assert(trackedMemory(d).local()==704);freeTrackedMemory(d,memory);
        for(bool* failure:{&failAlloc,&failBind,&failMap}){
            *failure=true;VulkanDeviceBuffer failed;bool caught=false;
            try{create(failed,d,1,true);}catch(const VulkanBufferError&){caught=true;}
            *failure=false;assert(caught&&!failed&&trackedMemory(d).total()==256&&live==3);
        }
        gpu=std::move(host);assert(trackedMemory(d).total()==64&&trackedMemory(d).local()==0);
    }
    assert(!live&&trackedMemory(d).total()==0&&trackedMemory(other).total()==0);
    uma=true;
    {VulkanDeviceBuffer host,gpu;create(host,d,1,true);create(gpu,d,1,false);auto s=trackedMemory(d);assert(s.total()==128&&s.local()==128&&s.count==1);}
    uma=false;
    std::vector<std::thread> workers;
    for(int i=0;i<8;++i)workers.emplace_back([&]{for(int j=0;j<2000;++j){VulkanDeviceBuffer buf;create(buf,d,65,j%2);auto s=trackedMemory(d);assert(s.total()>=128);}});
    for(auto& t:workers)t.join();assert(!live&&!trackedMemory(d).allocations);
    DeviceMemoryUsage s{};s.count=2;s.heaps[0]={100,1000,100,true};s.heaps[1]={50,2000,50,false};
    const auto sample=s;std::array<uint64_t,16> budgets{900,1500},used{200,80};s.heaps[0].tracked=150;s.heaps[1].tracked=30;
    auto driver=withDriverBudget(s,sample,budgets,used);assert(driver.driverBudget&&driver.heaps[0].used==250&&driver.heaps[1].used==80&&driver.localBudget()==900);
    DeviceMemoryAdmission gate;assert(gate.allow(driver,20,10));driver.heaps[1].used=1310;assert(!gate.allow(driver,20,10)&&gate.pressure());
    driver.heaps[1].used=1280;assert(!gate.allow(driver,20,10));driver.heaps[1].used=1200;assert(gate.allow(driver,20,10));
    driver.heaps[0].used=driver.heaps[0].budget;assert(!gate.allow(driver,0,1));
    assert(!gate.allow(driver,UINT64_MAX,2));driver.heaps[0].used=100;assert(gate.allow(driver,0,1));
    std::cout<<"Stage139 memory ledger: 16000 concurrent allocation lifetimes, aligned bytes, retired and moved buffers, device isolation, UMA, image allocation, allocation/bind/map failure cleanup, driver growth and heap pressure PASS\n";
}
