from game_source_files import read_game_sources
from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));root=p.parse_args().project
read=lambda n:(root/n).read_text()
def body(s,k):
 i=s.find(k);return s[i:s.find('\n}',i)+2] if i>=0 else ''
def ordered(s,*parts):
 i=-1
 for part in parts:
  i=s.find(part,i+1)
  if i<0:return False
 return True
g=read_game_sources(Path(__file__).resolve().parents[1]);w=read('src/rendering/vulkan/streaming/BoundedPersistenceWorker.h');r=read('src/rendering/vulkan/streaming/OwnedChunkPersistence.h');t=read('src/world/chunks/Chunk_Table.h');o=read('src/rendering/vulkan/streaming/OwnedWorldRuntime.h')
save=body(g,'bool Game::save_world_impl(' if 'bool Game::save_world_impl(' in g else 'bool Game::save_world()')+body(g,'bool Game::write_checkpoint_payload(');flush=r[r.find('bool flushAcceptedWrites()'): ] if 'bool flushAcceptedWrites()' in r else '';pump=r[r.find('Result pump('):r.find('bool flushAcceptedWrites()')] if 'bool flushAcceptedWrites()' in r else r
checks={
 'GPU completion before CPU flush and publication':ordered(save,'flushOwnedWrites','m_chunk_manager_ptr->save_all()','m_world_session.file().checkpoint'),
 'failed GPU write aborts save':ordered(save,'if(!gpu_saved)','return false;','m_chunk_manager_ptr->save_all()'),
 'wait uses condition variable and terminal states':ordered(w,'State wait(','cv_.wait','State::Queued','State::Running'),
 'retry requires owner validation':ordered(flush,'worker_.settle','claimedChunkCurrent','ownedPromotionCurrent'),
 'failed snapshot remains in retry':ordered(flush,'Phase::Written','Phase::Retry','ok=false'),
 'no blocking wait in ordinary pump':'worker_.wait(' not in pump and 'worker_.settle(' not in pump,
 'normal close gates teardown':ordered(body(g,'bool Game::close_world()'),'if (!save_world()) return false;','teardown_world()'),
 'dimension gates reload':ordered(body(g,'Dimension_Transition::Result Game::perform_dimension_switch('),'if (!save_world()) return Dimension_Transition::Result::Rejected;','reload_world('),
 'detach explicitly checks write results':ordered(o,'void closeIdle(bool destroyingStream=false)','if(!flushAcceptedWrites())','persistence_.reset()'),
 'rehash allocates before moving live slots':t.count('std::vector<Slot> old_slots(new_capacity);')==2 and t.count('m_slots.swap(old_slots);')==2,
}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
