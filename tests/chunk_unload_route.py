from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));root=p.parse_args().project
c=(root/'src/world/chunks/Chunk_Manager.cpp').read_text();io=(root/'src/world/storage/Chunk_IO.cpp').read_text()
def body(s,k):
 i=s.find(k);return s[i:s.find('\n}',i)+2] if i>=0 else ''
def order(s,*keys):
 i=-1
 for k in keys:
  i=s.find(k,i+1)
  if i<0:return False
 return True
u=body(c,'Chunk_Residency::Retention Chunk_Manager::unload_chunk(');g=body(c,'bool Chunk_Manager::park_generation_column(');l=body(c,'bool Chunk_Manager::enqueue_chunk_column_load(');w=body(io,'bool Chunk_IO::enqueue_write_impl(');scan=body(c,'void Chunk_Manager::unload_distant(')
light=(root/'src/world/lighting/Light_System.cpp').read_text()
checks={
 'lighting invalidation in preparation':order(body(light,'void Light_System::prepare_unload('),'m_local_sky_light.residency_changed','m_local_block_light.residency_changed','if (column_still_loaded) remember_evicted_roof(cx,cy,cz)'),
 'source removal in commit':'m_light_sources.erase' in body(light,'void Light_System::commit_unload('),
 'snapshot acceptance before mutation':order(u,'save_chunk_to_disk','set_hopper_chunk_active','m_chunks.erase'),
 'notification preallocation before commit':order(u,'m_unloaded_since_last_query.reserve','m_chunks.erase','m_unloaded_since_last_query.push_back'),
 'sunlight work before commit':order(u,'m_light_system.prepare_unload','m_chunks.erase'),
 'epoch immediately after erase':order(u,'m_chunks.erase','++m_chunk_set_epoch','m_light_system.commit_unload'),
 'failed preparation retains chunk':order(u,'catch (const std::bad_alloc&)','m_unload_backlog = true','return Reason::AllocationFailure;','m_chunks.erase'),
 'hopper pause transaction':'Hopper_Unload::apply' in c,
 'disk marker rolls back on failure':order(l,'m_requested_chunks.insert(cx,cy,cz,ticket)','m_pending_disk_reads.push_back','catch (...)','m_requested_chunks.erase(cx,cy,cz,ticket)'),
 'generation marker rollback':order(l,'marked.reserve','marked.emplace_back(p,ticket)','enqueue_generation_column','catch (...)','m_requested_chunks.erase'),
 'region prep before publishing waiting column':order(g,'waiting.reserve','schedule_region_preparation_locked','waiting.push_back'),
 'failed admission retains backlog cursor':order(c,'if (!cpu_batch.empty() && !enqueue_chunk_column_load','break;','column.commit(committed)'),
 'retirement uses bounded cursor rather than repeated full table walk': 'm_retirement_scan.run(' in scan and 'm_chunks.resident_at(index)' in scan and 'm_chunks.for_each' not in scan,
 'retirement repeats blocked keys without reporting them as removed': order(scan,'const auto outcome=unload_chunk(','if(outcome!=Reason::Removed)return Visit::Deferred','return Visit::Removed'),
 'GPU handoff requires known saved state': order(scan,'if(!*region)reason=Reason::StorageUnknown','m_chunk_io->try_has_saved','m_legacy_index.presence','storage_retention','if(reason!=Reason::Retire)','unload_chunk('),
 'capture retries missing jobs':'else if (retries<32' in c,
 'new write rolls back queue and stage':order(w,'m_queue.push_back','m_pending.insert_or_assign','m_queue.pop_back','release_stage(index)'),
 'coalescing stages strong copy':order(w,'snapshot.emplace(blocks)','std::unique_lock lock(m_mutex,std::defer_lock)','std::move(*snapshot)'),
}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
