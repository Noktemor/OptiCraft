#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Static integration checks: use --archive for the unmodified baseline."""
from pathlib import Path
import argparse,zipfile
p=argparse.ArgumentParser();p.add_argument('--archive');a=p.parse_args();r=Path(__file__).resolve().parents[1];z=zipfile.ZipFile(a.archive) if a.archive else None
read=lambda n:z.read('OptiCraft/'+n).decode() if z else (r/n).read_text()
c=read('src/world/chunks/Chunk_Manager.cpp');g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'));h=read('src/world/chunks/Chunk_Manager.h');p=read('src/core/game/Simulation_Backend_Policy.h')
def part(s,x,y):
    i=s.find(x);j=s.find(y,i+len(x));return s[i:j] if i>=0 and j>=0 else ''
ctor=part(c,'Chunk_Manager::Chunk_Manager(','Chunk_Manager::~Chunk_Manager(')
submit=part(c,'bool Chunk_Manager::try_submit_gpu_column(','bool Chunk_Manager::finish_gpu_cpu_fallback(')
collect=part(c,'void Chunk_Manager::collect_finished_chunks()','void Chunk_Manager::collect_finished_mesh_jobs()')
return_cpu=part(c,'void Chunk_Manager::return_stalled_gpu_pending_to_cpu()','void Chunk_Manager::pump_gpu_worldgen()')
pump=part(c,'void Chunk_Manager::pump_gpu_worldgen()','void Chunk_Manager::disk_reader_loop(')
bind=part(c,'void Chunk_Manager::set_vulkan_worldgen(','void Chunk_Manager::set_vulkan_primary(')
clear=part(c,'void Chunk_Manager::clear_gpu_worldgen()','void Chunk_Manager::pump_gpu_worldgen()')
update=part(g,'void Game::update_gameplay(','Gameplay_Step_Request Game::capture_gameplay_step(')
checks={
 'both construction paths request split GPU service':g.count('m_simulation_backend_policy.graphics_owned_legacy_worldgen()')==2,
 'split world actually permits legacy GPU': 'allow_legacy_gpu_worldgen || graphics_owned_legacy_worldgen' in ctor,
 'GPU off/force policy retained': 'std::getenv("OPTICRAFT_GPU_WORLDGEN")' in ctor and 'm_gpu_force = setting == "force"' in ctor,
 'graphics owner pump after worker submission': 'm_chunk_manager_ptr->service_graphics_worldgen()' in update and update.find('m_simulation_worker.submit(step)')<update.find('m_chunk_manager_ptr->service_graphics_worldgen()'),
 'simulation collects CPU results without GPU pump': 'if (m_legacy_gpu_service.is_owner()) pump_gpu_worldgen();' in collect and 'else return_stalled_gpu_pending_to_cpu();' in collect,
 'pump checks graphics owner before active batch': 'm_legacy_gpu_service.service()' in pump and pump.find('m_legacy_gpu_service.service()')<pump.find('m_gpu_active'),
 'fresh service checked twice before GPU admission': submit.count('m_legacy_gpu_service.accepting()')==2,
 'GPU limit still two':submit.count('m_gpu_inflight.load() >= 2')==2,
 'stale pending fallback locks both queues': 'std::scoped_lock lock(m_job_mutex, m_gpu_queue_mutex)' in return_cpu and return_cpu.count('m_legacy_gpu_service.accepting()')==2,
 'CPU fallback leaves active GPU alone': 'return_legacy_gpu_pending(m_gpu_pending' in return_cpu and 'm_gpu_active' not in return_cpu,
 'fallback batch is never dispatched again': 'if (batch.cpu_fallback ||' in pump,
 'Vulkan borrowed runtime only on owner': 'm_legacy_gpu_service.is_owner()' in bind,
 'world clear resets heartbeat': 'm_legacy_gpu_service.reset()' in clear,
 'legacy pump remains available during load/capture': 'm_legacy_gpu_service.is_owner()' in collect and 'pump_gpu_worldgen()' in collect,
}
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
