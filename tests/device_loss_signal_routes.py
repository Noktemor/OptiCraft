#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Static contracts for the new shared loss signal, usable against older archives."""
import argparse, zipfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--archive',type=Path);a=p.parse_args()
root=Path(__file__).resolve().parents[1]
archive=zipfile.ZipFile(a.archive) if a.archive else None
def read(p):
 return archive.read('OptiCraft/'+p).decode() if archive else (root/p).read_text()
f=read('src/rendering/vulkan/core/VulkanFrameRuntime.cpp');w=read('src/rendering/vulkan/worldgen/VulkanMaterialWorldgen.cpp');g=read_game_sources(Path(__file__).resolve().parents[1], archive);h=read('src/rendering/vulkan/core/VulkanDeviceLost.h')
def ordered(s,*keys):
 i=-1
 for k in keys:
  i=s.find(k,i+1)
  if i<0:return False
 return True
def frame_guard(s,*keys):
 return ordered(s,keys[0],'requireDeviceAvailable();',keys[1]) or (ordered(s,'void VulkanFrameRuntime::requireFrameAvailable()','requireDeviceAvailable();','if (frameFailed_)') and ordered(s,keys[0],'requireFrameAvailable();',keys[1]))
checks={
 'sticky atomic signal': 'std::atomic<bool> lost_' in h and 'memory_order_release' in h and 'memory_order_acquire' in h,
 'frame result recorded before throw':ordered(f,'void VulkanFrameRuntime::check(','observeResult(result)','throwIfDeviceLost(result)'),
 'frame readiness checks loss before early return':frame_guard(f,'bool VulkanFrameRuntime::frameSlotReady()','if (!device_ || frameOpen_)'),
 'begin frame checks loss':frame_guard(f,'bool VulkanFrameRuntime::beginFrame(','if (!device_ || frameOpen_)'),
 'end frame checks loss before submission':frame_guard(f,'void VulkanFrameRuntime::endFrame(','vkQueueSubmit(graphicsQueue_'),
 'compute result recorded before throw':ordered(w,'void VulkanMaterialWorldgen::check(','runtime_.observeResult(r)','throwIfDeviceLost(r)'),
 'all compute fence polls centralized':w.count('vkGetFenceStatus(')==1 and w.count('pollFence()')>=7,
 'compute queue loss observed and future submit rejected':ordered(w,'VkResult VulkanMaterialWorldgen::submitWork(','if(runtime_.deviceLost())return VK_ERROR_DEVICE_LOST','runtime_.observeResult(vkQueueSubmit('),
 'resumable base reset failure recorded':'runtime_.observeResult(vkResetFences(runtime_.device(),1,&fence_))' in w and 'auto result=resetFenceForSubmit();' in w,
 'optional timestamp errors recorded':w.count('runtime_.observeResult(vkGetQueryPoolResults(')==2,
 'portal transition deferred when loss known':ordered(g,'m_application_ptr->update(m_delta_time);','!m_vulkan_game_mirror->worldgenRuntime().deviceLost()','process_dimension_transition();'),
 'late compute loss returns through the worker completion barrier':(
     ordered(g,'graphics_idle=submission_worker->tryFinish();','catch(const std::exception& error)','recover_vulkan_render(error);') and
     ordered(g,'submission_worker->submit(','mirror->pumpWorldgen();','worldgenRuntime().requireDeviceAvailable();') and
     ordered(g,'auto recover_vulkan_render','switch_to_opengl();','submission_worker.reset();')),
 'recovery wall time not charged to simulation':ordered(g,'switch_to_opengl();',('m_frame_clock.rebase(glfwGetTime());' if 'm_frame_clock.rebase(glfwGetTime());' in g else 'm_last_frame_time=glfwGetTime();'),'m_application_ptr->render();'),
}
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
