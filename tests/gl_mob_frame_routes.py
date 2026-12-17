#!/usr/bin/env python3
from game_source_files import read_game_sources
from pathlib import Path
import sys
root=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
def read(p):return (root/'src'/p).read_text()
g=read_game_sources(root);m=read('mobs/Mob.cpp');h=read('mobs/Mob.h');e=read('core/game/Game_Entity_Frame_Exchange.h')
post=g[g.index('m_tick.add("entity_frame_publish"'):g.index('m_tick.add("audio", Phase::Post')]
publish=g.split('void Game::publish_entity_frame() {',1)[1].split('\n}\n',1)[0] if 'void Game::publish_entity_frame()' in g else post
r=g[g.index('void Game::render_gameplay('):g.index('void Game::poll_iso_capture_result(')]
shutdown=g[g.index('void Game::shutdown()'):]
checks={
'GL draw channel is part of the atomic frame':'std::vector<GLDraw> gl_mob_draws' in e and 'data.gl_mob_draws = std::move(gl_mob_draws)' in e,
'GL capture is Post tick owned':'Mob::Scoped_GL_Entity_Sink active(capture)' in publish and 'std::move(gl_draws)' in publish,
'capture has no direct driver operations':not any(x in publish for x in ('glDraw','glBind','glUseProgram')),
'no live mob or village traversal during render':'m_mobs.render(' not in r and 'm_villages.render(' not in r,
'GL uses immutable frame draws':'entity_frame->gl_mob_draws' in r and 'Mob::render_gl_draw(' in r,
'GL and Vulkan consume captured emitters':r.count('entity_frame->mob_effects')==2,
'GL capture stops before graphics replay':'if(glEntitySink){' in m and '(*glEntitySink)(std::move(draw));return;' in m,
'armor and animation captured together':'draw.armor=capture_armor();' in m and 'draw.bones=std::move(skin_matrices);' in m,
'GL model resource shared rather than cloned':'std::shared_ptr<const Mob_Model> model;' in h and 'draw.model=m_model;' in m,
'GL frames retired before model cache shutdown':'m_entity_frame.invalidate();' in shutdown and shutdown.index('m_entity_frame.invalidate();')<shutdown.index('m_mobs.shutdown();'),
'old Vulkan path remains present':'draw.asset=m_model->vulkan_asset()' in m and 'm_vulkan_game_mirror->submitEntity(std::move(draw))' in r,
}
for k,v in checks.items(): print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}')
raise SystemExit(not all(checks.values()))
