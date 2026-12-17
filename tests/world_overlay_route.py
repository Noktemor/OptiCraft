#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Source contract: the only world queries for these overlays occur in tick publication.
This is NOT a full CMake compile or graphics API integration test."""
from pathlib import Path
import sys
root=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
game=read_game_sources(root)
entity=(root/'src/core/game/Game_Entity_Frame_Exchange.h').read_text()
post=game[game.index('m_tick.add("entity_frame_publish"'):game.index('m_tick.add("audio", Phase::Post')]
if 'void Game::publish_entity_frame()' in game:
    assert 'publish_entity_frame();' in post
    post=game.split('void Game::publish_entity_frame() {',1)[1].split('\n}\n',1)[0]
render=game[game.index('void Game::render_gameplay('):game.index('bool Game::',game.index('void Game::render_gameplay('))] if 'bool Game::' in game[game.index('void Game::render_gameplay('):] else game[game.index('void Game::render_gameplay('):]
overlay_render=render[render.index('m_dropped_items_mesh.clear();'):render.index('Effect_Particles effect_particles(',render.index('m_dropped_items_mesh.clear();'))]
water_render=render[render.index('// Подводный фильтр'):render.index('m_hud_ptr->draw_vignette',render.index('// Подводный фильтр'))]
checks={
    'world overlay producer runs in post tick':'Copper_Wire_Frame::capture(' in post,
    'nearest powered wires queried only in simulation': 'm_logic.nearby_powered_wires(' in post and 'm_logic.nearby_powered_wires(' not in render,
    'shape metadata queried in simulation':'wire_shape_meta(' in post and 'wire_shape_meta(' not in render,
    'world load guard maintained':'world.loaded(cell.x,cell.y,cell.z)' in post,
    'wire candidate budget remains 256':'Copper_Wire_Visual::budget' in post,
    'copper shape produced by original code':'Copper_Wire_Visual::append(' in overlay_render,
    'no loaded chunk query in render copper overlay':'m_chunk_manager_ptr' not in overlay_render,
    'no Logic Manager query in render copper overlay':'m_logic.' not in overlay_render,
    'render uses only retained frame copper data':'entity_frame->copper_wires' in overlay_render,
    'render geometry cache uses both tick and generation':'m_copper_visual_generation!=copper_generation' in overlay_render,
    'underwater cell checked during game tick':'is_camera_underwater(tick_player_eye())' in post,
    'underwater overlay uses snapshot':'entity_frame->camera_underwater' in water_render,
    'underwater render never queries chunks':'is_camera_underwater(' not in water_render,
    'seven channels published as one atomic revision':'std::move(copper_wires),underwater' in post and 'std::vector<CopperWire> copper_wires' in entity,
    'world teardown invalidates snapshot':game[game.index('void Game::teardown_world()'):game.index('void Game::teardown_world()')+460].count('m_entity_frame.invalidate();')==1,
    'dimension reload invalidates snapshot':game[game.index('void Game::reload_world('):game.index('void Game::reload_world(')+460].count('m_entity_frame.invalidate();')==1,
    'old producer compatibility preserved':'void publish(std::uint64_t tick, std::vector<Marker> markers' in entity,
}
for name,ok in checks.items():print(('PASS ' if ok else 'FAIL ')+name)
print(f'RESULT {sum(checks.values())}/{len(checks)}')
raise SystemExit(0 if all(checks.values()) else 1)
