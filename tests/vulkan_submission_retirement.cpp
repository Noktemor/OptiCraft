// Exercise extracted production methods against a deterministic fake driver.
// This is not a Vulkan hardware test and makes no real Vulkan calls.
#include "rendering/vulkan/core/VulkanFrameRuntime.h"
#include "rendering/vulkan/core/VulkanSubmissionFence.h"
#include <chrono>
#include <cstdio>
#include <iostream>
#include <thread>
#include <vector>
using namespace OptiCraft::Vulkan;
using namespace std::chrono_literals;
namespace {
VkResult submitResult=VK_SUCCESS, pollResult=VK_NOT_READY, resetResult=VK_SUCCESS;
std::vector<VkResult> waitResults, idleResults;
size_t waitCalls=0, idleCalls=0, submitCalls=0, resetCalls=0,pollCalls=0;
bool finiteWait=true;
int total=0, passed=0;
void test(bool ok,const char* name){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkQueueSubmit(VkQueue,uint32_t,const VkSubmitInfo*,VkFence){++submitCalls;return submitResult;}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkGetFenceStatus(VkDevice,VkFence){++pollCalls;return pollResult;}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkResetFences(VkDevice,uint32_t,const VkFence*){++resetCalls;return resetResult;}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkWaitForFences(VkDevice,uint32_t,const VkFence*,VkBool32,uint64_t ns){finiteWait&=ns==VulkanSubmissionFence::retireSliceNs;return waitResults.at(waitCalls++);}
extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkDeviceWaitIdle(VkDevice){return idleResults.at(idleCalls++);}
namespace OptiCraft::Vulkan {
VulkanFrameRuntime::~VulkanFrameRuntime()=default;
class VulkanMaterialWorldgen {
public:
    explicit VulkanMaterialWorldgen(VulkanFrameRuntime& r):runtime_(r){}
    VkResult pollFence() const noexcept;
    VkResult resetFenceForSubmit() noexcept;
    VkResult submitWork(VkQueue,uint32_t,const VkCommandBuffer*);
    void retireSubmission() noexcept;
    VulkanFrameRuntime& runtime_;
    mutable VulkanSubmissionFence submissionFence_;
    VkFence fence_=VK_NULL_HANDLE;
    VkSemaphore workTimeline_=VK_NULL_HANDLE;
    uint64_t workTimelineValue_=0;
};
#include "vulkan_submission_retirement_body.inc"
}
int main(){
    using Fence=VulkanSubmissionFence;
    const auto t=Fence::Clock::time_point{};
    Fence state;
    test(!state.pending(),"new fence is not submitted");
    state.submitted(t);
    test(state.pending()&&!state.timedOut(),"accepted submission owns resources");
    test(state.observe(VK_NOT_READY,t+9999ms)==VK_NOT_READY && state.pending(),"active deadline not early");
    test(state.observe(VK_NOT_READY,t+10s)==VK_TIMEOUT && state.pending() && state.timedOut(),"timeout rejects output but preserves lifetime");
    test(state.observe(VK_NOT_READY,t+11s)==VK_TIMEOUT && state.pending(),"repeated timeout preserves pending work");
    test(state.observe(VK_ERROR_OUT_OF_HOST_MEMORY,t+12s)==VK_ERROR_OUT_OF_HOST_MEMORY && state.pending(),"host OOM is not completion");
    test(state.observe(VK_ERROR_OUT_OF_DEVICE_MEMORY,t+12s)==VK_ERROR_OUT_OF_DEVICE_MEMORY && state.pending(),"device OOM is not completion");
    test(state.observe(VK_SUCCESS,t+13s)==VK_SUCCESS && !state.pending(),"actual late completion permits retirement");
    state.submitted(t+13s);
    test(!state.timedOut() && state.observe(VK_NOT_READY,t+14s)==VK_NOT_READY,"each submission has its own deadline");
    test(state.observe(VK_ERROR_DEVICE_LOST,t+14s)==VK_ERROR_DEVICE_LOST && !state.pending(),"actual lost permits retirement");
    state.submitted(t);test(state.observe(VK_SUCCESS,t+100s)==VK_SUCCESS&&!state.timedOut(),"completed fence wins even after delayed host poll");
    VulkanFrameRuntime r;VulkanMaterialWorldgen w(r);
    test(w.resetFenceForSubmit()==VK_SUCCESS&&resetCalls==1,"initial reset forwarded");
    resetResult=VK_ERROR_OUT_OF_HOST_MEMORY;
    test(w.resetFenceForSubmit()==resetResult&&!w.submissionFence_.pending(),"failed reset does not create pending work");
    submitResult=VK_ERROR_OUT_OF_HOST_MEMORY;
    test(w.submitWork(VK_NULL_HANDLE,0,nullptr)==submitResult&&!w.submissionFence_.pending(),"failed submit never creates ownership");
    submitResult=VK_SUCCESS;
    test(w.submitWork(VK_NULL_HANDLE,0,nullptr)==VK_SUCCESS&&w.submissionFence_.pending(),"real submit method sets independent ownership");
    auto calls=resetCalls;
    test(w.resetFenceForSubmit()==VK_NOT_READY&&resetCalls==calls,"cannot reset fence in use");
    calls=submitCalls;
    test(w.submitWork(VK_NULL_HANDLE,0,nullptr)==VK_NOT_READY&&submitCalls==calls,"cannot replace outstanding submit");
    w.submissionFence_.submitted(Fence::Clock::now()-11s);
    test(w.pollFence()==VK_TIMEOUT&&w.submissionFence_.pending()&&!r.deviceLost(),"real poll timeout is not device loss");
    // Debug loss has identical logical signal to real loss but cannot prove physical retirement.
    r.injectDebugDeviceLoss(true,true,true);calls=pollCalls;
    test(w.pollFence()==VK_ERROR_DEVICE_LOST&&pollCalls==calls&&w.submissionFence_.pending(),"synthetic loss retains outstanding lifetime");
    waitResults={VK_TIMEOUT,VK_ERROR_OUT_OF_HOST_MEMORY,VK_TIMEOUT,VK_SUCCESS};waitCalls=0;
    w.retireSubmission();
    test(waitCalls==4&&finiteWait&&!w.submissionFence_.pending(),"teardown retries timeout and OOM even after synthetic loss");
    w.retireSubmission();test(waitCalls==4,"no duplicate wait after confirmed retirement");
    VulkanFrameRuntime r2;VulkanMaterialWorldgen w2(r2);
    w2.submitWork(VK_NULL_HANDLE,0,nullptr);
    pollResult=VK_ERROR_DEVICE_LOST;
    test(w2.pollFence()==VK_ERROR_DEVICE_LOST&&r2.deviceLost()&&!w2.submissionFence_.pending(),"actual fence loss latched and retired");
    VulkanFrameRuntime r3;VulkanMaterialWorldgen w3(r3);
    w3.submitWork(VK_NULL_HANDLE,0,nullptr);waitResults={VK_TIMEOUT,VK_ERROR_DEVICE_LOST};waitCalls=0;
    w3.retireSubmission();test(waitCalls==2&&r3.deviceLost()&&!w3.submissionFence_.pending(),"actual loss during teardown latched");
    // Runtime uses a real non-null fake handle only in the extracted test.
    VulkanFrameRuntime r4; r4.testSetDevice(reinterpret_cast<VkDevice>(uintptr_t(1)));
    r4.injectDebugDeviceLoss(true,true,true);idleResults={VK_ERROR_OUT_OF_HOST_MEMORY,VK_ERROR_OUT_OF_DEVICE_MEMORY,VK_SUCCESS};idleCalls=0;
    r4.waitForIdleForTeardown();test(idleCalls==3,"device barrier retries errors despite synthetic loss");
    VulkanFrameRuntime r5;r5.testSetDevice(reinterpret_cast<VkDevice>(uintptr_t(1)));
    idleResults={VK_ERROR_DEVICE_LOST};idleCalls=0;r5.waitForIdleForTeardown();test(idleCalls==1&&r5.deviceLost(),"actual device idle loss authorizes teardown");
    VulkanFrameRuntime r6;idleCalls=0;r6.waitForIdleForTeardown();test(idleCalls==0,"empty runtime needs no idle call");
    // Repeated per-submit ownership transition (deterministic virtual clock).
    bool stress=true;
    for(int i=0;i<100000;++i){state.submitted(t);stress&=state.pending();state.observe(VK_TIMEOUT,t+11s);stress&=state.pending();state.observe(VK_SUCCESS,t+12s);stress&=!state.pending();}
    test(stress,"100000 timeout/retirement cycles");
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
}
