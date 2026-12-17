from game_source_files import read_game_sources
from pathlib import Path
import sys
r=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
s=read_game_sources(Path(__file__).resolve().parents[1]);a=(r/'src/core/app/Application.cpp').read_text()
f=s.split('void Game::handle_gameplay_input() {',1)[1].split('bool Game::process_gameplay_frame_commands()',1)[0].split('void Game::set_gameplay_input_active(',1)[0]
c=s.split('bool Game::apply_gameplay_frame_commands(',1)[-1].split('void Game::set_gameplay_input_active(',1)[0]
checks={
'frontend posts values':'m_gameplay_inputs.post(ticket,frame)' in f,
'frontend no world mutations':all(x not in f for x in ('m_minimap.','m_mobs.','m_inventory_ptr','m_day_night_cycle.','cycle_game_mode()','m_show_debug_hud')),
'consumer no GLFW input or cursor':all(x not in c for x in ('m_input_ptr','GLFW_KEY','set_gameplay_input_active','m_camera_ptr')),
'hotbar applied by owner':'frame.apply_hotbar(*m_inventory_ptr)' in c,
'ride applied by owner':'m_mobs.set_ride_input(ride)' in c and
'm_mobs.request_dismount()' in s.split('bool Game::process_gameplay_frame_commands()')[1].split('bool Game::apply_gameplay_frame_commands')[0],
'ride reads latest look and monotonic hold time':'m_gameplay_inputs.ride_levels()' in c and
'levels.look.front' in c and 'levels.ctrl_held_seconds' in c,
'map commands applied by owner':'m_minimap.add_waypoint' in c and 'm_minimap.remove_nearest' in c,
'world and dimension barriers':all('m_gameplay_inputs.reset();' in s.split(a0)[1].split(a1)[0]
for a0,a1 in (('void Game::teardown_world()', 'bool Game::save_world()'),('void Game::reload_world(', 'void Game::register_tick_systems()'))),
'UI gate cancels pending':'[this]{m_gameplay_inputs.reset();}' in s and 'dispatch_gameplay_step(step.active,step.player_actions' in s,
'owner drain before simulation gate': 'game.process_gameplay_frame_commands()' not in a and '[this]{return process_gameplay_frame_commands();}' in s and s.index('dispatch_gameplay_step(step.active,step.player_actions')<s.index('m_tick.run_frame(step.elapsed)'),
'cursor frontend only':'m_last_panels.minimap!=after.minimap' in a and 'game.set_gameplay_input_active(!m_is_paused&&!after.inventory&&!after.container&&!game.is_chat_open()&&!after.minimap);' in a,
}
for n,ok in checks.items():print(('PASS ' if ok else 'FAIL ')+n)
print(f'RESULT {sum(checks.values())}/{len(checks)}');sys.exit(not all(checks.values()))
