from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));r=p.parse_args().project
io=(r/'src/world/storage/Chunk_IO.cpp').read_text();c=(r/'src/world/chunks/Chunk_Manager.cpp').read_text();reg=(r/'src/world/storage/Region_File.cpp').read_text();q=(r/'src/utils/concurrency/Mpmc_Queue.h').read_text()
def order(s,*a):
 pos=-1
 for k in a:
  pos=s.find(k,pos+1)
  if pos<0:return False
 return True
reader=c.split('void Chunk_Manager::disk_reader_loop()')[1].split('void Chunk_Manager::worker_loop(')[0];writer=io.split('void Chunk_IO::writer_loop()')[1];read=io.split('void Chunk_IO::read_batch(')[1].split('bool Chunk_IO::drain')[0];flush=reg.split('bool Region_File::flush_locked()')[1];write=reg.split('bool Region_File::write_locked(')[1].split('bool Region_File::flush()')[0];
checks={
'preallocated writer batch':order(io,'m_writer_batch.reserve(stage_count)','m_writer = std::thread'),
'writer catches exceptions before finalization':order(writer,'try {','region->write_batch','catch (...)','m_busy = false','m_idle_cv.notify_all'),
'atomic read reservation':order(read,'m_read_free.size() >= keys.size()','m_read_free.pop_back()'),
'exceptional read returns all stages':order(read,'catch (...)','release_stage(index)','index = kNone','throw;'),
'world snapshot before dequeue':order(reader,'world_file = m_world_file','folder = m_generation_folder','m_pending_disk_reads.pop_front'),
'failed reader cleanup and owner notification':order(reader,'catch (...)','release_stage(index)','!handled[i]','publish_chunk_result'),
'completed queue retains result': 'void push_retained(T& value)' in q and 'm_completed_jobs.push_retained(result)' in c,
'epoch mismatch never erases new request':order(c,'if (result.generation_id != m_generation_id || cpu_generation_excluded','m_requested_chunks.erase'),
'failed completion replans':order(c,'if (!result.chunk) {','m_requested_chunks.erase','m_column_backlog_generation=0; m_load_backlog=true;'),
'write reserves group and dirty page before publishing':order(write,'group_it->second.reserve','m_dirty_pages.insert','m_index.insert_or_assign','group_it->second.push_back'),
'header publication preceded by next backup construction':order(flush,'next_backup.insert','header_attempted = true','write_header_locked','m_backup_ranges.swap'),
'uncertain ranges retained on exception':order(flush,'catch (...)','if (header_attempted) m_uncertain_ranges.insert','else abandon()')}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
