#!/usr/bin/env python3
from game_source_files import read_game_sources
from pathlib import Path
import argparse,zipfile
p=argparse.ArgumentParser();p.add_argument('--archive',type=Path);a=p.parse_args();root=Path(__file__).resolve().parents[1];z=zipfile.ZipFile(a.archive) if a.archive else None
read=lambda n:z.read('OptiCraft/'+n).decode() if z else (root/n).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'));exchange=read('src/core/game/Game_Frame_Exchange.h');h=read('src/hud/Hud.cpp');f=g[g.index('void Game::render_gameplay('):g.index('bool Game::start_iso_capture(')];pub=g[g.index('void Game::publish_frame_view('):g.index('void Game::reset_player_interpolation(')];hot=h[h.index('void Hud::draw_hotbar('):h.index('void Hud::draw_vignette(')]
checks={
'frontend orientation only; retained simulation position':'m_camera_ptr->get_position()' not in f and 'frame_view->visual_feet' in f and 'm_camera_ptr->get_front()' in f,
'presentation uses current projection and tick captures its own view':'glm::lookAt(camera_position,camera_position+camera_front,camera_up)' in f and 'm_camera_ptr->get_projection_matrix(aspect_ratio)' in f and 'frame.fov = view.fov' in pub and 'Gameplay_Step_View::capture(*m_camera_ptr,*m_window_ptr)' in pub,
'no live Inventory in main render':'m_inventory_ptr' not in f and 'minimap_item_allowed()' not in f,
'hotbar built by publisher':'frame.hotbar[i] = make_hud_slot(slot)' in pub and 'frame_view->hotbar' in f,
'no live Day_Night_Cycle in render':'m_day_night_cycle' not in f,
'no live Weather in render':'m_weather' not in f,
'nether sky captured at owner':'get_nether_biome(' in pub and 'get_nether_biome(' not in f,
'no live block interaction in render':'m_block_interaction_ptr' not in f,
'copper probe captured by publisher':'target.copper_signal=m_logic.wire_signal(p)' in pub and 'm_logic.wire_signal(' not in f,
'no temporary hotbar vectors in main renderer':'std::vector<Hud_Inventory_Slot> hotbar' not in f,
'no temporary hotbar vectors in HUD':'std::vector<' not in hot and 'slots.first(visible)' in hot,
 'render advances pose using its own monotonic clock':'frame_view->visual_pose_at(Game_Frame_View::Clock::now())' in f and 'now - visual_sample_time' in exchange,
'pose interpolation does not predict future movement':'elapsed >= visual_remaining_seconds' in exchange and 'return completed;' in exchange,
'only active steps publish a timed interval':'if (step_time && m_tick.speed() > 0.0f)' in pub and 'publish_frame_view(step.view, step_time);' in g and 'publish_frame_view(step.view);' in g,
'GL and Vulkan player body follow the same presentation offset':'glm::translate(glm::mat4(1.f),player_model_offset)' in f and all(f'draw.pose.model[{i}]+=player_model_offset.{axis}' in f for i,axis in [(12,'x'),(13,'y'),(14,'z')]),
'one published frame for all new data':f.count('m_render_frame.acquire()')==1 and 'render_frame->game' in f and 'm_frame_view.acquire()' not in f and pub.count('m_frame_view.publish(')==1,
}
for name,ok in checks.items():print(('PASS ' if ok else 'FAIL ')+name)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
