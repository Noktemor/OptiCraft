#!/usr/bin/env python3
from game_source_files import read_game_sources
from pathlib import Path
import sys,zipfile
root=Path(__file__).resolve().parents[1]
z=zipfile.ZipFile(sys.argv[1]) if len(sys.argv)>1 else None
read=lambda p:z.read('OptiCraft/'+p).decode() if z else (root/p).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'))
def body(a,b):
    i=g.find(a);j=g.find(b,i+len(a));return g[i:j] if i>=0 and j>i else ''
front=body('Gameplay_Step_Request Game::capture_gameplay_step(','bool Game::advance_gameplay_simulation(')
sim=body('bool Game::advance_gameplay_simulation(','void Game::sync_gameplay_camera(')
update=body('void Game::update_gameplay(','void Game::reset_audio_world(')
world=body('void Game::publish_world_frame(','void Game::publish_vulkan_chunk_sources(')
frame=g.split('void Game::publish_frame_view(const Gameplay_Step_View&',1)[1].split('\n}\n',1)[0]
physics=body('void Game::tick_player_physics(','void Game::tick_player_actions(')
audio=g.split('void Game::tick_audio(',1)[1].split('\n}\n',1)[0]
entity=(g.split('void Game::publish_entity_frame() {',1)[1].split('\n}\n',1)[0]
        if 'void Game::publish_entity_frame()' in g else body('m_tick.add("entity_frame_publish"','m_tick.add("audio"'))
minimap=body('m_tick.add("minimap"','m_tick.add("entity_frame_publish"')
checks={
'frontend captures one value and latches before step':bool(front) and 'Gameplay_Step_View::capture(*m_camera_ptr,*m_window_ptr)' in front and 'latch_tick_input(step.player_actions, step.view.look)' in front and 'm_tick.run_frame' not in front,
'owner consumes explicit elapsed not frontend field':bool(sim) and 'm_tick.run_frame(step.elapsed)' in sim and 'm_sim_frame_delta' not in sim,
'owner does not access live Camera or Window directly':bool(sim) and not any(x in sim for x in ('m_camera_ptr','m_window_ptr','glfw','latch_tick_input')),
'owner publishes both paths from same capture':sim.count('publish_frame_view(step.view)')==2 and sim.count('publish_world_frame(step.view)')==2,
'paused owner continues collecting chunks and pauses clock': 'm_tick.pause();' in sim and 'collect_finished_mesh_jobs()' in sim,
'frontend camera position derived from published logical eye':'advance_gameplay_simulation(step);' in update and 'sync_gameplay_camera();' in update and 'm_render_frame.acquire()' in body('void Game::sync_gameplay_camera(','void Game::reset_audio_world('),
'world frame uses captured viewport and backend':bool(world) and 'if (!view.vulkan)' in world and 'float(view.width) / float(view.height)' in world and 'm_window_ptr' not in world,
'player frame uses captured projection and backend':bool(frame) and 'frame.fov = view.fov' in frame and 'frame.front = view.look.front' in frame and 'view.vulkan' in frame and 'm_camera_ptr' not in frame and 'm_window_ptr' not in frame,
'physics no longer writes camera':bool(physics) and 'm_camera_ptr' not in physics,
'audio probes logical eye':bool(audio) and ('auto eye=tick_player_eye()' in audio or '.eye = tick_player_eye()' in audio) and 'm_camera_ptr' not in audio,
'minimap angle metadata uses captured view':bool(minimap) and 'm_simulation_step_view.look.yaw' in minimap and 'm_camera_ptr' not in minimap,
'entity backend uses captured value only': 'if(m_simulation_step_view.vulkan)' in entity and 'm_vulkan_game_mirror' not in entity,
}
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');sys.exit(not all(checks.values()))
