"""Structural contracts for owner-only recovery; not an in-game fault-injection test."""
from pathlib import Path
import sys
root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]
c = (root / 'src/world/chunks/Chunk_Manager.cpp').read_text()
h = (root / 'src/world/chunks/Chunk_Manager.h').read_text()
q = (root / 'src/utils/concurrency/Priority_Bucket_Queue.h').read_text()
w = c.split('void Chunk_Manager::worker_loop(')[1].split('bool Chunk_Manager::is_chunk_loaded')[0]
collect = c.split('void Chunk_Manager::collect_finished_mesh_jobs()')[1].split('void Chunk_Manager::rebuild_dirty_chunks()')[0]
validation = c.split('bool Chunk_Manager::queue_gpu_validation(')[1].split('void Chunk_Manager::clear_gpu_worldgen()')[0]
checks = {
    'retained priority publication': 'void push_retained(T& value, int priority)' in q and '->push_retained(value)' in q,
    'no allocating default mesh snapshot per loop': 'std::unique_ptr<Mesh_Job> pending_mesh;' in w and 'Mesh_Job mesh_job;' not in w,
    'snapshot exception boundary': 'try {\n        // Take a consistent world snapshot' in w and 'std::optional<World_File> world_file;' in w,
    'column progress before recovery': 'item.generation_id = 0;' in w and 'if (job.generation_id != 0)' in w,
    'region waiting list detached': 'ready = std::move(waiting->second)' in w,
    'region attempt identity': 'active->second.ticket == region_prep_job.attempt' in w and 'active->second.ticket != job.attempt' in c,
    'regional failures notify owner': 'fail_region_preparation(region_prep_job);' in w and 'publish_chunk_result({chunk.position, chunk.generation_id, nullptr});' in c,
    'optional cache write cannot discard generated chunk on allocation failure': 'catch (const std::bad_alloc&) {} }' in w and 'save_and_publish' in w,
    'GPU validation storage before ownership transfer': 'm_gpu_validation_pending.emplace_back();' in validation and 'm_gpu_validation_pending.back() = Gpu_Validation_Job' in validation,
    'GPU fallback preserves remaining builds': 'if (!build.chunk) continue; // already accepted' in w and 'publish_generation_job(item, job.priority, job.generation_id);' in w,
    'GPU fallback restores unaccepted build': 'build = std::move(std::get<Chunk_Build_Job>(item));' in c and 'm_pending_job_count.fetch_sub(1);\n            build = std::move' in c,
    'mesh failure distinct from empty geometry': 'bool failed = false;' in h and 'Mesh_Result failed{' in w,
    'failure processed after identity checks, before apply': 'if (result.failed)' in collect and collect.index('get_instance_id()') < collect.index('if (result.failed)') < collect.index('chunk->apply_mesh'),
    'retained mesh result publication': 'm_completed_mesh_jobs.push_retained(prioritized, priority)' in c and 'm_completed_urgent_mesh_jobs.push_retained(result)' in c,
    'cancel-aware retained job publication': 'if (m_stop_workers || generation != m_generation_id) return false;' in c and 'm_pending_jobs.push_retained(job, priority)' in c,
}
for name, ok in checks.items(): print(('PASS' if ok else 'FAIL'), name)
print(f'{sum(checks.values())}/{len(checks)} checks')
raise SystemExit(not all(checks.values()))
