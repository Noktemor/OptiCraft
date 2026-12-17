#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Static integration contracts, not a full game build."""
from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));r=p.parse_args().project
h=(r/'src/world/chunks/Chunk_Manager.h').read_text();c=(r/'src/world/chunks/Chunk_Manager.cpp').read_text();game=read_game_sources(Path(__file__).resolve().parents[1]);prom=(r/'src/rendering/vulkan/streaming/OwnedChunkPromotion.h').read_text();runtime=(r/'src/rendering/vulkan/streaming/OwnedWorldRuntime.h').read_text();view=(r/'src/world/chunks/Gpu_Claim_Read_View.h').read_text()
game=game.replace('detachWorld(true);','detachWorld();')
def body(s,key):
 i=s.find(key);return s[i:s.find('\n}',i)+2] if i>=0 else ''
def order(s,*keys):
 pos=-1
 for k in keys:
  pos=s.find(k,pos+1)
  if pos<0:return False
 return True
release=body(prom,'inline bool releaseRetiredGpuChunk(');current=body(prom,'inline bool claimedChunkCurrent(');drain=body(c,'size_t Chunk_Manager::drain_retired_gpu_chunk_releases(')
checks={
 'claim lookup uses synchronized mirror':'gpu_claim_read_view()->current_serial' in current and 'gpu_chunk_claim_current(' not in current,
 'retirement verifies exact manager and stream':order(release,'chunk.manager()!=&manager','chunk.owner().owner!=&stream','stream.ownershipState(chunk.owner())'),
 'already acknowledged serial completes without duplicate release':order(release,'if(!claimedChunkCurrent(manager,chunk))return true;','defer_retired_gpu_chunk_release'),
 'no direct release from retirement helper':'manager.release_gpu_chunk_claim(' not in release and 'defer_retired_gpu_chunk_release(' in release,
 'ingress does not read authoritative map':'m_gpu_claim_read_view->request_retirement(position.x,position.y,position.z,claim)' in h,
 'intrusive no allocation enqueue':'if(!e.queued)append(e);' in view,
 'revoke unlinks before erase':order(view,'unlink(it->second);','claims_.erase(it);'),
 'generation reset clears queue':order(view,'head_=tail_=nullptr;','pending_=0;','claims_.clear();'),
 'round-robin rotates pending node':'unlink(e);append(e);' in view,
 'normal budget limited':'if(!closing)remaining=std::min(remaining,OptiCraft::Gpu_Claim_Read_View::retirement_budget);' in drain,
 'world owner verifies generation then releases':order(drain,'r.generation==m_generation_id','release_gpu_chunk_claim('),
 'ordinary update drains':'drain_retired_gpu_chunk_releases();' in body(c,'void Chunk_Manager::update_player_position('),
 'pause drains before collecting chunks':order(game,'m_tick.pause();','m_chunk_manager_ptr->drain_retired_gpu_chunk_releases();','m_chunk_manager_ptr->collect_finished_chunks();'),
 'reload cancels reservations before final drain':order(body(c,'void Chunk_Manager::prepare_for_reload()'),'cancel_all_gpu_promotions();','drain_retired_gpu_chunk_releases(true);'),
 'clear drains before generation flip':order(body(c,'void Chunk_Manager::clear()'),'cancel_all_gpu_promotions();','drain_retired_gpu_chunk_releases(true);','++m_generation_id;'),
 'all game detach barriers drain afterwards':len(game.split('detachWorld();});'))>1 and all(order(part[:800], 'if(m_chunk_manager_ptr)', 'drain_retired_gpu_chunk_releases(true);') for part in game.split('detachWorld();});')[1:]),
 'idle teardown enqueues after retire':order(runtime,'stream_.retireOwnedIdle();','for(auto& e:entries_)releaseRetiredGpuChunk'),
}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
