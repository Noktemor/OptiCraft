#!/usr/bin/env python3
"""Check production wiring; the functional fault fixture lives in chunk_arrival_visibility.py."""
from pathlib import Path
import argparse
p=argparse.ArgumentParser();p.add_argument('--project',type=Path,default=Path('.'));r=p.parse_args().project
read=lambda n:(r/n).read_text()
c=read('src/world/chunks/Chunk_Manager.cpp');h=read('src/world/chunks/Chunk_Manager.h');q=read('src/world/chunks/Gpu_Promotion_Commit_Inbox.h');s=read('src/rendering/vulkan/streaming/OwnedChunkPromotionScheduler.h')
def body(t,k):
 i=t.find(k);return t[i:t.find('\n}',i)+2] if i>=0 else ''
def order(t,*ks):
 i=-1
 for k in ks:
  i=t.find(k,i+1)
  if i<0:return False
 return True
commit=body(c,'bool Chunk_Manager::commit_gpu_chunk_promotion(');drain=body(c,'size_t Chunk_Manager::drain_gpu_promotion_commits(');resume=body(c,'bool Chunk_Manager::resume_chunk_arrival(');clear=body(c,'void Chunk_Manager::clear(')
checks={
 'one owner deferred ticket':'uint64_t m_gpu_arrival_ticket = 0' in h,
 'accepted outcome distinct from committed':'enum class Apply_Result { Rejected, Accepted, Committed }' in q,
 'ticket bound only after table insertion':order(commit,'register_arrived_chunk(result)','m_chunk_arrival.pending()','m_gpu_arrival_ticket=ticket','m_gpu_promotion_cancel_inbox.forget(ticket)'),
 'drain returns accepted for exact hidden arrival':order(drain,'commit_gpu_chunk_promotion','m_gpu_arrival_ticket==r.ticket?Outcome::Accepted:Outcome::Committed'),
 'resume before processing next commit':order(drain,'resume_chunk_arrival()','m_gpu_promotion_commit_inbox.drain'),
 'publication after journal and epoch':order(resume,'m_chunk_arrival.resume','return false','++m_chunk_set_epoch','publish_accepted(m_gpu_arrival_ticket)','m_gpu_arrival_ticket=0'),
 'GPU normal pump waits on accepted':order(s,'status==S::Pending || status==S::Applying || status==S::Accepted','if(status==S::Committed)','stream_.finishOwnedPromotion'),
 'idle detach distinguishes accepted ownership':order(s,'void cancelIdle()','status==PromotionCommitInbox::Status::Committed','status==PromotionCommitInbox::Status::Accepted','stream_.finishOwnedPromotion'),
 'accepted slot survives reset and drain':'s!=Status::Pending&&s!=Status::Applying&&s!=Status::Accepted' in q,
 'cancel only pending':order(q,'bool cancel()','auto expected=Status::Pending','compare_exchange_strong(expected,Status::Canceled'),
 'completion exact and single use':order(q,'bool resolve_accepted','e->payload.ticket==ticket','auto expected=Status::Accepted','compare_exchange_strong','e.reset()'),
 'only world clear discards accepted':c.count('discard_accepted(')==1 and order(clear,'m_chunk_arrival.clear()','discard_accepted(m_gpu_arrival_ticket)','m_gpu_arrival_ticket=0','m_chunks.clear()'),
}
for k,v in checks.items():print('PASS' if v else 'FAIL',k)
print(f'{sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
