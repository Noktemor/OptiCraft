from game_source_files import read_game_sources
from pathlib import Path
import argparse,zipfile
p=argparse.ArgumentParser();p.add_argument('--archive',type=Path);a=p.parse_args();root=Path(__file__).resolve().parents[1];z=zipfile.ZipFile(a.archive) if a.archive else None
read=lambda n:z.read('OptiCraft/'+n).decode() if z else (root/n).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'));h=read('src/hud/Hud.cpp');f=g[g.index('void Game::render_gameplay('):g.index('bool Game::start_iso_capture(')];pub=g[g.index('void Game::publish_frame_view('):g.index('void Game::reset_player_interpolation(')];panel=h[h.index('void Hud::draw_minimap_panel('):]
checks={'no live minimap in render':'m_minimap.' not in f,'no panel state probe in render':'minimap_panel_open()' not in f,'owner composes map':'m_minimap.capture_presentation(' in pub,'immutable radar used by publisher':'entity_frame ? entity_frame->markers' in pub,'HUD draws captured map':'*minimap->map' in f,'HUD draws captured labels':'minimap->labels' in f,'HUD draws captured panel':'*minimap->panel' in f,'panel renderer accepts owned values':'const Minimap::Panel_View& map' in panel and 'ordered_waypoints(' not in panel and 'settings_lines(' not in panel,'hidden map skips capture':'m_tick_player_actions && m_minimap.enabled && frame.minimap_allowed' in pub}
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
