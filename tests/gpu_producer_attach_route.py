#!/usr/bin/env python3
"""Source routing contracts, runnable against before and after trees."""
import argparse
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));r=p.parse_args().project
read=lambda f:(r/f).read_text() if (r/f).exists() else ''
c=read('src/world/chunks/Chunk_Manager.cpp');h=read('src/world/chunks/Chunk_Manager.h');o=read('src/rendering/vulkan/streaming/OwnedWorldRuntime.h');i=read('src/world/chunks/Gpu_Producer_Inbox.h')
def body(s,key):
    p=s.find(key)
    if p<0:return ''
    p=s.index('{',p);d=1;q=p+1
    while d:
        d+=(s[q]=='{')-(s[q]=='}');q+=1
    return s[p:q]
owner=body(c,'void Chunk_Manager::drain_gpu_generation_stop(');stop=body(o,'void stopAdmission()')
checks={
    'graphics submits rather than installs policy':'request_gpu_generation_producer(AdmissionBridge::callback(admission_))' in o and 'manager_.set_gpu_generation_producer' not in o,
    'foreign request only enqueues':'return m_gpu_producer_inbox.submit(std::move(producer));' in body(h,'Gpu_Producer_Session request_gpu_generation_producer('),
    'one bounded slot':'if(closed_ || current_)return {};' in i,
    'session-scoped stop':'producerSession_->stop()' in stop and 'm_gpu_producer_stop_requested' not in h,
    'world owner polls and installs':'m_gpu_producer_inbox.poll(closing)' in owner and 'm_gpu_generation_producer=update.session;' in owner,
    'no stale global flag reset':'m_gpu_producer_stop_requested' not in c,
    'stop blocks admission immediately':'m_gpu_generation_producer->stopped()' in body(c,'bool Chunk_Manager::gpu_generation_candidate('),
    'offer checks token':'m_gpu_generation_producer->offer(' in body(c,'void Chunk_Manager::offer_gpu_generation(') and '!stopped() && producer_(r)' in i,
    'unchanged drain no replan':'if(update.session==m_gpu_generation_producer) return;' in owner,
    'attach reconsiders visual backlog':'m_gpu_visual_generation=0;' in owner and 'm_unload_backlog=true;' in owner,
    'both transitions replan CPU':'m_column_backlog_generation=0;' in owner and 'm_load_backlog=true;' in owner,
    'closing drain rejects late attach':'drain_gpu_generation_stop(closing)' in body(c,'size_t Chunk_Manager::drain_gpu_claim_publications(') and 'closed_=true;' in i,
    'device loss seals inbox':'drain_gpu_generation_stop(true)' in body(c,'size_t Chunk_Manager::recover_detached_gpu_claims('),
    'radius remains world-owner setting':'m_gpu_generation_cpu_radius=' not in owner and 'publish_settings(gpu_world_window_owner())' in body(c,'void Chunk_Manager::set_gpu_generation_cpu_radius('),
    'stop does not wait on workers':'prep_->request_stop()' in stop and 'prep_->shutdown()' not in stop,
    'bound claims not cleared by install':'prune_gpu_generation_claims(true)' in owner and '!it->second.bound' in body(c,'void Chunk_Manager::prune_gpu_generation_claims('),
}
for name,ok in checks.items():print(('PASS ' if ok else 'FAIL ')+name)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
