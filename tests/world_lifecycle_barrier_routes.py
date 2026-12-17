#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Static route checks. Optional baseline ZIP; not an executed Game."""
from pathlib import Path
import sys,zipfile
root=Path(__file__).resolve().parents[1]
if len(sys.argv)>1:
    z=zipfile.ZipFile(sys.argv[1]);read=lambda p:z.read('OptiCraft/'+p).decode()
else:read=lambda p:(root/p).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'));h=read('src/core/game/Game.h');w=read('src/core/game/Simulation_Worker.h');d=read('src/core/game/Dimension_Transition.h')
def body(start,end):
    if start not in g:return ''
    i=g.index(start);return g[i:g.find(end,i)] if end in g[i:] else g[i:]
def before(s,a,b):return a in s and b in s and s.index(a)<s.index(b)
park='park_simulation_for_lifecycle()';stop='stop_simulation_for_shutdown()'
shutdown=body('void Game::shutdown()','void Game::set_gameplay_input_active(')
load=body('bool Game::load_world(','void Game::setup_world_objects(')
process=body('void Game::process_dimension_transition()','Dimension_Transition::Result Game::perform_dimension_switch(')
checks={
 'Game owns worker': 'Simulation_Worker m_simulation_worker;' in h,
 'park pumps graphics rendezvous': 'm_simulation_worker.park_and_drain([this]{pump_simulation_graphics_rendezvous();})' in g,
 'stop pumps graphics rendezvous': 'm_simulation_worker.stop_and_drain([this]{pump_simulation_graphics_rendezvous();})' in g,
 'park before saving live objects':before(body('bool Game::save_world()','bool Game::close_world()'),park,'m_world_session.reload_incomplete()'),
 'park before close checks world':before(body('bool Game::close_world()','bool Game::delete_world('),park,'is_world_loaded()'),
 'park before teardown invalidates frames':before(body('void Game::teardown_world()','bool Game::save_world()'),park,'m_frame_view.invalidate()'),
 'park before load checks old world':before(load,park,'is_world_loaded()'),
 'load excludes previous frame and load wall time':'m_sim_frame_delta=0.;' in body('void Game::activate_world_payload(', 'void Game::setup_world_objects(') and ('m_frame_clock.rebase(glfwGetTime());' if 'm_frame_clock.rebase(glfwGetTime());' in g else 'm_last_frame_time=glfwGetTime();') in load,
 'park before dimension reload clears resources':before(body('void Game::reload_world(','void Game::register_tick_systems()'),park,'m_iso_capture_ptr.reset()'),
 'park before Vulkan detach':before(body('Game::switch_to_opengl()','void Game::shutdown()'),park,'m_minimap_gpu_tiles.reset()'),
 'stop before audio and GPU teardown':before(shutdown,stop,'m_audio.shutdown()') and before(shutdown,stop,'m_vulkan_graphics_world.stop()'),
 'worker failure denies shutdown checkpoint':'simulation_healthy && save_world()' in shutdown,
 'dimension notification checked before park and consumed after':before(process,'m_world_session.transition().pending()',park) and before(process,park,'m_tick.in_tick()') and before(process,park,'m_world_session.transition().take()'),
 'dimension notification is atomic':'std::atomic<bool> published_' in d and 'published_.load(std::memory_order_acquire)' in d and 'published_.store(true,std::memory_order_release)' in d,
 'drain pumps outside worker wait':'while (!quiescent())' in w and 'pump();\n            wait_quiescent_for' in w,
 'self-wait is rejected':'thread_.get_id() == std::this_thread::get_id()' in w,
 'frame failure check has no mutex':'m_simulation_worker.has_failed()' in g and 'failed_.load(std::memory_order_acquire)' in w,
}
for name,good in checks.items():print(('PASS ' if good else 'FAIL ')+name)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
