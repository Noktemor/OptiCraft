from pathlib import Path
import sys
root=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
r=(root/'src/rendering/Renderer.cpp').read_text()
h=(root/'src/rendering/Renderer.h').read_text()
c=(root/'src/rendering/capture/Isometric_Capture.cpp').read_text()
init=r[r.index('bool Renderer::initialize_gpu_mesher()'):r.index('void Renderer::shutdown_gpu_mesher()')]
poll=r[r.index('void Renderer::poll_gpu_readbacks'):r.index('void Renderer::submit_gpu_batch')]
submit=r[r.index('void Renderer::submit_gpu_batch'):r.index('bool Renderer::debug_gpu_section_quads')]
prep=r[r.index('void Renderer::prepare_gpu_frame'):r.index('void Renderer::record_gpu_mesher_sample')]
checks={
'driver limit queried in mesher init':'GL_MAX_COMPUTE_WORK_GROUP_COUNT' in init,
'header/readback and dispatch bounded':'GL_Submission_Limits::batch_capacity' in init,
'low compute limit rejected':'m_gpu_batch_capacity == 0' in init,
'submission entry ring guard':'GL_Submission_Limits::can_submit' in submit,
'submission entry batch guard':'batch.size() == m_gpu_batch_capacity' in submit,
'urgent uses common budget':'submit_gpu_batch(urgent)' not in prep,
'urgent sort remains':'return pending_priority(a) < pending_priority(b)' in prep,
'capture partitions by legal capacity':'at += m_gpu_batch_capacity' in prep,
'capture checks stalled drain':'!drain_one()' in prep and 'wait_made_progress' in prep,
'capture only succeeds after all pending work':'!stalled && pending.empty() && m_gpu_readback_count == 0' in prep,
'capture aborts partial output':'gpu_sync_residency_complete()' in c and 'if (!complete)' in c,
'failed map retains completion':'Read::Retry) break;' in poll,
'failed fence retries safely':'if (!rb.fence) rb.fence = glFenceSync' in poll and 'if (!rb.fence) break;' in poll,
'first oversize payload cannot wrap budget':'remaining_budget(byte_budget, bytes)' in prep,
}
for name, ok in checks.items(): print(('PASS ' if ok else 'FAIL ')+name)
print(f'{sum(checks.values())}/{len(checks)} routes passed')
sys.exit(not all(checks.values()))
