#!/usr/bin/env python3
"""Static integration contract for the owner-side recoverable arrival."""
from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));root=p.parse_args().project
c=(root/'src/world/chunks/Chunk_Manager.cpp').read_text();h=(root/'src/world/chunks/Chunk_Manager.h').read_text();t=(root/'src/world/chunks/Chunk_Table.h').read_text()
def body(k):
    i=c.find(k);return c[i:c.find('\n}',i)+2] if i>=0 else ''
def order(s,*keys):
    i=-1
    for k in keys:
        i=s.find(k,i+1)
        if i<0:return False
    return True
reg=body('bool Chunk_Manager::register_arrived_chunk(');drain=body('size_t Chunk_Manager::drain_gpu_promotion_commits(');collect=body('void Chunk_Manager::collect_finished_chunks(');save=body('bool Chunk_Manager::save_all(');clear=body('void Chunk_Manager::clear(');capture=body('void Chunk_Manager::pump_capture_region(');mesh=body('void Chunk_Manager::enqueue_mesh_rebuild(')
checks={
'fixed recovery journal owned by manager':'Chunk_Arrival_Journal<glm::ivec3, 9>' in h,
'reserve authority and journal before secondary stages':order(reg,'m_chunks.insert_or_assign','m_chunk_arrival.begin','resume_chunk_arrival','return true') and '++m_chunk_set_epoch' not in reg,
'visible epoch only after successful journal completion':order(body('bool Chunk_Manager::resume_chunk_arrival('),'m_chunk_arrival.resume','return false','++m_chunk_set_epoch'),
'no overwrite of authority':order(reg,'m_chunk_arrival.pending()','m_chunks.contains','m_chunks.insert_or_assign'),
'GPU admissions retry or defer existing arrival':order(drain,'!resume_chunk_arrival()','m_gpu_promotion_commit_inbox.drain'),
'no success heuristic based on already loaded position':'CPU inserted but secondary registration failed' not in drain and 'if(is_chunk_loaded' not in drain,
'CPU retention on failed insertion':order(collect,'m_chunk_arrival_waiting.chunk','register_arrived_chunk(result)','catch (const std::bad_alloc&)','m_chunk_arrival_waiting=std::move(result)'),
'CPU backpressure while recovery active':'while (!m_chunk_arrival.pending()' in collect,
'light processing waits for recovery':order(collect,'if (m_chunk_arrival.pending()) return;','m_light_system.advance('),
'eviction protects unfinished position':'m_chunk_arrival.contains({cx,cy,cz})' in body('Chunk_Residency::Retention Chunk_Manager::unload_chunk('),
'world reset drops journal and retained result':order(clear,'m_chunk_arrival.clear()','m_chunk_arrival_waiting={};','m_chunks.clear()') or order(clear,'m_chunk_arrival.clear()','m_chunk_arrival_waiting.chunk.reset()','m_chunks.clear()'),
'ladder recheck is last journal operation':order(c[c.index('void Chunk_Manager::apply_chunk_arrival_stage('):c.index('bool Chunk_Manager::promotion_reserved(')],'case 8:','finish_arrival','notify_attachment_arrival','break;'),
'ladder arrival gates full scans on used palette and neighbor plane':order(body('void Chunk_Manager::notify_attachment_arrival('),'any_used_block','if(arriving_ladder||arriving_flower)','unpack(flat.data())','if(!neighbor||!has_ladder(*neighbor))continue;','m_attachment_arrival_listener(std::move(invalid),std::move(flowers))'),
'capture waits for registration':order(capture,'collect_finished_chunks();','m_chunk_arrival.pending()','m_capture.lighting_columns_total'),
'checkpoint flushes but rejects incomplete registration':order(save,'resume_chunk_arrival()','m_chunk_io->drain()','!registered','return false'),
'mesh queue publishes sequence only after enqueue':order(mesh,'job.seq = target->get_mesh_seq_issued()+1','m_pending_mesh_jobs.push','target->next_mesh_seq()'),
'mesh enqueue failure clears new pending marker':order(mesh,'m_pending_mesh_jobs.push','catch (...)','if (!already_pending) m_pending_mesh_rebuilds.erase','throw;'),
'input pointer survives table growth':order(t,'Chunk_Ptr&& chunk','maybe_grow();','std::move(chunk)'),
}
for label,ok in checks.items():print('PASS' if ok else 'FAIL',label)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
