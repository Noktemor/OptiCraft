#!/usr/bin/env python3
"""Source integration contracts; not a hardware GPU-loss test."""
from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));r=p.parse_args().project
read=lambda p:(r/p).read_text() if (r/p).exists() else ''
s=read('src/rendering/vulkan/streaming/OwnedColumnProducer.h');w=read('src/rendering/vulkan/streaming/OwnedWorldRuntime.h');b=read('src/rendering/vulkan/worldgen/VulkanMaterialWorldgen.cpp');c=read('src/world/chunks/Chunk_Manager.cpp');j=read('src/rendering/vulkan/streaming/OwnedRecoveryJob.h')
def ordered(s,*keys):
 i=-1
 for k in keys:
  i=s.find(k,i+1)
  if i<0:return False
 return True
pub=s[s.find('if(phase_==Phase::Publish)'):s.find('// A completed overlay may')]
checks={
 'exact host payload captured before snapshot ready':ordered(b[b.find('VulkanMaterialWorldgen::SnapshotPoll VulkanMaterialWorldgen::poll_overlay_snapshot('):],'if(status!=VK_SUCCESS)','if(recovery)','recovery->blocks.data()','recovery->metadata.data()','pendingOverlaySnapshot_->ready=true'),
 'producer requests exact readback':'poll_overlay_snapshot(snapshot,&recovery_->words)' in s,
 'storage resolved only after bound grant':ordered(pub,'status!=Status::Granted','request_gpu_chunk_persistence_region','regionRequest.region()','recoveryWorker_.submit'),
 'write completion gates GPU submission':ordered(pub,'recoveryWorker_.poll','written!=RecoveryWorker::State::Success','pub.durable=true','if(!pub.durable)','begin_submission()','stream_.submitOwnedGpuSnapshot'),
 'no GPU submission while worker busy':'if(written==RecoveryWorker::State::Queued || written==RecoveryWorker::State::Running)return Poll::Pending;' in pub,
 'disk failure returns Failed':'if(written!=RecoveryWorker::State::Success){release(i);return Poll::Failed;}' in pub,
 'no wait in regular publication phase':'recoveryWorker_.wait(' not in pub,
 'cancel pins writer claim':'if(publication_->writing){publication_->cancelled=true;return;}' in s,
 'teardown waits before releasing claim':ordered(s,'void cancelAndWait()','recoveryWorker_.wait(0)','publication_->writing=false','release(publication_->index)'),
 'runtime quiesces producer before destroying storage':ordered(w,'void closeIdle(','producer_.cancelAndWait()','persistence_.reset()'),
 'explicit checkpoint includes accepted recovery writes':ordered(w,'bool flushAcceptedWrites()','producer_.flushRecoveryWrite()','persistence_->flushAcceptedWrites()','return recovery && persistence'),
 'bounded one-slot writer':'BoundedPersistenceWorker<OwnedRecoveryJob,1>' in s,
 'durable region write uses exact block and meta words':ordered(j,'job.words.blocks[i/2]','grid.assign_flat','job.words.metadata[i/4]','job.region->write'),
 'existing claim proof is exact; initial admission remains unsaved':ordered(c,'bool Chunk_Manager::promotion_eligible(const glm::ivec3& p, uint64_t bound_claim, bool restore)','it->second.serial!=bound_claim || !it->second.bound','else if(!m_chunk_io->confirm_unsaved'),
 'promotion accepts own recovery record through all gates':all(k in c for k in ['promotion_eligible(position,claim)','promotion_eligible(p,r.claim)','promotion_eligible(p,reservation->claim)']),
 'hybrid-only admission unchanged':'!batch.cpuPreparedRegion' in s,
}
if 'OwnedRecoveryBatch' in s:
 checks.update({
 'storage resolved only after bound grant':ordered(pub,'status!=Status::Granted','request_gpu_chunk_persistence_region','regionRequest.region()','staged.emplace'),
 'write completion gates GPU submission':ordered(s,'recoveryWorker_.poll','finishRecovery(written)','staged->durable','if(!pub.durable)','begin_submission()','stream_.submitOwnedGpuSnapshot') and ordered(s[s.index('bool finishRecovery('):],'written==RecoveryWorker::State::Success','if(!ok || staged->cancelled)','staged->durable=true'),
 'no GPU submission while worker busy':'if(written==RecoveryWorker::State::Queued || written==RecoveryWorker::State::Running)return Poll::Pending;' in s,
 'disk failure returns Failed':'if(!finishRecovery(written))return Poll::Failed;' in s,
 'no wait in regular publication phase':'recoveryWorker_.wait(' not in s[s.index('    Poll poll('):s.index('private:')],
 'cancel pins writer claim':'if(batchWriting_){staged->cancelled=true;return;}' in s,
 'teardown waits before releasing claim':ordered(s,'void cancelAndWait()','cancel();','finishRecovery(recoveryWorker_.wait(0))') and ordered(s[s.index('bool finishRecovery('):],'batchWriting_=false','release(staged->index)'),
 'bounded one-slot writer':'BoundedPersistenceWorker<OwnedRecoveryBatch,1>' in s and 'capacity=2' in j,
 'durable region write uses exact block and meta words':ordered(j,'job.words.blocks[i/2]','grid.assign_flat','job.words.metadata[i/4]','OwnedRecoveryJob::decode(*job','region->write_recovery_batch'),
 'partial batch flushes under backpressure':ordered(s,'if(stagedCount &&','!allowNewWork || !backend_.overlaySnapshotAvailable()))return submitRecovery()'),
 'batch rechecks grant before writer admission':ordered(s[s.index('Poll submitRecovery()'):],'current(staged->index)','Status::Granted','job->jobs','recoveryWorker_.submit'),
 })
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
