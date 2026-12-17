#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Source contracts only; functional stop tests are in gpu_accelerator_stop.cpp."""
import argparse
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));r=p.parse_args().project
c=(r/'src/world/chunks/Chunk_Manager.cpp').read_text();h=(r/'src/world/chunks/Chunk_Manager.h').read_text();g=read_game_sources(Path(__file__).resolve().parents[1]);o=(r/'src/rendering/vulkan/streaming/OwnedWorldRuntime.h').read_text();q=(r/'src/world/generation/OwnedWorldgenPreparationQueue.h').read_text();pr=(r/'src/rendering/vulkan/streaming/OwnedColumnProducer.h').read_text()
def body(s,key):
 i=s.find(key)
 if i<0:return ''
 start=s.find('{',i);d=1;end=start+1
 while end<len(s) and d:
  d+=(s[end]=='{')-(s[end]=='}');end+=1
 return s[start:end]
stop=body(o,'void stopAdmission()');owner=body(c,'void Chunk_Manager::drain_gpu_generation_stop(');ret=body(c,'bool Chunk_Manager::release_gpu_chunk_claim(');cancel=body(c,'bool Chunk_Manager::cancel_gpu_chunk_claim(');checks={
 'foreign stop requests only atomic signal':'producerSession_->stop()' in stop and 'manager_.set_gpu_generation_producer' not in stop and 'm_gpu_producer_stop_requested' not in h,
 'owner consumes stop and disables material acceleration':'m_gpu_producer_inbox.poll(closing)' in owner and 'm_gpu_disabled.store(true)' in owner and 'm_gpu_generation_producer=update.session' in owner,
 'stop consumed before normal streaming':'drain_gpu_generation_stop();' in body(c,'void Chunk_Manager::update_player_position('),
 'stop consumed in paused publication drain':'drain_gpu_generation_stop(closing);' in body(c,'size_t Chunk_Manager::drain_gpu_claim_publications('),
 'disabled candidate refuses pending stop':'m_gpu_generation_producer->stopped()' in body(c,'bool Chunk_Manager::gpu_generation_candidate('),
 'far cancel rebuilds CPU plan':'Zone::Gpu && !gpu_generation_candidate(position)' in cancel,
 'far retirement rebuilds CPU plan':'zone==Gpu_World_Streaming::Zone::Gpu)' in ret and 'm_column_backlog_generation=0' in ret,
 'disable Vulkan rebuilds CPU plan':'m_column_backlog_generation=0;' in body(c,'void Chunk_Manager::set_vulkan_primary('),
 'runtime cancels preparation and unpublished claims':'prep_->request_stop()' in stop and 'producer_.cancel()' in stop,
 'running prep joins only at lifecycle barrier':'worker_.join()' not in body(q,'void request_stop()') and 'worker_.join()' in body(q,'void shutdown()'),
 'no new overlays after stop':'accepting_ && (allowStart || backend_.continuationHasHeadroom())' in o,
 'canceled column can finish without a work grant':'if(pendingCount()==0){reset();return Poll::Finished;}' in pr,
 'disabled far residents still considered for save':'else if(!far || !accepting_)outside_.push_back(e.chunk)' in o,
 'no new slot reservation after disabling':'if(!accepting_)return uint32_t(entries_.size());' in o,
 'all four detach paths drain publication and claim cancellation':g.count('m_chunk_manager_ptr->drain_gpu_claim_publications(true);')==4 and g.count('m_chunk_manager_ptr->drain_deferred_gpu_claim_cancels(true);')==4,
}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
