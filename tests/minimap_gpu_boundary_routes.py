from game_source_files import read_game_sources
from pathlib import Path
import argparse, zipfile
p=argparse.ArgumentParser();p.add_argument('--archive',type=Path);a=p.parse_args();root=Path(__file__).resolve().parents[1];z=zipfile.ZipFile(a.archive) if a.archive else None
read=lambda n:z.read('OptiCraft/'+n).decode() if z else (root/n).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'));h=read('src/core/game/Game.h')
tick=g[g.index('m_tick.add("minimap"'):g.index('// Capture at the end of entity/minimap work')]
render=g[g.index('void Game::render_gameplay('):g.index('bool Game::start_iso_capture(')]
reset=lambda name,end:g[g.index('void Game::'+name):g.index(end,g.index('void Game::'+name))]
checks={
'no Vulkan mirror access from minimap tick':'m_vulkan_game_mirror' not in tick,
'backend chosen from step snapshot':'m_simulation_step_view.vulkan' in tick,
'surface request via inbox':'m_minimap_gpu_tiles.request({dim,x,z,0,false}' in tick,
'cave request via inbox':'m_minimap_gpu_tiles.request({dim,x,z,y,true}' in tick,
'graphics owner services inbox':'m_minimap_gpu_tiles.service(' in render,
'service after feed lifecycle drain':'m_minimap_gpu_tiles.service(' in render and render.index('drainVulkanFeedLifecycle(')<render.index('m_minimap_gpu_tiles.service('),
'actual surface and cave GPU queries in render':'->minimapTile(' in render and '->minimapCaveTile(' in render,
'world teardown invalidates mailbox':'m_minimap_gpu_tiles.reset()' in reset('teardown_world(', 'm_vulkan_feed_lifecycle.resetWorld()'),
'dimension reload invalidates mailbox':'m_minimap_gpu_tiles.reset()' in reset('reload_world(', 'm_vulkan_feed_lifecycle.resetWorld()'),
'fallback invalidates mailbox':'m_minimap_gpu_tiles.reset()' in reset('switch_to_opengl(', 'set_vulkan_chunk_sink('),
'shutdown invalidates mailbox':'m_minimap_gpu_tiles.reset()' in reset('shutdown(', 'm_minimap.reset()'),
'game owns mailbox':'Minimap_Gpu_Inbox m_minimap_gpu_tiles;' in h,
}
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
