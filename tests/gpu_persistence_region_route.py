#!/usr/bin/env python3
from game_source_files import read_game_sources
from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));root=p.parse_args().project
read=lambda n:(root/n).read_text()
h=read('src/world/chunks/Chunk_Manager.h');c=read('src/world/chunks/Chunk_Manager.cpp');g=read_game_sources(Path(__file__).resolve().parents[1]);s=read('src/rendering/vulkan/streaming/OwnedChunkPersistence.h')
g=g.replace('detachWorld(true);','detachWorld();')
def body(t,k):
 i=t.find(k);return t[i:t.find('\n}',i)+2] if i>=0 else ''
def order(t,*keys):
 i=-1
 for k in keys:
  i=t.find(k,i+1)
  if i<0:return False
 return True
drain=body(c,'size_t Chunk_Manager::drain_gpu_persistence_regions(');update=body(c,'void Chunk_Manager::update_player_position(')
checks={
 'graphics has no synchronous storage getter':'manager_.gpu_chunk_persistence_region(' not in s,
 'storage request is ingress only': 'm_gpu_persistence_region_inbox.submit' in h,
 'world owner validates exact bound claim and reservation':order(drain,'m_promotion_tracking_safe','m_promotion_storage_bound','get_dimension_id','gpu_chunk_claim_current','m_gpu_chunk_claims.at(position).bound','promotion_reserved','return m_gpu_persistence_region'),
 'region acquired at storage bind':order(body(c,'void Chunk_Manager::set_world_storage('),'m_world_file = world_file','m_gpu_persistence_region=m_world_file.open_region','prepare_index'),
 'no open or write during drain':bool(drain) and 'open_region' not in drain and '->write' not in drain,
 'GPU token precedes readback':order(s,'beginOwnedPromotion','recordOwnedReadback'),
 'request after readback and current claim validation':order(s,'takeOwnedReadback','claimedChunkCurrent','request_gpu_chunk_persistence_region','Phase::AwaitRegion'),
 'pending region does not block thread': 'Status::Pending)continue' in s,
 'rejected region cancels before write':order(s,'Phase::AwaitRegion){','auto region=','if(!region','cancelOwnedPromotion','make_shared<OwnedPersistenceJob>','worker_.submit'),
 'write acknowledgment precedes retirement':order(s,'Worker::State::Success','Phase::Written','commitOwnedPromotion','Phase::Retiring'),
 'owner pumps all update branches':update.count('drain_gpu_persistence_regions();')==3,
 'owner pumps paused game':order(g,'m_tick.pause();','drain_gpu_persistence_regions();'),
 'detach rejects pending requests':g.count('detachWorld();});')==g.count('drain_gpu_persistence_regions(true);') and g.count('detachWorld();});')>0,
 'reset rejects pending requests':'m_gpu_persistence_region_inbox.reset()' in body(c,'void Chunk_Manager::cancel_all_gpu_promotions('),
}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
