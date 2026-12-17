#!/usr/bin/env python3
"""Static integration coverage for claim authority publication and GPU readers.
Not a substitute for compiling the full game. Fail when a new mutation path
skips the read-view publication or when GPU clients return to direct map reads.
"""
from pathlib import Path
import argparse
import re

arg = argparse.ArgumentParser()
arg.add_argument('--project', type=Path, required=True)
root = arg.parse_args().project
manager_h = (root/'src/world/chunks/Chunk_Manager.h').read_text()
manager_cpp = (root/'src/world/chunks/Chunk_Manager.cpp').read_text()
queue = (root/'src/world/generation/OwnedWorldgenPreparationQueue.h').read_text()
column = (root/'src/rendering/vulkan/streaming/OwnedColumnProducer.h').read_text()
overlay = (root/'src/rendering/vulkan/streaming/PreparedOwnedOverlayProducer.h').read_text()
view_path = root/'src/world/chunks/Gpu_Claim_Read_View.h'
view = view_path.read_text() if view_path.exists() else ''

def body(source, signature, end='\n}'):
    start = source.find(signature)
    return source[start:source.find(end, start)+len(end)] if start >= 0 else ''

prune=body(manager_cpp,'void Chunk_Manager::prune_gpu_generation_claims(')
claim=body(manager_cpp,'uint64_t Chunk_Manager::claim_gpu_chunk(')
cancel=body(manager_cpp,'bool Chunk_Manager::cancel_gpu_chunk_claim(')
release=body(manager_cpp,'bool Chunk_Manager::release_gpu_chunk_claim(')
drain=body(manager_cpp,'size_t Chunk_Manager::drain_deferred_gpu_claim_cancels(')
reset=body(manager_cpp,'void Chunk_Manager::clear()')
offer=body(manager_cpp,'void Chunk_Manager::offer_gpu_generation(')

def ordered(source, first, second):
    a=source.find(first)
    b=source.find(second)
    return a>=0 and b>=0 and a<b

checks = {
 'public const read-only view': 'std::shared_ptr<const OptiCraft::Gpu_Claim_Read_View> gpu_claim_read_view()' in manager_h,
 'index lifetime stable in manager': 'std::make_shared<OptiCraft::Gpu_Claim_Read_View>()' in manager_h,
 'evicted roof invalidated before GPU authority grant': ordered(claim,'m_light_system.discard_evicted_roof(', 'm_gpu_claim_read_view->grant('),
 'owner grant after claim insertion': ordered(claim,'m_gpu_chunk_claims.emplace(', 'm_gpu_claim_read_view->grant(') and ordered(claim,'m_gpu_claim_read_view->grant(', 'return claim;'),
 'failed mirror grant rolls back': 'm_gpu_chunk_claims.erase(position);' in claim,
 'policy refusal revokes before erase': ordered(offer,'->revoke(', 'm_gpu_chunk_claims.erase(it);'),
 'prune revokes before erase': ordered(prune,'->revoke(', 'm_gpu_chunk_claims.erase(it);'),
 'emergency prune revokes before erase': ordered(drain,'->revoke(', 'm_gpu_chunk_claims.erase(it);'),
 'cancel revokes before erase': ordered(cancel,'->revoke(', 'm_gpu_chunk_claims.erase(position);'),
 'release revokes before erase': ordered(release,'->revoke(', 'm_gpu_chunk_claims.erase(position);'),
 'new world resets read view before generation flip': ordered(reset,'begin_generation(m_generation_id+1)', '++m_generation_id;'),
 'preparation queue retains stable read handle': 'claimView_(manager.gpu_claim_read_view())' in queue,
 'column retains stable read handle': 'claimView_(manager.gpu_claim_read_view())' in column,
 'overlay retains stable read handle': 'claimView_(manager.gpu_claim_read_view())' in overlay,
 'preparation queue reads only view for claim': 'claimView_->current(' in queue and 'manager_.gpu_chunk_claim_current(' not in queue,
 'column reads only view for claim': 'claimView_->current(' in column and 'manager_.gpu_chunk_claim_current(' not in column,
 'overlay reads only view for claim': 'claimView_->current(' in overlay and 'manager_.gpu_chunk_claim_current(' not in overlay,
 'view read uses lock': 'std::lock_guard lock(mutex_);' in body(view,'    bool current('),
 'stale revoke checks exact serial': 'it->second!=claim' in view or 'it->second.serial!=claim' in view,
 'view validates generation': 'generation_!=generation' in view,
 'all main claim-map mutations have corresponding publication': len(re.findall(r'm_gpu_chunk_claims\.erase\(',manager_cpp)) == len(re.findall(r'm_gpu_claim_read_view->revoke\(',manager_cpp)) + 1,
}
for label, ok in checks.items():print(('PASS' if ok else 'FAIL'),label)
print(f"{sum(checks.values())}/{len(checks)}")
raise SystemExit(0 if all(checks.values()) else 1)
