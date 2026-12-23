#include "rendering/vulkan/core/VulkanGraphicsWorldExecutor.h"
#include "rendering/vulkan/meshing/MeshWorkBudget.h"
// Compiled together with the production FrameRuntime.cpp against a fake frame
// driver. The runner exposes private fields in a temporary copy of the header
// for fixture setup/inspection only. No physical Vulkan device is created.
#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <atomic>
#include <future>
#include "rendering/vulkan/core/VulkanAllocationLedger.h"
#include "rendering/vulkan/lighting/VoxelChannelPages.h"
using namespace OptiCraft::Vulkan;
namespace {
struct Driver {
    VkResult poll[4]{VK_SUCCESS,VK_SUCCESS,VK_SUCCESS,VK_SUCCESS};
    VkResult acquire=VK_SUCCESS,pool=VK_SUCCESS,begin=VK_SUCCESS,end=VK_SUCCESS,
        reset=VK_SUCCESS,submit=VK_SUCCESS,present=VK_SUCCESS;
    unsigned polls=0,acquires=0,resets=0,submits=0,presents=0;
    unsigned deviceIdle=0,presentWaits=0;
    bool presentHasFence=false;
    VkResult deviceIdleResult=VK_SUCCESS;
    std::vector<VkResult> waitResults;
} d;
int passed=0,total=0;
int mock_width=640,mock_height=480;
unsigned framebuffer_queries=0;
template<class Runtime> void sample_extent(Runtime& r,int w,int h){
    mock_width=w;mock_height=h;
    if constexpr(requires { r.setFramebufferSize(w,h); }) r.setFramebufferSize(w,h);
}
void test(bool ok,const char* label){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';}
template<class Fn> bool throws(Fn&& fn){try{fn();return false;}catch(const std::exception&){return true;}}
template<class H> H handle(uintptr_t i){return reinterpret_cast<H>(i);}
struct Fixture {
    VulkanFrameRuntime r;
    Fixture(){
        d={};r.window_=handle<GLFWwindow*>(1);r.device_=handle<VkDevice>(1);
        r.graphicsQueue_=handle<VkQueue>(1);r.swapchain_=handle<VkSwapchainKHR>(1);
        r.windowFbWidth_=640;r.windowFbHeight_=480;r.extent_={640,480};
        sample_extent(r,640,480);framebuffer_queries=0;
        r.images_={handle<VkImage>(1),handle<VkImage>(2)};
        r.framebuffers_={handle<VkFramebuffer>(1),handle<VkFramebuffer>(2)};
        r.presentReady_={handle<VkSemaphore>(5),handle<VkSemaphore>(6)};
        r.imageInFlight_.resize(2,VK_NULL_HANDLE);
        for(unsigned i=0;i<2;++i){auto& s=r.frames_[i];
            s.completed=handle<VkFence>(i+1);s.acquired=handle<VkSemaphore>(i+1);
            s.commandPool=handle<VkCommandPool>(i+1);s.commandBuffer=handle<VkCommandBuffer>(i+1);
        }
    }
    ~Fixture(){r.device_=VK_NULL_HANDLE;r.window_=nullptr;} // never destroy fake handles
    VulkanFrameRuntime::Frame record(){
        VulkanFrameRuntime::Frame f;
        if(!r.beginFrame(f))throw std::runtime_error("fixture failed to begin");
        r.beginColorPass(f,{0,0,0,1});r.endColorPass(f);return f;
    }
    bool rejectsRetry(){const auto before=d.polls;return throws([&]{r.frameSlotReady();}) && before==d.polls;}
};
}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkGetFenceStatus(VkDevice,VkFence f){++d.polls;return d.poll[reinterpret_cast<uintptr_t>(f)-1];}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkAcquireNextImageKHR(VkDevice,VkSwapchainKHR,uint64_t,VkSemaphore,VkFence,uint32_t* i){++d.acquires;*i=0;return d.acquire;}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkResetCommandPool(VkDevice,VkCommandPool,VkCommandPoolResetFlags){return d.pool;}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkBeginCommandBuffer(VkCommandBuffer,const VkCommandBufferBeginInfo*){return d.begin;}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkEndCommandBuffer(VkCommandBuffer){return d.end;}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkResetFences(VkDevice,uint32_t,const VkFence*){++d.resets;return d.reset;}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkQueueSubmit(VkQueue,uint32_t,const VkSubmitInfo*,VkFence){++d.submits;return d.submit;}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkQueuePresentKHR(VkQueue,const VkPresentInfoKHR* info){
    ++d.presents;
#if defined(VK_EXT_swapchain_maintenance1)
    if(info->pNext){
        const auto* f=static_cast<const VkSwapchainPresentFenceInfoEXT*>(info->pNext);
        d.presentHasFence=f->sType==VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_EXT &&
            f->swapchainCount==1 && f->pFences[0]!=VK_NULL_HANDLE;
    }
#endif
    return d.present;
}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkDeviceWaitIdle(VkDevice){++d.deviceIdle;return d.deviceIdleResult;}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkWaitForFences(VkDevice,uint32_t count,const VkFence*,VkBool32,uint64_t timeout){
    if(count!=1 || timeout!=VulkanSubmissionFence::retireSliceNs)throw std::runtime_error("wrong present fence wait");
    return d.waitResults.at(d.presentWaits++);
}
extern "C" VKAPI_ATTR void VKAPI_CALL vkCmdBeginRenderPass(VkCommandBuffer,const VkRenderPassBeginInfo*,VkSubpassContents){}
extern "C" VKAPI_ATTR void VKAPI_CALL vkCmdEndRenderPass(VkCommandBuffer){}
extern "C" void glfwGetFramebufferSize(GLFWwindow*,int* w,int* h){++framebuffer_queries;*w=mock_width;*h=mock_height;}
namespace {
std::atomic<unsigned> memory_calls{0}, free_calls{0};
std::atomic<uintptr_t> memory_handle{100};
std::atomic<VkResult> memory_result{VK_SUCCESS};
std::atomic<bool> block_alloc{false}, block_free{false};
std::promise<void> memory_entered, memory_continue;
std::shared_future<void> memory_gate;
void reset_memory_gate(){memory_entered=std::promise<void>{};memory_continue=std::promise<void>{};memory_gate=memory_continue.get_future().share();}
}
extern "C" VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice,VkPhysicalDeviceMemoryProperties* p){
    *p={};p->memoryTypeCount=2;p->memoryHeapCount=2;p->memoryTypes[0].heapIndex=0;p->memoryTypes[1].heapIndex=1;
    p->memoryHeaps[1].size=1024;p->memoryHeaps[1].flags=VK_MEMORY_HEAP_DEVICE_LOCAL_BIT;
    p->memoryHeaps[0].size=1024;p->memoryHeaps[0].flags=VK_MEMORY_HEAP_DEVICE_LOCAL_BIT;
}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkAllocateMemory(VkDevice,const VkMemoryAllocateInfo*,const VkAllocationCallbacks*,VkDeviceMemory* m){
    ++memory_calls;
    if(block_alloc.exchange(false)){memory_entered.set_value();memory_gate.wait();}
    const auto result=memory_result.load();
    if(result==VK_SUCCESS)*m=handle<VkDeviceMemory>(memory_handle.fetch_add(1));
    return result;
}
extern "C" VKAPI_ATTR void VKAPI_CALL vkFreeMemory(VkDevice,VkDeviceMemory,const VkAllocationCallbacks*){
    ++free_calls;
    if(block_free.exchange(false)){memory_entered.set_value();memory_gate.wait();}
}
static void memory_ledger_tests(){
    using namespace std::chrono_literals;
    VulkanAllocationLedger ledger;
    auto device=handle<VkDevice>(12);auto physical=handle<VkPhysicalDevice>(12);
    auto allocate=[&](uint64_t bytes,VkDeviceMemory& m){VkMemoryAllocateInfo i{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};i.allocationSize=bytes;return ledger.allocate(physical,device,i,m);};
    VkDeviceMemory a{},b{};
    test(allocate(700,a)==VK_SUCCESS&&ledger.snapshot(device).total()==700,"global ledger tracks allocation");
    auto calls=memory_calls.load();auto result=allocate(400,b);
    test(result==VK_ERROR_OUT_OF_DEVICE_MEMORY&&memory_calls==calls,"hard heap cap rejects before entering driver");
    if(b)ledger.free(device,b);ledger.free(device,a);a=b=VK_NULL_HANDLE;
    test(ledger.snapshot(device).total()==0,"all allocated bytes retired");
    memory_result=VK_ERROR_OUT_OF_DEVICE_MEMORY;
    test(allocate(700,a)==VK_ERROR_OUT_OF_DEVICE_MEMORY&&!a&&ledger.snapshot(device).total()==0,"failed driver allocation rolls back reservation");memory_result=VK_SUCCESS;
    reset_memory_gate();auto entered=memory_entered.get_future();block_alloc=true;
    auto pending=std::async(std::launch::async,[&]{return allocate(700,a);});entered.wait();
    test(ledger.snapshot(device).total()==700,"in-flight allocation charged immediately");
    calls=memory_calls.load();result=allocate(400,b);
    test(result==VK_ERROR_OUT_OF_DEVICE_MEMORY&&memory_calls==calls,"concurrent admission cannot overbook heap");
    memory_continue.set_value();test(pending.get()==VK_SUCCESS,"pending allocation completes");
    if(b)ledger.free(device,b);b=VK_NULL_HANDLE;
    reset_memory_gate();entered=memory_entered.get_future();block_free=true;
    auto retiring=std::async(std::launch::async,[&]{ledger.free(device,a);});entered.wait();
    const auto releases=free_calls.load();
    ledger.free(device,a);
    test(free_calls==releases,"duplicate concurrent retirement never calls driver twice");
    auto read=std::async(std::launch::async,[&]{return ledger.snapshot(device).total();});
    const bool ready=read.wait_for(200ms)==std::future_status::ready;
    const auto during=ready?read.get():0;
    test(ready,"snapshot does not wait on stalled driver free");
    test(ready&&during==700,"retiring allocation charged until driver returns");
    // The old implementation holds the ledger mutex while free is blocked.
    // Run admission asynchronously so the same regression cannot hang on it.
    calls=memory_calls.load();auto admit=std::async(std::launch::async,[&]{return allocate(400,b);});
    const bool admission_ready=admit.wait_for(200ms)==std::future_status::ready;
    bool rejected=false;if(admission_ready)rejected=admit.get()==VK_ERROR_OUT_OF_DEVICE_MEMORY&&memory_calls==calls;
    test(admission_ready&&rejected,"retiring allocation prevents overbooking without blocking");
    memory_continue.set_value();retiring.get();if(!ready)(void)read.get();if(!admission_ready)(void)admit.get();
    if(b)ledger.free(device,b);a=b=VK_NULL_HANDLE;
    test(ledger.snapshot(device).total()==0,"retirement releases budget only after free");
    test(allocate(1024,a)==VK_SUCCESS&&ledger.snapshot(device).total()==1024,"released budget reusable");ledger.free(device,a);
    test(ledger.snapshot(device).allocations==0,"no outstanding allocation records");
    auto releases_after=free_calls.load();ledger.free(device,a);
    test(free_calls==releases_after,"retired handle cannot be freed again");
    test(allocate(64,a)==VK_SUCCESS,"test allocation for wrong device");
    releases_after=free_calls.load();ledger.free(handle<VkDevice>(99),a);
    test(free_calls==releases_after&&ledger.snapshot(device).total()==64,"wrong device cannot free another device allocation");
    ledger.free(device,a);releases_after=free_calls.load();ledger.free(device,VK_NULL_HANDLE);
    test(free_calls==releases_after,"null memory does not call driver");
}
// Use the same driver fixture with the previous ledger (which has no soft
// budget argument) or the new budget-aware allocation path.
template<class Ledger>
static VkResult optional_allocate(Ledger& ledger,VkPhysicalDevice p,VkDevice d,const VkMemoryAllocateInfo& i,VkDeviceMemory& m,const DeviceMemoryUsage* budget){
    if constexpr(requires{ledger.allocate(p,d,i,m,budget);})return ledger.allocate(p,d,i,m,budget);
    else return ledger.allocate(p,d,i,m);
}
static void optional_memory_budget_tests(){
    VulkanAllocationLedger ledger;auto device=handle<VkDevice>(15);auto physical=handle<VkPhysicalDevice>(15);
    DeviceMemoryUsage budget{};budget.count=2;budget.driverBudget=true;
    budget.heaps[0]={0,1024,700,true};budget.heaps[1]={0,1024,100,true};
    auto allocate=[&](uint64_t n,uint32_t heap,VkDeviceMemory& m,const DeviceMemoryUsage* sample){VkMemoryAllocateInfo i{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};i.allocationSize=n;i.memoryTypeIndex=heap;return optional_allocate(ledger,physical,device,i,m,sample);};
    VkDeviceMemory a{},b{};auto calls=memory_calls.load();
    auto r=allocate(200,0,a,&budget);test(r==VK_ERROR_OUT_OF_DEVICE_MEMORY&&memory_calls==calls,"optional allocation refuses driver-budget pressure before allocating memory");if(a)ledger.free(device,a);a={};
    test(allocate(200,1,a,&budget)==VK_SUCCESS,"selected heap with headroom admits growth");if(a)ledger.free(device,a);a={};
    test(allocate(200,0,a,nullptr)==VK_SUCCESS,"essential allocation keeps hard-cap route");if(a)ledger.free(device,a);a={};
    test(allocate(120,0,a,&budget)==VK_SUCCESS,"smaller growth fits sample");calls=memory_calls.load();r=allocate(100,0,b,&budget);
    test(r==VK_ERROR_OUT_OF_DEVICE_MEMORY&&memory_calls==calls,"multiple same-sample growths charged cumulatively");if(b)ledger.free(device,b);b={};if(a)ledger.free(device,a);a={};
    reset_memory_gate();auto entered=memory_entered.get_future();block_alloc=true;auto pending=std::async(std::launch::async,[&]{return allocate(120,0,a,&budget);});entered.wait();calls=memory_calls.load();r=allocate(100,0,b,&budget);
    test(r==VK_ERROR_OUT_OF_DEVICE_MEMORY&&memory_calls==calls,"pending driver allocation consumes optional budget before completion");memory_continue.set_value();test(pending.get()==VK_SUCCESS,"admitted driver operation completes");if(a)ledger.free(device,a);a={};if(b)ledger.free(device,b);b={};
    budget.heaps[0].used=UINT64_MAX-10;calls=memory_calls.load();r=allocate(1,0,a,&budget);test(r==VK_ERROR_OUT_OF_DEVICE_MEMORY&&memory_calls==calls,"invalid huge usage saturates safely");if(a)ledger.free(device,a);a={};
    budget.heaps[0].used=100;test(allocate(200,0,a,&budget)==VK_SUCCESS,"new sample permits growth after recovery");if(a)ledger.free(device,a);
    test(ledger.snapshot(device).total()==0,"optional growth leaves no reservation leaks");
}
// Same assertions against old and new headers: baseline uses the previous
// ordinary optional allocation and delayed half-size trim policy.
template<class Ledger> static VkResult reclaim_allocate(Ledger& l,VkPhysicalDevice p,VkDevice d,const VkMemoryAllocateInfo& i,VkDeviceMemory& m,const DeviceMemoryUsage* b){
    if constexpr(requires{l.allocate(p,d,i,m,b,true);})return l.allocate(p,d,i,m,b,true);
    else return l.allocate(p,d,i,m,nullptr);
}
template<class Pages> static uint32_t trim_target(uint32_t c,uint32_t f,uint32_t d,uint32_t e,bool pressure){
    if constexpr(requires{Pages::trimTarget(c,f,d,e,pressure);})return Pages::trimTarget(c,f,d,e,pressure);
    else {if(c<=f||d>c/4)return c;const auto t=std::max({f,c/2,e});return t<c&&t<=c-c/4?t:c;}
}
static void reclamation_tests(){
    VulkanAllocationLedger ledger;auto device=handle<VkDevice>(16);auto physical=handle<VkPhysicalDevice>(16);
    DeviceMemoryUsage budget{};budget.count=2;budget.driverBudget=true;
    budget.heaps[0]={0,1024,900,true};budget.heaps[1]={0,1024,100,true};
    auto alloc=[&](uint64_t n,uint32_t heap,VkDeviceMemory& m,bool reclaim){VkMemoryAllocateInfo i{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};i.allocationSize=n;i.memoryTypeIndex=heap;return reclaim?reclaim_allocate(ledger,physical,device,i,m,&budget):optional_allocate(ledger,physical,device,i,m,&budget);};
    VkDeviceMemory a{},b{};auto calls=memory_calls.load();
    test(alloc(100,0,a,false)==VK_ERROR_OUT_OF_DEVICE_MEMORY&&memory_calls==calls,"normal growth cannot use reserve");if(a)ledger.free(device,a);a={};
    test(alloc(100,0,a,true)==VK_SUCCESS,"reclaim can temporarily use reserve");calls=memory_calls.load();
    test(alloc(25,0,b,true)==VK_ERROR_OUT_OF_DEVICE_MEMORY&&memory_calls==calls,"reclaim counts temporary source and concurrent growth");if(b)ledger.free(device,b);b={};if(a)ledger.free(device,a);a={};
    calls=memory_calls.load();test(alloc(125,0,a,true)==VK_ERROR_OUT_OF_DEVICE_MEMORY&&memory_calls==calls,"reclaim does not exceed driver hard budget");if(a)ledger.free(device,a);a={};
    test(alloc(125,1,a,true)==VK_SUCCESS,"reclaim evaluates actual selected heap");if(a)ledger.free(device,a);a={};
    memory_result=VK_ERROR_OUT_OF_DEVICE_MEMORY;test(alloc(100,0,a,true)==VK_ERROR_OUT_OF_DEVICE_MEMORY&&ledger.snapshot(device).total()==0,"failed reclaim leaves no reserved bytes");memory_result=VK_SUCCESS;
    test(trim_target<VoxelChannelPages>(1024,64,32,64,true)==64,"pressure trims directly to safe extent");
    test(trim_target<VoxelChannelPages>(1024,64,400,400,true)==400,"pressure can reclaim above ordinary occupancy threshold");
    test(trim_target<VoxelChannelPages>(1024,64,32,64,false)==512,"ordinary trim retains half capacity");
    test(trim_target<VoxelChannelPages>(1024,64,32,1000,true)==1024,"high live page prevents unhelpful migration");
    VoxelChannelPages pages;pages.reset(1024,16384,1024);
    for(unsigned i=0;i<400;++i)pages.set(i,false,0);
    const auto target=trim_target<VoxelChannelPages>(pages.capacity(),64,pages.densePages(),pages.usedExtent(),true);
    pages.shrink(target);bool preserved=true;for(unsigned i=0;i<400;++i)preserved&=pages.at(i).value==i*16384u;
    test(preserved&&pages.densePages()==400&&pages.capacity()==400,"trim preserves all live page offsets and dense ownership");
    pages.release(399);pages.grow(std::max(512u,pages.capacity()));auto entry=pages.set(700,false,0);
    test(entry.active&&!entry.uniform&&entry.value/16384u<pages.capacity(),"regrowth after trim remains usable");
    std::cout<<"PRESSURE trim 1024 -> "<<trim_target<VoxelChannelPages>(1024,64,32,64,true)<<" pages\n";
}
template<class Budget> static void frame_sample(Budget& b,double ms){if constexpr(requires{b.observeFrame(ms);})b.observeFrame(ms);}
template<class Budget> static uint32_t transfer_limit(Budget& b,uint32_t cap){if constexpr(requires{b.transferLimit(cap);})return b.transferLimit(cap);else return cap;}
template<class Budget> static void refinement_budget_tests(){
    if constexpr(requires(Budget b){b.refinementBudget();}){
        Budget refine;refine.reset(8,64);
        test(refine.refinementBudget()==24,"refinement has bounded initial burst");
        for(int i=0;i<4;++i)refine.observeFrame(60.0);
        refine.sample(2.0,12,true);refine.sample(1.5,12,false);
        test(refine.budget()<=2&&refine.refinementBudget()>=35&&refine.refinementBudget()<=36,"device-cost refinement independent of unrelated frame pressure");
        refine.sample(12.0,12,true);
        test(refine.refinementBudget()==6&&refine.budget()<=2,"slow count reduces refinement immediately");
        refine.sample(.1,256,true);
        test(refine.refinementBudget()<=64,"refinement stays within configured ceiling");
    }
}
static void frame_budget_tests(){
    refinement_budget_tests<MeshWorkBudget>();
    MeshWorkBudget b;b.reset(16,32);
    test(b.budget()==16&&transfer_limit(b,8)==8,"healthy GPU frame keeps original work budget");
    frame_sample(b,24);test(b.budget()==16,"single slow GPU frame does not throttle");
    frame_sample(b,24);test(b.budget()==8&&transfer_limit(b,8)==4,"sustained GPU overload halves mesh and transfer cap");
    frame_sample(b,24);frame_sample(b,24);test(b.budget()==4&&transfer_limit(b,8)==2,"critical GPU overload quarters both caps");
    std::cout<<"GPU pressure mesh="<<b.budget()<<" upload="<<transfer_limit(b,8)<<'\n';
    test(transfer_limit(b,1)==1&&transfer_limit(b,0)==0,"indivisible transfers preserve progress and zero config");
    for(int i=0;i<7;++i)frame_sample(b,10);test(b.budget()==4,"fast streak must be sustained");
    frame_sample(b,10);test(b.budget()==8,"frame pressure recovers gradually");
    for(int i=0;i<8;++i)frame_sample(b,10);test(b.budget()==16&&transfer_limit(b,8)==8,"normal frame fully recovers");
    b.reset(1,1);for(int i=0;i<4;++i)frame_sample(b,40);test(b.budget()==1,"minimum mesh progress remains enabled");
    b.reset(16,32);
    b.observeTransferCpu(2.2,8);
    test(b.transferLimit(8)==4&&b.budget()==16,"CPU stream pressure caps transfers but not mesh work");
    b.observeTransferCpu(2.2,4);b.observeTransferCpu(2.2,2);
    test(b.transferLimit(8)==1,"slow transfers leave forward progress");
    for(int i=0;i<30;++i)b.observeTransferCpu(0.1,0);
    test(b.transferLimit(8)==1,"empty frames do not hide costly transfers");
    for(int i=0;i<18;++i)b.observeTransferCpu(0.4,1);
    test(b.transferLimit(8)==8,"sustained fast transfers restore throughput");

}
#if defined(FRAME_PRESENT_RETIREMENT) && defined(VK_EXT_swapchain_maintenance1)
static void present_retirement_tests(){
    const auto configure=[](Fixture& x){
        x.r.presentFences_=true;
        x.r.presentSync_.resize(2);
        x.r.presentSync_[0].fence=handle<VkFence>(3);
        x.r.presentSync_[1].fence=handle<VkFence>(4);
    };
    {
        Fixture x;configure(x);
        auto f=x.record();x.r.endFrame(f);
        test(d.presentHasFence && x.r.presentSync_[0].submission.pending(),"present attaches a tracked WSI fence");
        d.poll[2]=VK_NOT_READY;
        sample_extent(x.r,900,640);
        VulkanFrameRuntime::Frame next;
        test(!x.r.beginFrame(next) && !d.deviceIdle && x.r.swapchain_,"resize retains old swapchain while present fence is pending");
        d.poll[2]=VK_SUCCESS;
        test(x.r.swapchainReadyForRecreation() && !d.deviceIdle,"present fence completion authorizes a resize without device idle");
    }
    {
        Fixture x;configure(x);
        auto f=x.record();x.r.endFrame(f);
        d.poll[2]=VK_NOT_READY;
        VulkanFrameRuntime::Frame next;
        test(!x.r.beginFrame(next) && x.r.acquiredImage_==0 && d.acquires==2,
             "same image acquired before present fence signal is kept but not reused");
        d.poll[2]=VK_SUCCESS;
        test(x.r.frameSlotReady() && x.r.beginFrame(next) && d.acquires==2,
             "image resumes without reacquiring or recycling a pending semaphore");
    }
    {
        Fixture x;configure(x);d.present=VK_ERROR_OUT_OF_DATE_KHR;
        auto f=x.record();x.r.endFrame(f);
        test(x.r.recreateRequested_ && x.r.presentSync_[0].submission.pending(),
             "WSI out-of-date rejection still tracks its queued waits");
        d.waitResults={VK_TIMEOUT,VK_SUCCESS};
        x.r.waitForIdleForTeardown();
        test(d.deviceIdle==1 && d.presentWaits==2 && !x.r.presentSync_[0].submission.pending(),
             "teardown waits for presentation even after actual device idle returned success");
    }
    {
        Fixture x;configure(x);d.present=VK_ERROR_OUT_OF_HOST_MEMORY;
        auto f=x.record();
        test(throws([&]{x.r.endFrame(f);}) && !x.r.presentSync_[0].submission.pending(),
             "failed present allocation does not create an unsignaled phantom fence");
    }
    {
        Fixture x;configure(x);auto f=x.record();x.r.endFrame(f);
        d.deviceIdleResult=VK_ERROR_DEVICE_LOST;
        x.r.waitForIdleForTeardown();
        test(d.deviceIdle==1 && !d.presentWaits,"actual device loss retires without waiting on dead WSI");
    }
    {
        Fixture x;configure(x);auto f=x.record();x.r.endFrame(f);
        x.r.injectDebugDeviceLoss(true,true,true);
        d.waitResults={VK_SUCCESS};
        x.r.waitForIdleForTeardown();
        test(d.presentWaits==1,"synthetic loss does not authorize freeing pending WSI resources");
    }
}
#endif

int main(){
#if defined(FRAME_PRESENT_RETIREMENT) && defined(VK_EXT_swapchain_maintenance1)
    present_retirement_tests();
#endif
    {Fixture x;auto f=x.record();x.r.endFrame(f);test(d.submits==1 && d.presents==1 && x.r.framesPresented()==1 && x.r.frameSlot_==1 && !x.r.frameOpen_,"normal submit/present advances exactly once");}
    {Fixture x;d.poll[0]=VK_NOT_READY;test(!x.r.frameSlotReady(),"ordinary unsignalled fence is not fatal");d.poll[0]=VK_SUCCESS;test(x.r.frameSlotReady(),"ordinary fence can become ready");}
#ifdef FRAME_EARLY_READBACK
    {Fixture x;auto f=x.record();x.r.endFrame(f);auto next=x.record();
        x.r.frames_[0].submission.submitted(VulkanSubmissionFence::Clock::now());
        d.poll[0]=VK_NOT_READY;const auto before=d.polls;
        const auto reset=d.resets, submits=d.submits;
        test(x.r.completedFrameSlots(next,1)==2 && d.polls==before+1 &&
             d.resets==reset && d.submits==submits && x.r.frames_[0].submission.pending(),
             "early poll does not wait or retire an unsignalled producer");
        d.poll[0]=VK_SUCCESS;
        test(x.r.completedFrameSlots(next,1)==3 && !x.r.frames_[0].submission.pending()&&d.resets==reset,
             "early poll signals readback only after driver fence success");
        const auto after=d.polls;
        test(x.r.completedFrameSlots(next,0)==2 && d.polls==after,
             "unrequested slots are not polled");}
    {Fixture x;auto f=x.record();x.r.endFrame(f);auto next=x.record();
        d.poll[0]=VK_ERROR_DEVICE_LOST;
        test(throws([&]{x.r.completedFrameSlots(next,1);})&&x.r.deviceLost(),
             "early poll device loss does not authorize readback");}
    {Fixture x;VulkanFrameRuntime::Frame f;test(throws([&]{x.r.completedFrameSlots(f,1);})&&d.polls==0,
             "early poll requires actual open owner frame");}
#endif
    {Fixture x;d.acquire=VK_TIMEOUT;VulkanFrameRuntime::Frame f;test(!x.r.beginFrame(f)&&!x.r.frameOpen_,"acquire timeout is retryable");d.acquire=VK_SUCCESS;test(x.r.beginFrame(f),"retry acquisition succeeds");}
    for(int phase=0;phase<3;++phase){Fixture x;auto f=x.record();
        if(phase==0)d.end=VK_ERROR_OUT_OF_HOST_MEMORY;
        if(phase==1)d.reset=VK_ERROR_OUT_OF_HOST_MEMORY;
        if(phase==2)d.submit=VK_ERROR_OUT_OF_DEVICE_MEMORY;
        const bool fail=throws([&]{x.r.endFrame(f);});
        test(fail && d.presents==0 && x.r.framesPresented()==0 && d.submits==unsigned(phase==2),"failed pre-submit step never presents");
        test(x.rejectsRetry(),"failed pre-submit step rejects backend reuse without polling");
    }
    for(int phase=0;phase<3;++phase){Fixture x;VulkanFrameRuntime::Frame f;
        if(phase==0)d.acquire=VK_ERROR_OUT_OF_HOST_MEMORY;
        if(phase==1)d.pool=VK_ERROR_OUT_OF_HOST_MEMORY;
        if(phase==2)d.begin=VK_ERROR_OUT_OF_HOST_MEMORY;
        test(throws([&]{x.r.beginFrame(f);}) && x.rejectsRetry(),"failed acquire/record preparation poisons backend");
    }
    {Fixture x;auto f=x.record();d.present=VK_ERROR_SURFACE_LOST_KHR;
        test(throws([&]{x.r.endFrame(f);}) && d.submits==1 && d.presents==1 && x.r.imageInFlight_[0]==x.r.frames_[0].completed,"present failure retains submitted image ownership");
        test(!x.r.frameOpen_ && x.r.frameSlot_==1 && x.r.acquiredImage_==UINT32_MAX,"submit committed before failed presentation");
        test(x.rejectsRetry(),"failed presentation rejects backend reuse");}
    {Fixture x;auto f=x.record();d.present=VK_ERROR_OUT_OF_DATE_KHR;x.r.endFrame(f);
        test(x.r.recreateRequested_ && !x.r.frameOpen_ && x.r.frameSlot_==1 && x.r.framesPresented()==0,"out-of-date presentation is normal resize path");}
    {Fixture x;auto f=x.record();d.present=VK_SUBOPTIMAL_KHR;x.r.endFrame(f);
        test(x.r.recreateRequested_ && x.r.framesPresented()==1 && x.r.frameSlot_==1,"suboptimal present counts a frame and requests resize");}
    {Fixture x;d.poll[0]=VK_ERROR_OUT_OF_HOST_MEMORY;
        test(throws([&]{x.r.frameSlotReady();}) && x.rejectsRetry(),"fence query failure cannot re-enter backend");}
#ifdef FRAME_WATCHDOG
    // Time injection applies only to the new independent submission ledger.
    {Fixture x;auto f=x.record();x.r.endFrame(f);auto& ledger=x.r.frames_[0].submission;
        test(ledger.pending(),"successful submit owns lifetime");
        x.r.frameSlot_=0;d.poll[0]=VK_NOT_READY;
        ledger.submitted(VulkanSubmissionFence::Clock::now()-std::chrono::seconds(11));
        test(throws([&]{x.r.frameSlotReady();}) && ledger.pending() && ledger.timedOut() && !x.r.deviceLost(),"expired frame triggers fallback without pretending retirement or loss");
        test(x.rejectsRetry(),"expired frame blocks reuse");}
    {Fixture x;auto f=x.record();d.submit=VK_ERROR_OUT_OF_DEVICE_MEMORY;
        throws([&]{x.r.endFrame(f);});test(!x.r.frames_[0].submission.pending(),"failed submit never starts lifetime watchdog");}
    {Fixture x;auto f=x.record();d.present=VK_ERROR_SURFACE_LOST_KHR;
        throws([&]{x.r.endFrame(f);});test(x.r.frames_[0].submission.pending(),"failed present cannot retire successful submit");}
    {Fixture x;auto f=x.record();x.r.endFrame(f);d.poll[0]=VK_NOT_READY;
        x.r.frames_[0].submission.submitted(VulkanSubmissionFence::Clock::now()-std::chrono::seconds(11));
        x.r.acquiredImage_=0;test(throws([&]{x.r.frameSlotReady();}) && x.r.frames_[0].submission.pending(),"watchdog checks previous image fence too");}
    {Fixture x;auto f=x.record();x.r.endFrame(f);d.poll[0]=VK_NOT_READY;
        x.r.frames_[0].submission.submitted(VulkanSubmissionFence::Clock::now()-std::chrono::seconds(11));
        x.r.recreateRequested_=true;VulkanFrameRuntime::Frame next;
        test(throws([&]{x.r.beginFrame(next);}) && x.r.frames_[0].submission.pending(),"resize checks pending frame deadline before idle wait");}
    {Fixture x;auto f=x.record();x.r.endFrame(f);auto& ledger=x.r.frames_[0].submission;
        x.r.frameSlot_=0;test(x.r.frameSlotReady() && !ledger.pending(),"confirmed fence completion retires ledger");}
    {Fixture x;auto f=x.record();x.r.endFrame(f);x.r.injectDebugDeviceLoss(true,true,true);
        const auto before=d.polls;test(throws([&]{x.r.frameSlotReady();}) && d.polls==before && x.r.frames_[0].submission.pending(),"synthetic loss cannot authorize retirement");}
    {Fixture x;auto f=x.record();x.r.markFrameFailed();test(x.rejectsRetry()&&throws([&]{x.r.endFrame(f);})&&d.submits==0,"scene recording exception blocks submit and reuse");}
#endif
    // Identical tests on old and new runtime. The old runtime consults GLFW;
    // the new one only consumes a value supplied by the window owner.
    {Fixture x;for(unsigned n=0;n<1000;++n){auto f=x.record();x.r.endFrame(f);}
        std::cout<<"FRAMEBUFFER_QUERIES "<<framebuffer_queries<<'\n';
        test(framebuffer_queries==0 && d.submits==1000 && d.presents==1000,"1000 graphics frames require no GLFW framebuffer queries");}
    {Fixture x;sample_extent(x.r,0,0);VulkanFrameRuntime::Frame f;
        test(!x.r.beginFrame(f)&&d.acquires==0&&d.submits==0,"minimized snapshot prevents acquisition");
        sample_extent(x.r,640,480);test(x.r.beginFrame(f)&&d.acquires==1,"restored snapshot resumes acquisition");}
    {Fixture x;sample_extent(x.r,800,600);d.poll[0]=VK_NOT_READY;VulkanFrameRuntime::Frame f;
        test(!x.r.beginFrame(f)&&d.acquires==0,"resize defers until outstanding fence completes");
        sample_extent(x.r,640,480);d.poll[0]=VK_SUCCESS;
        test(x.r.beginFrame(f)&&d.acquires==1,"resize cancelled by latest valid dimensions");}
    {Fixture x;OptiCraft::Vulkan::VulkanFrameSubmissionWorker worker;
        for(unsigned n=0;n<1000;++n)worker.execute([&]{auto f=x.record();x.r.endFrame(f);},[]{});
        test(framebuffer_queries==0 && d.submits==1000 && d.presents==1000 && x.r.framesPresented()==1000,
             "1000 production frame runtime submissions on borrowed worker");
        d.submit=VK_ERROR_OUT_OF_DEVICE_MEMORY;
        test(throws([&]{worker.execute([&]{auto f=x.record();x.r.endFrame(f);},[]{});}) && x.rejectsRetry(),
             "failed worker submission returns poisoned backend to owner without retry");}
    memory_ledger_tests();
    optional_memory_budget_tests();
    frame_budget_tests();
    reclamation_tests();
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
}
