#!/usr/bin/env python3
"""Static integration checks; no Vulkan hardware execution."""
from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));root=p.parse_args().project
read=lambda s:(root/s).read_text() if (root/s).is_file() else ''
c=read('src/world/chunks/Chunk_Manager.cpp');q=read('src/world/generation/OwnedWorldgenPreparationQueue.h');r=read('src/world/storage/Region_File.cpp');io=read('src/world/storage/Chunk_IO.cpp');p=read('src/rendering/vulkan/streaming/OwnedColumnProducer.h');w=read('src/rendering/vulkan/streaming/OwnedWorldRuntime.h');s=read('src/rendering/vulkan/streaming/VulkanChunkStreamGpu.cpp');j=read('src/rendering/vulkan/streaming/OwnedRecoveryJob.h')
def ordered(x,*ks):
 i=-1
 for k in ks:
  i=x.find(k,i+1)
  if i<0:return False
 return True
checks={
 'proof only after successful commit':ordered(r,'bool Region_File::write_recovery_batch','flush_locked()) return false','entry.recovery_snapshot = entry.recovery_encoded'),
 'normal writes revoke proof':ordered(r,'bool Region_File::write_locked','invalidate_recovery_snapshot(key)','compress_rle'),
 'owner denies pending CPU writes':ordered(io,'Region_File::Admission Chunk_IO::try_admission','std::try_to_lock','m_pending.count','return region->try_admission'),
 'CPU acquisition revokes proof':ordered(c,'bool Chunk_Manager::register_arrived_chunk','m_chunks.insert_or_assign','invalidate_recovery_snapshot','arrived->mark_modified()'),
 'restore claim checks explicit source proof':ordered(c,'bool Chunk_Manager::promotion_eligible','else if(restore)','confirm_recovery_snapshot','else if(!m_chunk_io->try_confirm_unsaved'),
 'restore request carries exact shared region':ordered(c,'void Chunk_Manager::offer_gpu_generation','confirm_recovery_snapshot','claim_gpu_chunk(position,dimension,restore)','restore?region:nullptr'),
 'worker read skips procedural generation':ordered(q,'if(r.recovery_region){','readGpuRecoverySnapshot','continue;','prepare_owned_gpu_input'),
 'restore not batched with generator requests':'!first->request.recovery_region && !s.request.recovery_region' in q,
 'runtime routes prepared restored result':ordered(w,'prep_->poll_column','work.front().restored','producer_.start_restored'),
 'disk packet admission requires owner grant':ordered(p,'if(restored_){','job.ticket.status()==S::Pending','job.ticket.begin_submission()','submitOwnedDiskSnapshot','job.ticket.commit()'),
 'new source carries durable ownership receipt': 'ClaimedGpuChunk{&manager_,*owner,r.claim,true}' in p,
 'disk path respects exclusive slot protection':ordered(s,'VulkanChunkStreamGpu::submitOwnedDiskSnapshot','owned_.contains(key)','planner_->hasPendingChange(key)','owned_.emplace','planner_->submit','owned_.erase(key)'),
 'recovery batch writer marks exact records':'region->write_recovery_batch(keys,blocks)' in j,
 'failed restore proof triggers CPU rescan':ordered(c,'bool Chunk_Manager::cancel_gpu_chunk_claim','if(restore && !m_chunk_io->try_confirm_recovery_snapshot','m_column_backlog_generation=0'),
}
for k,v in checks.items(): print(('PASS ' if v else 'FAIL ')+k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
