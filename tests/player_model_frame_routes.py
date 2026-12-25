#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Source contracts only; executable pose tests are in gl_mob_frame.cpp."""
from pathlib import Path
import sys
root=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
def read(p):return (root/'src'/p).read_text()
g=read_game_sources(root); f=read('core/game/Game_Frame_Exchange.h'); p=read('entities/player/Player_Model.cpp'); h=read('entities/player/Player_Model.h'); m=read('mobs/Mob.cpp')
r=g[g.index('void Game::render_gameplay('):g.index('void Game::poll_iso_capture_result(')]
pub=g[g.index('void Game::publish_frame_view('):g.index('void Game::reset_player_interpolation(')]
preview=g[g.index('void Game::draw_inventory_overlay('):g.index('void Game::post_ui_action(')]
shutdown=g[g.index('void Game::shutdown()'):]
checks={
'production player can load Explorer':'enabled = true' in h and (root/'assets/mobs/player.glb').exists(),
'player pose published with immutable frame':'std::shared_ptr<const Player_Model_Frame> player_model' in f and 'frame.player_model=m_player_model.capture_frame' in pub,
'missing asset or disabled capture bypasses allocation':'if constexpr (Player_Model::enabled)' in pub and 'if (!enabled || !m_loaded) return {};' in p,
'preview and world capture separate instance':'Mob pose=source;' in p and 'frame.world=std::move(draw)' in p and 'frame.preview=std::move(draw)' in p,
'no live player model in render':'m_player_model.' not in r and 'frame_view->player_model->world' in r and 'frame_view->player_model->vulkan_world' in r,
'preview consumes retained frame only':'m_player_model.' not in preview and 'Player_Model::render_preview(*frame.player_model' in preview,
'preview yaw does not rewrite snapshot':'const auto transform=glm::rotate(frame.preview.transform' in p and '&transform' in p,
'armor tied to context epoch':'if(s.epoch!=epoch) {s={};s.epoch=epoch;}' in m and 'if(!epoch) return false;' in m,
'armor allocation failure is retryable':'if(!s.vao || !s.vbo) {release_armor_resources(s);return false;}' in m and 'if(!ensure_armor_resources()) return;' in m,
'player snapshot retired before context':'m_frame_view.invalidate();' in shutdown and 'm_player_model.reset();' in shutdown and shutdown.index('m_frame_view.invalidate();')<shutdown.index('Mob_Model::close_gl_owner();'),
'armor retired before context':'Mob::release_gl_armor();' in shutdown and shutdown.index('Mob::release_gl_armor();')<shutdown.index('Mob_Model::close_gl_owner();'),
}
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}')
raise SystemExit(not all(checks.values()))
