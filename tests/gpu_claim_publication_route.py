#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Source integration contract, not a full build or hardware test."""
from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,required=True);r=p.parse_args().project
h=(r/'src/world/chunks/Chunk_Manager.h').read_text();c=(r/'src/world/chunks/Chunk_Manager.cpp').read_text()
producer=(r/'src/rendering/vulkan/streaming/OwnedColumnProducer.h').read_text();game=read_game_sources(Path(__file__).resolve().parents[1])
def body(s,key):
    i=s.find(key)
    return s[i:s.find('\n}',i)+2] if i>=0 else ''
def order(s,*keys):
    pos=-1
    for key in keys:
        pos=s.find(key,pos+1)
        if pos<0:return False
    return True
update=body(c,'void Chunk_Manager::update_player_position(')
drain=body(c,'size_t Chunk_Manager::drain_gpu_claim_publications(')
close=body(c,'void Chunk_Manager::clear()')
checks={
 'inbox included by manager':'Gpu_Claim_Publication_Inbox.h' in h,
 'foreign ingress only submits':'m_gpu_claim_publication_inbox.submit({' in h,
 'owner uses existing authoritative bind':'return bind_gpu_chunk_claim({r.x,r.y,r.z}' in drain,
 'rollback uses exact serial':'gpu_chunk_claim_current(position,r.claim)' in drain,
 'duplicate bind does not release existing GPU source':'if(!bound && m_gpu_chunk_claims.at(position).bound)return true;' in drain,
 'bound rollback releases; pending rollback cancels':order(drain,'bound ? release_gpu_chunk_claim','cancel_gpu_chunk_claim'),
 'owner checks generation through inbox':'m_gpu_claim_publication_inbox.drain(m_generation_id' in drain,
 'owner handles stationary player':order(update,'if (!horizontal_changed && !vertical_changed && !window_changed)','drain_gpu_claim_publications();'),
 'owner validates moved window':order(update,'m_player_chunk_y = player_cy;','prune_gpu_generation_claims();','drain_gpu_claim_publications();'),
 'paused world still services grants':order(game,'m_tick.pause();','m_chunk_manager_ptr->drain_gpu_claim_publications();','m_chunk_manager_ptr->collect_finished_chunks();'),
 'reload rolls back unused grants':'drain_gpu_claim_publications(true);' in body(c,'void Chunk_Manager::prepare_for_reload()'),
 'clear rolls back before generation change':order(close,'drain_gpu_claim_publications(true);','++m_generation_id;'),
 'column no synchronous bind':'submitClaimedGpuChunk(' not in producer and '.bind_gpu_chunk_claim(' not in producer,
 'column publication staged':order(producer,'request_gpu_claim_publication(','phase_=Phase::Publish','return Poll::Pending;'),
 'GPU submission requires granted ticket':order(producer,'if(phase_==Phase::Publish)','Status::Granted','begin_submission()','stream_.submitOwnedGpuSnapshot('),
 'GPU admission before commit and output':order(producer,'stream_.submitOwnedGpuSnapshot(','if(!owner)','ticket.commit()','output=ClaimedGpuChunk'),
 'snapshot stays leased until publication':'std::shared_ptr<OverlaySnapshot> snapshot;' in producer and 'std::move(packet),std::move(snapshot)' in producer,
 'cancel abandons ticket before deferred cancel':order(producer,'void release(size_t i)','publication_.reset()','defer_gpu_chunk_claim_cancel('),
 'exception path cancels pending grants':'catch(...){cancelAndWait();reset();backend_.abandon();throw;}' in producer,
 'no phase starts next overlay before pending publication':order(producer,'if(phase_==Phase::Publish)','if(status==Status::Pending)return Poll::Pending;','while(cursor_<count_)'),
}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
