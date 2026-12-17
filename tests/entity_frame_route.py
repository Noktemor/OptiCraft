#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Static integration contracts. Does NOT replace a full Game compile."""
from pathlib import Path
root=Path(__file__).resolve().parents[1]
cpp=read_game_sources(Path(__file__).resolve().parents[1])
h=(root/'src/core/game/Game.h').read_text()
items=(root/'src/entities/items/Dropped_Item.cpp').read_text()
item_header=(root/'src/entities/items/Dropped_Item.h').read_text()
render=cpp[cpp.index('void Game::render_gameplay('):cpp.index('void Game::render_gameplay(')+34000]
post=cpp[cpp.index('void Game::register_tick_systems()'):cpp.index('void Game::tick_audio(')]
publish=cpp.split('void Game::publish_entity_frame() {',1)[1].split('\n}\n',1)[0] if 'void Game::publish_entity_frame()' in cpp else post
checklist={
 'entity snapshot storage in Game': 'Entity_Frame_Exchange m_entity_frame;' in h,
 'entity data published in Post after minimap': post.index('m_tick.add("minimap", Phase::Post, 95')<post.index('m_tick.add("entity_frame_publish", Phase::Post, 97'),
 'entity data published before portal': post.index('m_tick.add("entity_frame_publish", Phase::Post, 97')<post.index('m_tick.add("portal", Phase::Post, 100'),
 'all channels captured in one publication': ('m_entity_frame.publish(m_tick.total_ticks(), std::move(markers)' in publish or
     'm_entity_frame.publish(m_tick.total_ticks(),std::move(markers)' in publish) and publish.count('m_entity_frame.publish(')==1,
 'renderer acquires entity snapshot once': render.count('m_render_frame.acquire()')==1 and 'render_frame->entities' in render and 'm_entity_frame.acquire()' not in render,
 'HUD minimap consumes immutable markers': 'entity_frame ? entity_frame->markers' in cpp[cpp.index('void Game::publish_frame_view()'):cpp.index('void Game::reset_player_interpolation()')] and 'frame_view->minimap' in render and 'm_minimap.' not in render[:render.index('bool Game::start_iso_capture(')],
 'HUD boss bars consume immutable values': 'entity_frame->boss_bars[i]' in render and 'm_mobs.boss_bars(' not in render,
 'OpenGL dropped-item geometry reads only snapshot': 'Dropped_Item_Manager::build_visual_mesh(m_dropped_items_mesh, entity_frame->dropped_items,entity_alpha)' in render,
 'Vulkan dropped-item geometry reads only snapshot': 'Dropped_Item_Manager::build_visual_mesh(m_dropped_items_mesh,entity_frame->dropped_items,entity_alpha)' in render,
 'no mutable dropped item mesh calls in renderer': 'm_dropped_items_ptr->build_mesh(' not in render,
 'render path avoids chunk lighting reads for items': 'chunk_manager.get_packed_light_world' not in items[items.index('void Dropped_Item_Manager::build_visual_mesh('):items.index('void Dropped_Item_Manager::stage_piston_entities')],
 'dropped item snapshot contains no world pointers': 'const Chunk_Manager*' not in item_header[item_header.index('struct Visual_Item'):item_header.index('[[nodiscard]] Visual_Snapshot capture_visual')],
 'world shutdown invalidates entity snapshot': cpp[cpp.index('void Game::teardown_world()'):cpp.index('bool Game::save_world()')].count('m_entity_frame.invalidate()')==1,
 'dimension reload invalidates both frame generations': all(tok in cpp[cpp.index('void Game::reload_world('):cpp.index('void Game::register_tick_systems()')] for tok in ('m_entity_frame.invalidate();','m_frame_view.invalidate();')),
 'world switch clears old minimap marker buffer': 'm_minimap_entities.clear();' in cpp[cpp.index('void Game::reload_world('):cpp.index('void Game::register_tick_systems()')],
}
for name,ok in checklist.items(): print(('PASS ' if ok else 'FAIL ')+name)
print(f'RESULT {sum(checklist.values())}/{len(checklist)}')
raise SystemExit(0 if all(checklist.values()) else 1)
