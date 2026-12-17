#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Static route contract, independent of actual Vulkan execution."""
from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));root=p.parse_args().project
h=(root/'src/world/chunks/Chunk_Manager.h').read_text();c=(root/'src/world/chunks/Chunk_Manager.cpp').read_text();g=read_game_sources(Path(__file__).resolve().parents[1]);prom=(root/'src/rendering/vulkan/streaming/OwnedChunkPromotion.h').read_text();s=(root/'src/rendering/vulkan/streaming/OwnedChunkPromotionScheduler.h').read_text()
g=g.replace('detachWorld(true);','detachWorld();')
def body(text,k):
 i=text.find(k);return text[i:text.find('\n}',i)+2] if i>=0 else ''
def order(text,*keys):
 i=-1
 for k in keys:
  i=text.find(k,i+1)
  if i<0:return False
 return True
update=body(c,'void Chunk_Manager::update_player_position(');begin=body(prom,'inline std::optional<VulkanChunkStreamGpu::PromotionToken> beginOwnedChunkPromotion(')
checks={
 'owner has bounded request inbox':'Gpu_Promotion_Request_Inbox m_gpu_promotion_request_inbox' in h,
 'foreign ingress only submits request values':order(h,'request_gpu_chunk_promotion(','m_gpu_promotion_request_inbox.submit'),
 'owner drain reserves exact claim and cancels on rollback':order(body(c,'size_t Chunk_Manager::drain_gpu_promotion_requests('),'m_gpu_promotion_request_inbox.drain','reserve_gpu_chunk_promotion','r.claim','cancel_gpu_chunk_promotion(ticket)'),
 'no direct reserve in graphics promotion path':'reserve_gpu_chunk_promotion(' not in prom+s,
 'scheduler submits candidate exact claim':order(s,'request_gpu_chunk_promotion(claimedPosition(c)','c.claim()','pending_.emplace'),
 'scheduler takes grant before readback':order(s,'status!=Inbox::Status::Granted','p.grant.take()','beginOwnedChunkPromotion(manager_,stream_,c,ticket)','recordOwnedReadback'),
 'GPU validates active ticket and current claim before readback':order(begin,'gpu_promotion_ticket_active(ticket)','claimedChunkCurrent','stream.beginOwnedPromotion'),
 'GPU denial still defers cancellation':order(begin,'stream.beginOwnedPromotion','if(!token)manager.defer_gpu_chunk_promotion_cancel(ticket)'),
 'GPU exception defers cancellation':'catch(...){manager.defer_gpu_chunk_promotion_cancel(ticket);throw;}' in begin,
 'idle teardown abandons pending request':order(s,'void cancelIdle()','pending_.reset();','defer_gpu_chunk_promotion_cancel'),
 'owner cancel invalidates unconsumed grant':order(body(c,'bool Chunk_Manager::cancel_gpu_chunk_promotion('),'m_gpu_promotion_request_inbox.invalidate(ticket)','m_gpu_promotion_cancel_inbox.forget(ticket)'),
 'world reset invalidates all pending requests':order(body(c,'void Chunk_Manager::cancel_all_gpu_promotions('),'m_gpu_promotion_request_inbox.reset()','cancel_gpu_chunk_promotion'),
 'unchanged window drains requests':order(update,'if (!horizontal_changed','drain_gpu_claim_publications();','drain_gpu_promotion_requests();'),
 'moved window drains requests after position update':order(update,'m_player_chunk = {player_cx, player_cz}','cancel_gpu_chunk_promotion(p.ticket);','drain_gpu_promotion_requests();'),
 'paused owner services requests':order(g,'m_tick.pause();','drain_gpu_chunk_promotion_cancels();','drain_gpu_promotion_requests();'),
 'detach owner rolls back pending grants before retirement':len(g.split('detachWorld();});'))>1 and all(order(part[:600],'drain_gpu_chunk_promotion_cancels();','drain_gpu_promotion_requests(true);','drain_retired_gpu_chunk_releases(true);') for part in g.split('detachWorld();});')[1:]),
}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
