from game_source_files import read_game_sources
from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));r=p.parse_args().project
read=lambda f:(r/f).read_text()
g=read_game_sources(r);c=read('src/world/chunks/Chunk_Manager.cpp');h=read('src/world/chunks/Chunk_Manager.h');io=read('src/world/storage/Chunk_IO.cpp');ih=read('src/world/storage/Chunk_IO.h');wf=read('src/world/storage/World_File.cpp')
def body(s,k):
 i=s.find(k);return s[i:s.find('\n}',i)+2] if i>=0 else ''
def ordered(s,*items):
 i=-1
 for k in items:
  i=s.find(k,i+1)
  if i<0:return False
 return True
save=body(g,'bool Game::save_world_impl(' if 'bool Game::save_world_impl(' in g else 'bool Game::save_world()')+body(g,'bool Game::write_checkpoint_payload(');enqueue=body(io,'bool Chunk_IO::enqueue_write_impl(')
checks={
 'owner scope covers GPU drain, CPU drain, serialization, publication':ordered(save,'const auto procedural_pause','flushOwnedWrites','m_chunk_manager_ptr->save_all()','m_world_session.file().save','m_minimap.flush_tiles(true)','m_world_session.file().capture_checkpoint','m_world_session.checkpoint().start_background'),
 'worker uses optional admission before publishing result':ordered(c,'const auto save_and_publish','enqueue_procedural_write','publish_chunk_result({job.position, job.generation_id, std::move(chunk)})'),
 'dirty owner writes remain mandatory':'enqueue_live_write(region, key, chunk.get_blocks(),'  in body(c,'bool Chunk_Manager::save_chunk_to_disk'),
 'gate tested under queue mutex before stage or pending mutation':ordered(enqueue,'lock(m_mutex)','m_procedural_pauses != 0','m_pending.find','acquire_stage()'),
 'scope RAII releases under same mutex':ordered(ih,'~Procedural_Write_Pause()','lock(io_.m_mutex)','--io_.m_procedural_pauses'),
 'owner scope delegates to live IO instance':'return m_chunk_io->pause_procedural_writes()' in h,
 'legacy migration held while pinning regions':ordered(body(wf,'bool World_File::capture_checkpoint'),'unique_lock migration_lock','Region_File::capture_checkpoint_under'),
 'legacy migration held through copy':ordered(body(wf,'bool World_File::checkpoint'),'unique_lock migration_lock','Region_File::checkpoint_under'),
}
for k,v in checks.items(): print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
