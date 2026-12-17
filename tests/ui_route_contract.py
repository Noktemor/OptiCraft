#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Source wiring assertions; NOT a replacement for running the full game."""
import pathlib
import re
import sys

root = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[1]
app = (root / 'src/core/app/Application.cpp').read_text()
game = read_game_sources(root)
header = (root / 'src/core/game/Game.h').read_text()
checks = {
    'game exposes a dedicated GUI dispatcher': 'void process_ui_actions(int width,int height);' in header,
    'simulation owner drains GUI actions before ticks':
        'game.process_ui_actions(' not in app and
        game.index('process_ui_actions(step.view.width,step.view.height)') < game.index('m_tick.run_frame(step.elapsed)'),
    'public inventory click is sent to inbox':
        bool(re.search(r'void Game::inventory_click\(bool right\)\s*\{\s*post_ui_action\(', game)),
    'public container click is sent to inbox':
        bool(re.search(r'void Game::container_click\(bool right\)\s*\{\s*post_ui_action\(', game)),
    'inventory hit testing reads captured cursor':
        bool(re.search(r'void Game::apply_inventory_click\([^)]*\)\s*\{.*?action\.cursor_x, action\.cursor_y', game, re.S)),
    'container hit testing reads captured cursor':
        bool(re.search(r'void Game::apply_container_click\([^)]*\)\s*\{.*?action\.cursor_x, action\.cursor_y', game, re.S)),
    'inventory shift modifier comes from action':
        'const bool shift = !right && action.shift;' in game,
    'window resize prevents hitting another slot':
        'action.width != width' in game,
    'inventory close invalidates queued input':
        bool(re.search(r'void Game::on_inventory_closed\(\)\s*\{\s*m_ui_actions\.reset_session\(\)', game)),
    'container close invalidates queued input':
        bool(re.search(r'void Game::close_container\(\)\s*\{[^}]*?if\s*\(!m_container_session\.close\(.*?\)\)\s*\{[^}]*?return;\s*\}\s*m_ui_actions\.reset_session\(\);', game, re.S)),
    'world teardown invalidates queued input':
        bool(re.search(r'void Game::teardown_world\(\)\s*\{.*?m_ui_actions\.reset_session', game, re.S)),
    'UI route uses a separate queue instead of tick event bus':
        'Simulation_Ui_Action_Inbox m_ui_actions;' in header,
}
for name, good in checks.items():
    print(('PASS ' if good else 'FAIL ') + name)
print(f'RESULT {sum(checks.values())}/{len(checks)}')
sys.exit(0 if all(checks.values()) else 1)
