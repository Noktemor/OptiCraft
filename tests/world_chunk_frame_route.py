#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Static wiring checks: never a substitute for a full graphics build."""
from pathlib import Path
import sys
root=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
game=read_game_sources(root)
head=(root/'src/core/game/Game.h').read_text()
exchange=(root/'src/core/game/Game_World_Frame_Exchange.h').read_text() if (root/'src/core/game/Game_World_Frame_Exchange.h').exists() else ''
render=game[game.index('void Game::render_gameplay('):]
producer=game[game.index('void Game::publish_world_frame('):game.index('void Game::publish_frame_view()')] if 'void Game::publish_world_frame(' in game else ''
paused=game[game.index('void Game::update_gameplay('):game.index('void Game::tick_audio(')]
checks={
    'immutable world exchange available':'class Game_World_Frame_Exchange final' in exchange,
    'atomic handle publish':'current_.store(std::make_shared<const Snapshot>' in exchange,
    'world generation advanced on invalidate':'++generation_' in exchange,
    'retained membership shared':'ResidentHandle residents' in exchange,
    'world exchange owned by Game':'World_Frame_Exchange m_world_frame;' in head,
    'resident list created by game update':'get_vulkan_resident_chunks()' in producer,
    'only world owner calls resident cache':'get_vulkan_resident_chunks()' not in render,
    'renderer uses immutable membership handle':'world_frame->residents' in render,
    'no live chunk mesh pointers in snapshot':'value.meshes = nullptr;' in producer,
    'resident list changes tracked by epoch':'m_world_resident_epoch = epoch;' in producer,
    'unchanged epochs do not copy resident list':'m_world_frame_last_tick == tick' in producer,
    'block lights collected by world owner':'collect_visual_block_lights(' in producer,
    'block lights not queried in render':'collect_visual_block_lights(' not in render,
    'renderer uses captured lights':'world_frame->local_lights' in render,
    'simulation-active path publishes':'publish_world_frame(step.view);' in paused,
    'paused path refreshes world snapshot':paused.count('publish_world_frame(step.view);')>=2,
    'world teardown invalidates': 'm_world_frame.invalidate();' in game[game.index('void Game::teardown_world()'):game.index('bool Game::save_world()')],
    'dimension reload invalidates':'m_world_frame.invalidate();' in game[game.index('void Game::reload_world('):game.index('void Game::register_tick_systems()')],
    'Vulkan feed now consumes immutable prepared payload':'acceptPreparedFrame(*chunk_source' in render and 'acceptFrame(renderable, *m_chunk_manager_ptr' not in render,
}
for name,ok in checks.items():print(('PASS ' if ok else 'FAIL ')+name)
print('RESULT %d/%d' % (sum(checks.values()),len(checks)))
raise SystemExit(0 if all(checks.values()) else 1)
