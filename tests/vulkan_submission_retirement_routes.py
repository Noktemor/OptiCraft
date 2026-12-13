#!/usr/bin/env python3
"""Static contracts, runnable against the preceding archive."""
from pathlib import Path
import sys, zipfile
root=Path(__file__).resolve().parents[1]
z=zipfile.ZipFile(sys.argv[1]) if len(sys.argv)>1 else None
def read(p):
    try:return z.read('OptiCraft/'+p).decode() if z else (root/p).read_text()
    except (KeyError, FileNotFoundError):return ''
w=read('src/rendering/vulkan/worldgen/VulkanMaterialWorldgen.cpp')
h=read('src/rendering/vulkan/worldgen/VulkanMaterialWorldgen.h')
l=read('src/rendering/vulkan/core/VulkanSubmissionFence.h')
f=read('src/rendering/vulkan/core/VulkanFrameRuntime.cpp')
m=read('src/rendering/vulkan/core/VulkanGameMirror.cpp')
def between(s,a,b):
    i=s.find(a);j=s.find(b,i+len(a));return s[i:j] if i>=0 and j>=0 else ''
def order(s,*terms):
    i=-1
    for t in terms:
        i=s.find(t,i+1)
        if i<0:return False
    return True
submit=between(w,'VkResult VulkanMaterialWorldgen::submitWork','VkResult VulkanMaterialWorldgen::pumpBaseSubmission')
retire=between(w,'void VulkanMaterialWorldgen::retireSubmission','VulkanMaterialWorldgen::~VulkanMaterialWorldgen')
destructor=between(w,'VulkanMaterialWorldgen::~VulkanMaterialWorldgen','void VulkanMaterialWorldgen::initialize(')
resize=between(f,'void VulkanFrameRuntime::recreateSwapchain','bool VulkanFrameRuntime::frameSlotReady')
idle=between(f,'void VulkanFrameRuntime::waitForIdleForTeardown','void VulkanFrameRuntime::shutdown')
checks={
 'independent successful submission ledger':'VulkanSubmissionFence submissionFence_' in h,
 'successful queue submit recorded before return':order(submit,'vkQueueSubmit(','if(result==VK_SUCCESS)','submissionFence_.submitted(','return result;'),
 'no reset of pending fence':order(w,'VkResult VulkanMaterialWorldgen::resetFenceForSubmit','submissionFence_.pending()','vkResetFences('),
 'all reset routes centralized':w.count('vkResetFences(')==1 and w.count('resetFenceForSubmit()')==6,
 'new submit rejected while pending':order(submit,'submissionFence_.pending()','vkQueueSubmit('),
 'deadline based on each accepted submission':'submittedAt_ = now' in l and 'now - submittedAt_ >= activeDeadline' in l,
 'deadline does not release ownership':order(l,'if (retirementProved(result)) pending_ = false;','timedOut_ = true;','return VK_TIMEOUT;'),
 'poll checks driver status before applying deadline':order(w,'VkResult VulkanMaterialWorldgen::pollFence','vkGetFenceStatus(','VulkanSubmissionFence::Clock::now()'),
 'destructor joins recorder, then retires submission, then destroys':order(destructor,'baseRecording_.wait()','retireSubmission()','vkDestroyPipeline('),
 'retirement uses finite driver wait': 'VulkanSubmissionFence::retireSliceNs' in retire and 'UINT64_MAX' not in retire,
 'no fake loss used as retirement proof':'runtime_.deviceLost()' not in retire and 'submissionFence_.observe(result,now)' in retire,
 'village outputs gated on disabled state':w.count('if(disabled_||!submitted_)return SnapshotPoll::Failed;')>=3,
 'resize defers for rendering and presentation':order(f,'bool VulkanFrameRuntime::swapchainReadyForRecreation()','pollFrameFence(sync.completed)','if(status==VK_NOT_READY)return false;','pollPresentFence(i)','if(status==VK_NOT_READY)return false;') and order(resize,'if (!swapchainReadyForRecreation()) return;','if (!presentFences_) check(vkDeviceWaitIdle(device_)','destroySwapchain();'),
 'teardown checks actual device result':order(idle,'observeResult(vkDeviceWaitIdle(device_))','VulkanSubmissionFence::retirementProved(result)','std::this_thread::sleep_for'),
 'scene destruction after checked barrier':order(m,'void VulkanGameMirror::shutdown','runtime_.waitForIdleForTeardown()','scene_.shutdown()'),
 'world detach after checked barrier':order(m,'void VulkanGameMirror::detachWorld','runtime_.waitForIdleForTeardown()','scene_.detachWorldIdle('),
 'device destroy after checked barrier':order(f,'void VulkanFrameRuntime::shutdown','waitForIdleForTeardown()','destroyIdle();','void VulkanFrameRuntime::destroyIdle','destroySwapchain()','vkDestroyDevice(') and order(m,'void VulkanGameMirror::shutdown','runtime_.waitForIdleForTeardown()','scene_.shutdown()','runtime_.destroyIdle();'),
 'teardown also waits for real present fences':order(idle,'observeResult(vkDeviceWaitIdle(device_))','for(auto& sync:presentSync_)','while(sync.submission.pending())','vkWaitForFences','sync.submission.observe'),
 'unextended compatibility rule is isolated':f.count('vkDeviceWaitIdle(device_)')==2 and 'vkDeviceWaitIdle(resize compatibility)' in resize,

}
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
