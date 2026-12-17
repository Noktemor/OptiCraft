#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Source-contract checks for Game's camera/simulation boundary.

This is NOT a substitute for a full OpenGL/Vulkan build. Tests only narrow
integration points to catch accidental direct Camera reads in tick actions.
"""
from pathlib import Path
import sys
root=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
s=read_game_sources(root)
h=(root/'src/core/game/Game.h').read_text()
checks=[]
def check(name,condition):
    checks.append((name,bool(condition)))
def body(start,end):
    a=s.find(start)
    b=s.find(end,a+len(start)) if a>=0 else -1
    return s[a:b] if a>=0 and b>=a else ''
update=body('void Game::update_gameplay(', 'void Game::reset_audio_world(')
physics=body('void Game::tick_player_physics(', 'void Game::tick_player_actions(')
actor_file=root/'src/entities/player/Player_Actions.cpp'
actor=actor_file.read_text() if actor_file.exists() else ''
actions=body('void Game::tick_player_actions(', 'bool Game::flush_broken_block_effects(')
refresh=body('m_tick.add("target_refresh"', 'm_tick.add("minimap"')
check('Camera is captured into a value before ticking', 'Gameplay_Step_View::capture(*m_camera_ptr,*m_window_ptr)' in update and 'latch_tick_input(step.player_actions, step.view.look)' in update and 'm_tick.run_frame(step.elapsed)' in update)
check('Physics reads latched direction', 'tick_look_front()' in physics and 'tick_look_right()' in physics)
check('Physics does not read Camera orientation', 'm_camera_ptr->get_front()' not in physics and 'm_camera_ptr->get_right()' not in physics)
check('Player actions use look belonging to click', 'tick_action_front()' in actions and 'm_camera_ptr->get_front()' not in actions)
check('Player actions use simulation-owned eye', ('const glm::vec3 eye = tick_player_eye()' in actions or '.eye = tick_player_eye()' in actions))
check('Post-tick targeting uses tick snapshot', 'tick_look_front()' in refresh and 'm_camera_ptr->get_front()' not in refresh)
check('Tool impulse uses click direction', ('apply_impulse(tick_action_front()' in s or ('m_player_actions.apply_tool_impulse(input, actor)' in actions and 'apply_impulse(input.forward, speed)' in actor)))
check('No tick snapshot stores a Camera pointer', 'glm::vec3 tick_action_front() const;' in h)
frontend=body('void Game::handle_gameplay_input()', 'void Game::set_gameplay_input_active(')
check('GLFW gameplay input no longer writes Player movement', 'm_player_ptr->set_movement_input(' not in frontend)
check('Movement is still applied by authoritative physics tick', 'm_player_ptr->set_movement_input(move, tick_look_front(), tick_look_right())' in physics)
chat=body('void Game::open_chat(', 'void Game::close_chat(')
check('Chat UI never writes Player movement directly', 'm_player_ptr->set_movement_input(' not in chat)
for n,okay in checks:
    print(('PASS ' if okay else 'FAIL ')+n)
print(f'RESULT {sum(ok for _,ok in checks)}/{len(checks)}')
sys.exit(0 if all(ok for _,ok in checks) else 1)
