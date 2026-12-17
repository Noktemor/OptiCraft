#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Route contract: verify owner-only CPU publication and deferred GPU retirement."""
from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));root=p.parse_args().project
read=lambda n:(root/n).read_text()
h=read('src/world/chunks/Chunk_Manager.h');c=read('src/world/chunks/Chunk_Manager.cpp');g=read_game_sources(Path(__file__).resolve().parents[1]);o=read('src/rendering/vulkan/streaming/OwnedChunkPromotion.h');s=read('src/rendering/vulkan/streaming/OwnedChunkPromotionScheduler.h');r=read('src/rendering/vulkan/streaming/ResidentChunkPromotionCommit.h');w=read('src/rendering/vulkan/streaming/OwnedWorldRuntime.h')
g=g.replace('detachWorld(true);','detachWorld();')
def body(t,k):
 i=t.find(k);return t[i:t.find('\n}',i)+2] if i>=0 else ''
def order(t,*keys):
 i=-1
 for k in keys:
  i=t.find(k,i+1)
  if i<0:return False
 return True
drain=body(c,'size_t Chunk_Manager::drain_gpu_promotion_commits(');update=body(c,'void Chunk_Manager::update_player_position(')
checks={
 'manager owns fixed commit inbox':'Gpu_Promotion_Commit_Inbox m_gpu_promotion_commit_inbox' in h,
 'CPU insertion helper private':order(h,'m_gpu_promotion_commit_inbox;','bool commit_gpu_chunk_promotion(','public:'),
 'graphics never calls direct CPU commit':'commit_gpu_chunk_promotion(' not in o+r+s+w,
 'graphics never performs CPU promotion lighting':'prepare_gpu_promotion_lighting(' not in o+r+s+w,
 'ordinary path validates exact source and moves block/meta':order(r,'ownedPromotionCurrent(token,snapshot)','submit_gpu_promotion_commit','std::move(snapshot.words[0])','std::move(snapshot.words[1])'),
 'certified path validates proof before copying words':order(o,'submitCertifiedVillagePromotion','proof->validFor','submit_gpu_promotion_commit'),
 'owner validates exact claim, ticket, dimension and window before reconstructing':order(drain,'v.ticket==r.ticket && v.claim==r.claim','gpu_chunk_claim_current','get_dimension_id','Zone::Cpu','promotion_eligible','Chunk::from_resident_words'),
 'owner reconstructs light and commits':order(drain,'Chunk::from_resident_words','init_chunk_sky_light','commit_gpu_chunk_promotion'),
 'GPU finishes only on terminal commit':order(s,'if(status==S::Committed)','stream_.finishOwnedPromotion(a->token,replacement)','Attempt::Retiring'),
 'moving while pending attempts atomic cancellation':order(s,'if(a->phase==Attempt::AwaitCommit)','if(!ready(a->chunk))a->commit.cancel()','status==S::Pending || status==S::Applying'),
 'owner update drains unchanged window':order(update,'if (!horizontal_changed','drain_gpu_promotion_commits();'),
 'owner update drains new window after camera update':order(update,'m_player_chunk = {player_cx, player_cz}','drain_gpu_promotion_commits();'),
 'paused owner drains commits':order(g,'m_tick.pause();','drain_gpu_promotion_commits();'),
 'all detach paths reject pending commits':len(g.split('detachWorld();});'))>1 and all(order(part[:700],'drain_gpu_promotion_commits(true);','drain_retired_gpu_chunk_releases(true);') for part in g.split('detachWorld();});')[1:]),
 'world reset rejects commit inbox':'m_gpu_promotion_commit_inbox.reset()' in body(c,'void Chunk_Manager::cancel_all_gpu_promotions('),
 'exact cancellation invalidates queued commit':'m_gpu_promotion_commit_inbox.invalidate(ticket)' in body(c,'bool Chunk_Manager::cancel_gpu_chunk_promotion('),
}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
