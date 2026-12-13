#!/usr/bin/env python3
import argparse
from pathlib import Path
p=argparse.ArgumentParser()
p.add_argument('--project', type=Path, required=True)
args=p.parse_args()
r=args.project
manager_h=(r/'src/world/chunks/Chunk_Manager.h').read_text()
manager_cpp=(r/'src/world/chunks/Chunk_Manager.cpp').read_text()
preparer=(r/'src/world/generation/OwnedWorldgenPreparationQueue.h').read_text()
producer=(r/'src/rendering/vulkan/streaming/OwnedColumnProducer.h').read_text()
overlay=(r/'src/rendering/vulkan/streaming/PreparedOwnedOverlayProducer.h').read_text()
checks={
    'claim mailbox included': 'Gpu_Claim_Cancel_Inbox.h' in manager_h,
    'foreign producer method declared': 'defer_gpu_chunk_claim_cancel(' in manager_h,
    'safe foreign ingress implementation': 'm_gpu_claim_cancel_inbox.submit(' in manager_cpp,
    'only owner drain calls cancel method': 'cancel_gpu_chunk_claim({r.x,r.y,r.z},r.claim)' in manager_cpp,
    'strict world epoch match': 'r.generation==m_generation_id' in manager_cpp,
    'owner drains before normal player update': 'drain_deferred_gpu_claim_cancels();' in manager_cpp.split('void Chunk_Manager::update_player_position(',1)[1].split('if (capture_active())',1)[0],
    'owner drains on world reload': 'drain_deferred_gpu_claim_cancels(true);' in manager_cpp.split('void Chunk_Manager::prepare_for_reload() {',1)[1].split('\n}',1)[0],
    'bounded regular tick slice': 'take_for_tick()' in manager_cpp,
    'unbounded detach drain': 'take_all()' in manager_cpp,
    'owner drains on clear': 'drain_deferred_gpu_claim_cancels(true);' in manager_cpp.split('void Chunk_Manager::clear() {',1)[1].split('\n}',1)[0],
    'preparation queue has no synchronous cancel': '.cancel_gpu_chunk_claim(' not in preparer,
    'column producer has no synchronous cancel': '.cancel_gpu_chunk_claim(' not in producer,
    'overlay producer has no synchronous cancel': '.cancel_gpu_chunk_claim(' not in overlay,
    'all three producers use inbox': all('.defer_gpu_chunk_claim_cancel(' in s for s in (preparer,producer,overlay)),
    'claims still protected by exact serial': 'if (!gpu_chunk_claim_current(position,claim)' in manager_cpp,
    'bound claims not canceled': 'm_gpu_chunk_claims.at(position).bound) return false;' in manager_cpp,
}
for desc,ok in checks.items():print(('PASS' if ok else 'FAIL'),desc)
print(f'{sum(checks.values())}/{len(checks)}')
raise SystemExit(0 if all(checks.values()) else 1)
