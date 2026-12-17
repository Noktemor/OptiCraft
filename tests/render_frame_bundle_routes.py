#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Integration contracts for the completed-step publication boundary."""
from pathlib import Path
import argparse, zipfile
p=argparse.ArgumentParser();p.add_argument('--archive');a=p.parse_args()
root=Path(__file__).resolve().parents[1];z=zipfile.ZipFile(a.archive) if a.archive else None
def read(n):
    try:return z.read('OptiCraft/'+n).decode() if z else (root/n).read_text()
    except (FileNotFoundError,KeyError):return ''
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'));h=read('src/core/game/Game.h');e=read('src/core/game/Game_Render_Frame_Exchange.h')
def part(x,y):
    start=g.find(x);end=g.find(y,start+len(x));return g[start:end] if start>=0 and end>=0 else ''
r=part('void Game::render_gameplay(','bool Game::start_iso_capture(')
s=part('bool Game::advance_gameplay_simulation(','void Game::sample_simulation_telemetry(')
c=part('void Game::commit_render_frame(','void Game::reset_player_interpolation(')
checks={
 'immutable atomic render bundle': 'std::atomic<Handle> current_' in e and 'std::make_shared<const Snapshot>' in e,
 'owned by Game': 'Render_Frame_Exchange m_render_frame' in h,
 'single graphics acquisition': r.count('m_render_frame.acquire()')==1,
 'player from bundle': 'render_frame->game' in r and 'm_frame_view.acquire()' not in r,
 'world from bundle': 'render_frame->world' in r and 'm_world_frame.acquire()' not in r,
 'entities from bundle': 'render_frame->entities' in r and 'm_entity_frame.acquire()' not in r,
 'prepared chunks from bundle': 'render_frame->prepared' in r and 'm_vulkan_chunk_capture.exchange().acquire()' not in r,
 'both owner paths publish after world': s.count('publish_world_frame(step.view);\n        commit_render_frame(step.view.vulkan);')==1 and s.count('publish_world_frame(step.view);\n    commit_render_frame(step.view.vulkan);')==1,
 'commit captures all four retained handles': all(x in c for x in ('m_frame_view.acquire()', 'm_world_frame.acquire()', 'm_entity_frame.acquire()', 'm_vulkan_chunk_capture.exchange().acquire()')),
 'teardown invalidates bundle before world': 'm_render_frame.invalidate();\n    m_frame_view.invalidate();' in part('void Game::teardown_world()','bool Game::save_world()'),
 'dimension reload invalidates bundle': 'm_render_frame.invalidate();' in part('void Game::reload_world(','void Game::register_tick_systems()'),
 'backend switch invalidates prior backend poses after parking': 'm_render_frame.invalidate();\n    m_entity_frame.invalidate();' in part('Game::switch_to_opengl()','void Game::shutdown()'),
 'fallback commits GL-compatible frame before immediate render': 'publish_world_frame(view);\n        commit_render_frame(false);' in part('Game::switch_to_opengl()','void Game::shutdown()'),
 'world identity ticket advances on world teardown and dimension change':
   'm_world_session.detach_frames();' in part('void Game::teardown_world()','bool Game::save_world()') and
   'm_world_session.detach_frames();' in part('void Game::reload_world(','void Game::register_tick_systems()'),
 'world, entity, game and prepared frames tagged by same world identity':
   'm_world_session.generation());' in part('void Game::publish_world_frame(','void Game::publish_vulkan_chunk_sources(') and
   'm_world_session.generation(),Tick::SECONDS' in read('src/core/game/Game_Ticks.cpp').split('void Game::publish_entity_frame()',1)[-1] and
   'frame.world_identity = m_world_session.generation();' in read('src/core/game/Game_Frame.cpp').split('void Game::publish_frame_view(const Gameplay_Step_View& view,',1)[-1] and
   '{dimension,m_world_session.generation(),chunk_epoch,tick,feed_revision,' in part('void Game::publish_vulkan_chunk_sources(','void Game::publish_frame_view()') and
   'frame.world_identity=request.world_generation;' in read('src/rendering/vulkan/streaming/Vulkan_Chunk_Capture.cpp'),
 'mismatched world identity or future tick invalidates completed render frame':
   'game->world_identity != channel->world_identity' in e and
   'channel->simulation_tick > game->simulation_tick' in e and
   'channel->simulationTick > game->simulation_tick' in e,
 'Vulkan eviction revision checks retained': all(x in r for x in ('world_frame->vk_feed_revision==feed_revision','chunk_source->feedRevision==feed_revision','chunk_source->chunkSetEpoch==world_frame->chunk_set_epoch')),
}
for name,ok in checks.items():print(('PASS ' if ok else 'FAIL ')+name)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
