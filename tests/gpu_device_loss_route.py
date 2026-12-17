#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Source integration contracts; no Vulkan driver is invoked."""
import argparse
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));r=p.parse_args().project
read=lambda f:(r/f).read_text()
c=read('src/world/chunks/Chunk_Manager.cpp');g=read_game_sources(Path(__file__).resolve().parents[1]);o=read('src/rendering/vulkan/streaming/OwnedWorldRuntime.h');m=read('src/rendering/vulkan/core/VulkanGameMirror.cpp');v=read('src/rendering/vulkan/rendering/VulkanLiveWorldRenderer.cpp');f=read('src/rendering/vulkan/core/VulkanFrameRuntime.cpp')
def body(s,key):
 i=s.find(key)
 if i<0:return ''
 i=s.index('{',i);d=1;j=i+1
 while d:
  d+=(s[j]=='{')-(s[j]=='}');j+=1
 return s[i:j]
def order(s,*keys):
 i=-1
 for k in keys:
  i=s.find(k,i+1)
  if i<0:return False
 return True
rec=body(c,'size_t Chunk_Manager::recover_detached_gpu_claims()');fallback=body(g,'Game::switch_to_opengl()');close=body(o,'void closeIdle(')
checks={
 'device loss classified before generic result error':order(body(f,'void VulkanFrameRuntime::check('),'throwIfDeviceLost(result)','if (result != VK_SUCCESS)'),
 'fallback removes feed before destroying stream':order(fallback,'set_vulkan_chunk_sink({},{})','detachWorld(true)'),
 'producer and writer quiesce before destruction':order(close,'stopAdmission()','prep_->shutdown()','producer_.cancelAndWait()','flushAcceptedWrites()','persistence_.reset()'),
 'destroying renderer bypasses allocation of retirement commands':'if(!destroyingStream){' in close and order(close,'if(!destroyingStream){','stream_.retireOwnedIdle()'),
 'detach still clears minimap, no independent owner in renderer':'scene_.detachWorldIdle(destroyingStream)' in m and 'minimap_.resetIdle()' in body(v,'void VulkanLiveWorldRenderer::detachWorldIdle(') and 'ownedWorld_' not in v,
 'CPU legacy compute detaches before device destruction':order(fallback,'set_vulkan_worldgen(nullptr)','m_vulkan_game_mirror.reset()'),
 'world owner recovery after mirror destruction':order(fallback,'m_vulkan_game_mirror.reset()','recover_detached_gpu_claims()','select_vulkan(false)'),
 'stop before dropping claims':order(rec,'drain_gpu_generation_stop(true)','cancel_all_gpu_promotions()','m_gpu_chunk_claims.clear()'),
 'mirror revoked before authoritative map':order(rec,'begin_generation(m_generation_id)','m_gpu_chunk_claims.clear()'),
 'pending publication/cancellation drained':order(rec,'m_gpu_chunk_claims.clear()','drain_gpu_claim_publications(true)','drain_deferred_gpu_claim_cancels(true)'),
 'no world epoch reset or CPU chunk destruction':bool(rec) and all(k not in rec for k in ['++m_generation_id','m_generation_id++','m_chunks.clear','m_chunk_arrival.clear','m_requested_chunks.clear','discard_accepted']),
 'stationary player replans CPU jobs':order(rec,'m_gpu_chunk_claims.clear()','m_column_backlog_generation=0','m_load_backlog=true'),
}
for k,b in checks.items():print(('PASS ' if b else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
