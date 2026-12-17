#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Source-level integration checks; not a substitute for building the game."""
from pathlib import Path
import sys
root=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
cpp=read_game_sources(root)
h=(root/'src/core/game/Game.h').read_text()
exchange=(root/'src/core/game/Game_Entity_Frame_Exchange.h').read_text()
update=(root/'src/mobs/Mobs_Update.cpp').read_text()
village=(root/'src/mobs/village/Village_System.cpp').read_text()
mob=(root/'src/mobs/Mob.cpp').read_text()
post=cpp[cpp.index('m_tick.add("entity_frame_publish"'):cpp.index('m_tick.add("audio", Phase::Post',cpp.index('m_tick.add("entity_frame_publish"'))]
publish=cpp.split('void Game::publish_entity_frame() {',1)[1].split('\n}\n',1)[0] if 'void Game::publish_entity_frame()' in cpp else post
render=cpp[cpp.index('void Game::render_gameplay('):]
start=render.index('if (vulkan&&m_vulkan_game_mirror) {')
end=render.index('#endif',start)
mirror=render[start:end]
checks={
 'single atomic entity publication includes five channels': publish.count('m_entity_frame.publish(')==1 and 'std::move(draws),std::move(effects)' in publish,
 'pose capture runs inside Post tick': 'm_mobs.render(unused_shader,view,identity,1.f,nullptr,&effects)' in publish,
 'villagers captured in same pass': 'm_villages.render(unused_shader,view,identity,1.f,nullptr,&effects)' in publish,
 'render interception scoped around capture': 'Mob::ScopedEntitySink active(capture)' in publish,
 'capture has no GL operations': not any(x in publish for x in ('glBind','glDraw','glUseProgram','glDelete')),
 'render intercepts before OpenGL calls': mob.index('if(entitySink){',mob.index('void Mob::render(')) < mob.index('shader.use();',mob.index('void Mob::render(')),
 'mob effect emitters copied for rendering': 'sources->push_back({effects,position,height,radius})' in update,
 'villager effects copied for rendering': 'sources->push_back({v->effects' in village and 'sources->push_back({g->effects' in village,
 'Vulkan render reads immutable mob frame': 'entity_frame->mob_draws' in mirror and 'entity_frame->mob_effects' in mirror,
 'Vulkan render never traverses live mobs': 'm_mobs.render(' not in mirror,
 'Vulkan render never traverses live villages': 'm_villages.render(' not in mirror,
 'Vulkan render changes only local pose ambient': 'auto draw=source;' in mirror and 'draw.pose.options[2]=env.ambient' in mirror,
 'OpenGL consumes immutable captured draws': 'entity_frame->gl_mob_draws' in render[:start] and 'Mob::render_gl_draw(' in render[:start] and 'm_mobs.render(' not in render[:start] and 'm_villages.render(' not in render[:start],
 'single acquisition for HUD and mobs': render.count('m_render_frame.acquire()')==1 and 'render_frame->entities' in render and 'm_entity_frame.acquire()' not in render,
 'world teardown invalidates entity frame': 'm_entity_frame.invalidate();' in cpp[cpp.index('void Game::teardown_world()'):cpp.index('bool Game::save_world()')],
 'dimension reload invalidates entity frame': 'm_entity_frame.invalidate();' in cpp[cpp.index('void Game::reload_world('):cpp.index('void Game::register_tick_systems()')],
 'published mobs are CPU data and pose values': 'std::vector<MobDraw> mob_draws' in exchange and 'std::vector<MobEffect> mob_effects' in exchange,
 'backend-specific capture without duplicate traversal': 'if(m_simulation_step_view.vulkan)' in publish and 'm_vulkan_game_mirror' not in publish and 'Mob::Scoped_GL_Entity_Sink active(capture)' in publish and publish.count('capture_entities();')==2,
 'Vulkan original entity asset remains shared': 'draw.asset=m_model->vulkan_asset()' in mob,
 'mob snapshot does not contain pointers to game objects': 'Mob*' not in exchange and 'Chunk_Manager*' not in exchange,
}
for label,ok in checks.items():print(('PASS ' if ok else 'FAIL ')+label)
print(f'RESULT {sum(checks.values())}/{len(checks)}')
raise SystemExit(0 if all(checks.values()) else 1)
