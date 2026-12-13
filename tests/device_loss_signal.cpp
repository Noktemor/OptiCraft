// Ограниченный стенд: реальные тела проверок/submit/poll, подменены ответы Vulkan.
#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#include "rendering/vulkan/core/VulkanSubmissionFence.h"
#include <cstdio>
#include <atomic>
#include <thread>
#include <vector>
#include <iostream>
#include <stdexcept>
using namespace OptiCraft::Vulkan;
static VkResult fenceResult=VK_SUCCESS,submitResult=VK_SUCCESS;
static unsigned fenceCalls=0,submitCalls=0;
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkGetFenceStatus(VkDevice,VkFence){++fenceCalls;return fenceResult;}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkQueueSubmit(VkQueue,uint32_t,const VkSubmitInfo*,VkFence){++submitCalls;return submitResult;}
namespace OptiCraft::Vulkan {
// No real driver/handles in this test. Only the extracted production methods run.
VulkanFrameRuntime::~VulkanFrameRuntime()=default;
class VulkanMaterialWorldgen {
public:
    explicit VulkanMaterialWorldgen(VulkanFrameRuntime& r):runtime_(r){}
    VkResult pollFence() const noexcept;
    VkResult submitWork(VkQueue,uint32_t,const VkCommandBuffer*);
    void check(VkResult,const char*) const;
    VulkanFrameRuntime& runtime_;
    uint64_t workTimelineValue_=0;
    VkSemaphore workTimeline_=VK_NULL_HANDLE;
    VkFence fence_=VK_NULL_HANDLE;
    mutable VulkanSubmissionFence submissionFence_;
};
#include "device_loss_signal_body.inc"
}
static int n=0,ok=0;
void test(bool b,const char* m){++n;ok+=b;std::cout<<(b?"PASS ":"FAIL ")<<m<<'\n';}
template<class F> bool typed(F fn){try{fn();}catch(const VulkanDeviceLost&){return true;}catch(...){}return false;}
template<class Runtime> void testInjection(){
    if constexpr(requires(const Runtime& r){ r.injectDebugDeviceLoss(true,true,true); }) {
        Runtime a,b;
        test(!a.injectDebugDeviceLoss(false,true,true)&&!a.deviceLost(),"F9 opt-in required");
        test(!a.injectDebugDeviceLoss(true,false,true)&&!a.deviceLost(),"F9 requires loaded world");
        test(!a.injectDebugDeviceLoss(true,true,false)&&!a.deviceLost(),"F9 requires key edge");
        test(a.injectDebugDeviceLoss(true,true,true)&&a.deviceLost(),"F9 latches synthetic loss");
        test(typed([&]{a.frameSlotReady();}),"synthetic loss reaches production frame catch boundary");
        test(!a.injectDebugDeviceLoss(true,true,true)&&a.deviceLost(),"duplicate F9 does not report a second injection");
        test(!b.deviceLost(),"synthetic loss isolated to selected runtime");
        b.observeResult(VK_ERROR_DEVICE_LOST);
        test(!b.injectDebugDeviceLoss(true,true,true),"actual observed loss not mislabeled as injection");
    } else {
        for(const char* name:{"F9 opt-in required","F9 requires loaded world","F9 requires key edge","F9 latches synthetic loss","synthetic loss reaches production frame catch boundary","duplicate F9 does not report a second injection","synthetic loss isolated to selected runtime","actual observed loss not mislabeled as injection"})test(false,name);
    }
}
int main(){
    testInjection<VulkanFrameRuntime>();
    VulkanFrameRuntime a,b;
    VulkanMaterialWorldgen gen(a),other(a),unrelated(b);
    test(!a.deviceLost()&&!b.deviceLost(),"fresh devices independent");
    for(auto r:{VK_SUCCESS,VK_NOT_READY,VK_TIMEOUT,VK_ERROR_OUT_OF_HOST_MEMORY,VK_ERROR_OUT_OF_DATE_KHR}){
        test(a.observeResult(r)==r&&!a.deviceLost(),"nonloss result preserved");
    }
    fenceResult=VK_NOT_READY;
    test(gen.pollFence()==VK_NOT_READY&&!a.deviceLost(),"pending fence is not loss");
    fenceResult=VK_ERROR_DEVICE_LOST;
    test(gen.pollFence()==VK_ERROR_DEVICE_LOST&&a.deviceLost(),"compute fence marks shared device");
    fenceResult=VK_SUCCESS;auto calls=fenceCalls;
    test(other.pollFence()==VK_ERROR_DEVICE_LOST&&fenceCalls==calls,"other generator cannot poll dead device");
    test(typed([&]{a.frameSlotReady();}),"graphics readiness detects latched loss even without frame");
    test(a.observeResult(VK_SUCCESS)==VK_SUCCESS&&a.deviceLost(),"late success cannot erase loss");
    test(!b.deviceLost()&&unrelated.pollFence()==VK_SUCCESS,"different device remains usable");
    submitResult=VK_SUCCESS;calls=submitCalls;
    test(gen.submitWork(VK_NULL_HANDLE,0,nullptr)==VK_ERROR_DEVICE_LOST&&submitCalls==calls,"dead device submission rejected before driver");
    VulkanFrameRuntime c;VulkanMaterialWorldgen submit(c);
    submitResult=VK_ERROR_OUT_OF_HOST_MEMORY;
    test(submit.submitWork(VK_NULL_HANDLE,0,nullptr)==submitResult&&!c.deviceLost(),"ordinary submit failure not device loss");
    submitResult=VK_ERROR_DEVICE_LOST;
    test(submit.submitWork(VK_NULL_HANDLE,0,nullptr)==VK_ERROR_DEVICE_LOST&&c.deviceLost(),"compute submit marks shared device");
    test(typed([&]{c.frameSlotReady();}),"submit loss reaches frame boundary");
    VulkanFrameRuntime d;VulkanMaterialWorldgen check(d);
    test(typed([&]{check.check(VK_ERROR_DEVICE_LOST,"test");})&&d.deviceLost(),"checked compute operations latch before exception");
    VulkanFrameRuntime e;VulkanMaterialWorldgen benign(e);
    bool generic=false;try{benign.check(VK_ERROR_OUT_OF_HOST_MEMORY,"test");}catch(const std::runtime_error&){generic=true;}
    test(generic&&!e.deviceLost(),"generic exception does not latch");
    VulkanDeviceHealth health;
    std::thread t([&]{health.observe(VK_ERROR_DEVICE_LOST);});t.join();
    std::vector<std::thread> threads;
    for(int i=0;i<8;++i)threads.emplace_back([&]{for(int j=0;j<10000;++j)health.observe(VK_SUCCESS);});
    for(auto& th:threads)th.join();
    test(health.lost()&&typed([&]{health.requireAvailable();}),"80k successful calls on workers cannot erase loss");
    health.resetForNewDevice();test(!health.lost(),"explicit new-device initialization clears latch");
    std::cout<<"RESULT "<<ok<<'/'<<n<<'\n';return n!=ok;
}
