#!/usr/bin/env python3
"""Check the receipt, immutable source boundary and asynchronous retirement route."""
from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));root=p.parse_args().project
base=root/'src/rendering/vulkan/streaming'
read=lambda f:(base/f).read_text()
c=read('OwnedChunkPromotion.h');p=read('OwnedColumnProducer.h');s=read('OwnedChunkPersistence.h');r=read('OwnedWorldRuntime.h');g=read('VulkanChunkStreamGpu.cpp')
def ordered(t,*keys):
 i=-1
 for k in keys:
  i=t.find(k,i+1)
  if i<0:return False
 return True
checks={
 'proof defaults to false on other producers': 'bool recoveryDurable=false' in c and 'ClaimedGpuChunk{&manager,*owner,claim}' in c,
 'proof belongs to exact private owner token':ordered(c,'class ClaimedGpuChunk {','OwnershipToken owner_;','uint64_t claim_;','bool recoveryDurable_;','friend class OwnedColumnProducer','public:','recoverySnapshotDurable()'),
 'successful writer is sole durable publication source':ordered(p[p.index('bool finishRecovery('):],'written==RecoveryWorker::State::Success','if(!ok || staged->cancelled)','staged->durable=true'),
 'receipt travels after durable gate and committed grant':ordered(p,'if(!pub.durable)','begin_submission()','stream_.submitOwnedGpuSnapshot','ticket.commit()','req.claim,pub.durable'),
 'fast retirement follows exact current resident validation':ordered(s,'!claimedChunkCurrent(manager_,c)','OwnershipState::Resident','if(c.recoverySnapshotDurable())','discardClaimedGpuChunk(manager_,stream_,c)','beginOwnedPromotion','recordOwnedReadback'),
 'fast retirement returns before readback':ordered(s,'if(c.recoverySnapshotDurable())','++out.retiredDurable','return out;','continue;','beginOwnedPromotion'),
 'stream rejects replacement before CPU handoff':ordered(g[g.index('void VulkanChunkStreamGpu::submit('):],'owned_.find(packet.position)','replacementInstance','if(!expected','throw LodControlSourceMissing'),
 'retirement protects foreign tokens and active promotions':ordered(g[g.index('bool VulkanChunkStreamGpu::discardOwnedChunk('):],'it->second.token!=token','it->second.promotion','it->second.retiring','it->second.retiring=true'),
 'runtime acknowledges only after stream retirement':ordered(r,'std::erase_if(entries_','!stream_.ownershipState(e.chunk.owner())','releaseRetiredGpuChunk(manager_,stream_,e.chunk)'),
 'release waits for exact owner acknowledgment':ordered(c,'inline bool releaseRetiredGpuChunk','stream.ownershipState(chunk.owner())','if(!claimedChunkCurrent(manager,chunk))return true','defer_retired_gpu_chunk_release','return false;'),
 'checkpoint keeps unproven writes':ordered(s,'bool flushAcceptedWrites()','worker_.settle','ownedPromotionCurrent'),
 'initial hybrid only unchanged':'!batch.cpuPreparedRegion' in p,
}
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
