#!/usr/bin/env python3
from game_source_files import read_game_sources
from pathlib import Path
import argparse,zipfile
p=argparse.ArgumentParser();p.add_argument('--archive');args=p.parse_args();r=Path(__file__).resolve().parents[1];z=zipfile.ZipFile(args.archive) if args.archive else None
read=lambda n:z.read('OptiCraft/'+n).decode() if z else (r/n).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'));h=read('src/core/game/Game.h');a=read('src/core/app/Application.cpp');f=read('src/core/game/Game_Ui_Frame.h');i=read('src/input/Simulation_Input_Inbox.h');pframe=read('src/rendering/vulkan/streaming/VulkanPreparedChunkFrame.h')
def part(s,x,y):
    at=s.find(x);end=s.find(y,at+len(x));return s[at:end] if at>=0 and end>=0 else ''
u=part(g,'void Game::update_gameplay(','Gameplay_Step_Request Game::capture_gameplay_step(');sim=part(g,'bool Game::advance_gameplay_simulation(','void Game::sample_simulation_telemetry(');run=part(g,'void Game::run()','bool Game::minimap_panel_open()');drag=part(g,'void Game::inventory_release()','void Game::apply_inventory_release(');playing=part(a,'class State_Playing','class State_Iso_Capture');settings=part(a,'class State_Settings_Menu','Application::Application(')
diag_name='src/rendering/vulkan/core/Vulkan_Frame_Telemetry.cpp'
diag=read(diag_name) if (diag_name in {n.removeprefix('OptiCraft/') for n in z.namelist()} if z else (r/diag_name).is_file()) else ''
checks={
 'no frontend dispatch of live UI or gameplay mutations': 'game.process_ui_actions(' not in playing and 'game.process_gameplay_frame_commands(' not in playing and 'dispatch_gameplay_step(' in sim,
 'owner drains UI before scheduler including on pause':'process_ui_actions(step.view.width,step.view.height)' in sim and sim.index('process_ui_actions(step.view.width,step.view.height)')<sim.index('if (!step.active)'),
 'owner cancels pending tick inputs on gate closure':'cancel_pending_tick_input(step.view.look)' in sim and 'm_live.look = m_live.action_look = look;' in i,
 'frontend publishes current input gate':'m_frontend_input_active.store(active,std::memory_order_release)' in g and 'm_frontend_input_active.load(std::memory_order_acquire)' in sim,
 'frontend drag reads displayed value only':'m_frame_input_targets.shown().panel.inventory_dragging' in drag and 'm_inventory_drag_origin' not in drag and 'inventory_dragging=panel.inventory_dragging' in f,
 'owner scope protects non-tick teleport and interpolation':'owner_scope(m_in_simulation_step)' in sim and 'if (!simulation_owns_view()) publish_frame_view();' in g and 'if (!simulation_owns_view()) m_camera_ptr->set_position' in g,
 'graphics reads prepared diagnostics from immutable frame':('const auto prepared=m_vulkan_chunk_capture.exchange().acquire();' in run or ('m_vulkan_chunk_capture.exchange(), m_frame_clock.stats()' in run and 'const auto prepared=prepared_exchange.acquire();' in diag)) and 'm_vulkan_chunk_capture.m_cache' not in run+diag and 'size_t selectionCapacity=0, pending=0;' in pframe,
 'settings and isometric overlays park before world use':'park_for_frontend_overlay()' in settings and 'if (!park_for_frontend_overlay()) return false;' in g,
 'opt-in production worker route for each backend':'OPTICRAFT_EXPERIMENTAL_SIMULATION_THREAD' in g and 'OPTICRAFT_EXPERIMENTAL_VULKAN_SIMULATION_THREAD' in g and 'if (m_simulation_backend_policy.worker(step.view.vulkan)' in u and 'm_simulation_worker.start(' in u,
 'actual Game step in worker callback':'advance_gameplay_simulation(request);' in u and 'm_simulation_worker.resume(step)' in u and 'm_simulation_worker.submit(step)' in u,
 'paused step does not park worker but transition does':'return !m_world_session.transition().pending();' in u and 'if (m_world_session.transition().pending()) return;' in u,
 'old backend path preserved':'advance_gameplay_simulation(step);' in u and 'm_experimental_worker_started && !park_simulation_for_lifecycle()' in u,
 'debug file avoids live traversal during worker execution':'debug_command_world_ready()' in run and 'if (m_simulation_worker.quiescent()) return get_world_load_progress() >= 1.0f;' in g and 'return frame && frame->command_world_ready;' in g,
 'cursor observes acknowledgement across frames':'m_last_panels.minimap!=after.minimap' in playing and playing.count('sync_panel_cursor(game)')>=2,
 'identical test stall is frontend-only':'OPTICRAFT_TEST_RENDER_STALL_MS' in run and 'if (test_stall_ms && m_application_ptr->is_playing())' in run and 'sleep_for(std::chrono::milliseconds(test_stall_ms))' in run,
}
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
