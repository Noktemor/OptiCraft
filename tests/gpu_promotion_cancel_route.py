#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Static integration contract; not a full C++/GPU integration build."""
from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));root=p.parse_args().project
h=(root/'src/world/chunks/Chunk_Manager.h').read_text();c=(root/'src/world/chunks/Chunk_Manager.cpp').read_text();g=read_game_sources(Path(__file__).resolve().parents[1]);prom=(root/'src/rendering/vulkan/streaming/OwnedChunkPromotion.h').read_text();scheduler=(root/'src/rendering/vulkan/streaming/OwnedChunkPromotionScheduler.h').read_text()
g=g.replace('detachWorld(true);','detachWorld();')
def body(s,k):
 i=s.find(k);return s[i:s.find('\n}',i)+2] if i>=0 else ''
def order(s,*keys):
 i=-1
 for k in keys:
  i=s.find(k,i+1)
  if i<0:return False
 return True
checks={
'fixed owner reservation capacity shared with inbox':'std::array<Promotion_Reservation,OptiCraft::Gpu_Promotion_Cancel_Inbox::capacity>' in h,
'reservation tracks ticket before publication':order(body(c,'uint64_t Chunk_Manager::reserve_gpu_chunk_promotion('),'allocate_promotion_ticket()','m_gpu_promotion_cancel_inbox.track(ticket)','*free={ticket,position,claim}'),
'failed GPU setup defers cancellation':order(body(prom,'inline std::optional<VulkanChunkStreamGpu::PromotionToken> beginOwnedChunkPromotion('),'stream.beginOwnedPromotion','if(!token)manager.defer_gpu_chunk_promotion_cancel(ticket)'),
'normal GPU cancellation defers after accepted GPU cancel':order(body(prom,'inline bool cancelOwnedChunkPromotion('),'stream.cancelOwnedPromotion(token)','manager.defer_gpu_chunk_promotion_cancel(token.cpuTicket)'),
'idle cancellation uses inbox':'manager_.defer_gpu_chunk_promotion_cancel(a->token.cpuTicket)' in scheduler,
'no direct GPU promotion cancellation':'.cancel_gpu_chunk_promotion(' not in prom+scheduler,
'only owner drains pending tickets':order(body(c,'size_t Chunk_Manager::drain_gpu_chunk_promotion_cancels('),'m_gpu_promotion_cancel_inbox.pending()','cancel_gpu_chunk_promotion(ticket)'),
'owner cancel removes tracking before reservation':order(body(c,'bool Chunk_Manager::cancel_gpu_chunk_promotion('),'m_gpu_promotion_cancel_inbox.forget(ticket)','p={};'),
'owner commit checks pending cancellation': 'm_gpu_promotion_cancel_inbox.canceled(ticket)' in body(c,'bool Chunk_Manager::commit_gpu_chunk_promotion('),
'commit removes ticket after successful publish':order(body(c,'bool Chunk_Manager::commit_gpu_chunk_promotion('),'register_arrived_chunk','m_gpu_promotion_cancel_inbox.forget(ticket)','*reservation={};'),
'normal update drains before retirement':order(body(c,'void Chunk_Manager::update_player_position('),'drain_gpu_chunk_promotion_cancels();','drain_retired_gpu_chunk_releases();'),
'pause drains before retirement':order(g,'m_tick.pause();','drain_gpu_chunk_promotion_cancels();','drain_retired_gpu_chunk_releases();'),
'all detach barriers drain promotion cancels before retirement':len(g.split('detachWorld();});'))>1 and all(order(part[:700],'drain_gpu_chunk_promotion_cancels();','drain_retired_gpu_chunk_releases(true);') for part in g.split('detachWorld();});')[1:]),
'reload clears tracked reservations before retirement':order(body(c,'void Chunk_Manager::prepare_for_reload()'),'cancel_all_gpu_promotions();','drain_retired_gpu_chunk_releases(true);'),
}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
