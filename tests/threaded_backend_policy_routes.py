#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Integration contracts, not GPU execution. Supports preceding archive for A/B."""
from pathlib import Path
import argparse,zipfile
p=argparse.ArgumentParser();p.add_argument('--archive');a=p.parse_args();r=Path(__file__).resolve().parents[1];z=zipfile.ZipFile(a.archive) if a.archive else None
read=lambda n:z.read('OptiCraft/'+n).decode() if z else (r/n).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'));h=read('src/world/chunks/Chunk_Manager.h');c=read('src/world/chunks/Chunk_Manager.cpp');o=read('src/rendering/vulkan/streaming/OwnedWorldRuntime.h')
def part(s,x,y):
    i=s.find(x);j=s.find(y,i+len(x));return s[i:j] if i>=0 and j>=0 else ''
ctor=part(c,'Chunk_Manager::Chunk_Manager(','Chunk_Manager::~Chunk_Manager(');submit=part(c,'bool Chunk_Manager::try_submit_gpu_column(','bool Chunk_Manager::finish_gpu_cpu_fallback(');pump=part(c,'void Chunk_Manager::pump_gpu_worldgen()','void Chunk_Manager::disk_reader_loop(');bind=part(c,'void Chunk_Manager::set_vulkan_worldgen(','void Chunk_Manager::set_vulkan_primary(');candidate=part(c,'bool Chunk_Manager::gpu_generation_candidate(','void Chunk_Manager::prune_gpu_generation_claims(');u=part(g,'void Game::update_gameplay(','Gameplay_Step_Request Game::capture_gameplay_step(')
checks={
 'immutable legacy policy before workers': 'const bool m_legacy_gpu_worldgen_allowed' in h and 'm_legacy_gpu_worldgen_allowed(allow_legacy_gpu_worldgen || graphics_owned_legacy_worldgen)' in ctor and ctor.find('if (!m_legacy_gpu_worldgen_allowed)')<ctor.find('start_workers()') and 'if (!m_legacy_gpu_worldgen_allowed)' in ctor,
 'forced GPU setting cannot bypass owner policy': 'm_gpu_force = false;' in ctor and ctor.find('if (!m_legacy_gpu_worldgen_allowed)')>ctor.find('std::getenv("OPTICRAFT_GPU_WORLDGEN")'),
 'admission rejected before packing': 'if (!m_legacy_gpu_worldgen_allowed || !m_legacy_gpu_service.accepting()) return false;' in submit and submit.index('if (!m_legacy_gpu_worldgen_allowed ||')<submit.index('extract_gpu_material_columns'),
 'legacy dispatch/poll only on graphics owner or its protected Vulkan loan': 'if (!m_legacy_gpu_worldgen_allowed || !m_legacy_gpu_service.service()) return;' in pump and '!m_legacy_gpu_service.service(loan)) return;' in pump and 'chunks->lend_vulkan_worldgen(submission_worker->driverId())' in g,
 'Vulkan material runtime bound only by graphics owner': 'if (!m_legacy_gpu_worldgen_allowed || !m_legacy_gpu_service.is_owner()) return;' in bind and bind.index('if (!m_legacy_gpu_worldgen_allowed ||')<bind.index('m_vk_worldgen_runtime=runtime'),
 'both manager construction paths inherit policy':g.count('std::make_unique<Chunk_Manager>(')==2 and g.count('m_simulation_backend_policy.allow_legacy_gpu_worldgen()')==2 and g.count('m_simulation_backend_policy.graphics_owned_legacy_worldgen()')==2,
 'worker gate checks backend policy and legacy admission': 'm_simulation_backend_policy.worker(step.view.vulkan)' in u and 'legacy_gpu_worldgen_allowed()' in u and '!m_chunk_manager_ptr->legacy_gpu_worldgen_graphics_owned()' in u,
 'separate Vulkan override': 'OPTICRAFT_EXPERIMENTAL_VULKAN_SIMULATION_THREAD' in g and 'OPTICRAFT_EXPERIMENTAL_SIMULATION_THREAD' in g,
 'far producer policy independent of legacy GPU flag':bool(candidate) and 'm_gpu_disabled' not in candidate and 'm_legacy_gpu_worldgen_allowed' not in candidate and 'request_gpu_generation_producer' in o,
 'diagnostic sequential path remains': 'advance_gameplay_simulation(step);' in u and 'park_simulation_for_lifecycle()' in u,
 'test stall applies to Vulkan too': 'if (test_stall_ms && m_application_ptr->is_playing())' in g,
}
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
