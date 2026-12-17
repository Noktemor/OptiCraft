#!/usr/bin/env python3
from game_source_files import read_game_sources
from pathlib import Path
import sys
root=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
g=read_game_sources(root);a=(root/'src/core/app/Application.cpp').read_text();h=(root/'src/core/game/Game.h').read_text();q=(root/'src/rendering/vulkan/streaming/VulkanFeedLifecycleInbox.h').read_text();v=(root/'src/rendering/vulkan/streaming/Vulkan_Chunk_Capture.cpp').read_text()
def part(s,x,y):return s[s.index(x):s.index(y,s.index(x))]
r=part(g,'void Game::render_gameplay(','bool Game::start_iso_capture(');p=part(g,'void Game::publish_world_frame(','void Game::publish_frame_view()');u=part(g,'bool Game::advance_gameplay_simulation(','void Game::sample_simulation_telemetry()');pa=part(a,'class State_Playing','class State_Iso_Capture');save=part(g,'bool Game::save_world()','bool Game::close_world()');exit=part(pa,'void on_exit()','void on_resume()')
checks={
 'feed drain returns acknowledged revision':'const auto feed_revision=OptiCraft::Vulkan::drainVulkanFeedLifecycle' in r,
 'world membership revision checked':'world_frame->vk_feed_revision==feed_revision' in r,
 'prepared data revision checked':'chunk_source->feedRevision==feed_revision' in r,
 'both publications share captured revision':'std::move(lights), 0, feed_revision' in p and 'frame.feedRevision=request.feed_revision' in v and 'publish_vulkan_chunk_sources(epoch,tick,feed_revision)' in p,
 'paused publication cannot skip changed revision':'previous_world_frame->vk_feed_revision == feed_revision' in p,
 'paused claim cancellation drained':'drain_deferred_gpu_claim_cancels()' in u[:u.index('m_ambience.set_listener(')],
 'frontend does not inspect mutable sessions':'game.is_container_open()' not in pa and 'game.minimap_panel_open()' not in pa and 'game.frontend_panels()' in pa,
 'panel commands publish flags':'publish_panel_state();' in part(g,'void Game::process_ui_actions','void Game::inventory_click') and 'publish_panel_state();' in part(g,'bool Game::process_gameplay_frame_commands','bool Game::apply_gameplay_frame_commands'),
 'frame publishes panel state':'publish_panel_state();' in part(g,'void Game::publish_frame_view(const','void Game::reset_player_interpolation'),
 'close exit does not mutate world before barrier':'game.on_inventory_closed()' not in exit and 'game.close_container()' not in exit and 'game.close_world()' in exit,
 'save returns inventory cursor after park':'if (inventory_panel_open()) on_inventory_closed();' in save and save.index('park_simulation_for_lifecycle()')<save.index('if (inventory_panel_open()) on_inventory_closed();') if 'if (inventory_panel_open()) on_inventory_closed();' in save else False,
 'allocation failure conservative reset':'catch (...)' in q and '++revision_' in q and 'resetPending_ = true;' in q,
}
for n,v in checks.items():print(('PASS ' if v else 'FAIL ')+n)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
