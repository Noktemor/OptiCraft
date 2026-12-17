#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Source route assertions: structural checks, not a replacement for a GPU build."""
from pathlib import Path
import re
root=Path(__file__).resolve().parents[1]
game=read_game_sources(Path(__file__).resolve().parents[1])
h=(root/'src/core/game/Game.h').read_text()
mirror=(root/'src/rendering/vulkan/core/VulkanGameMirror.cpp').read_text()
feed=(root/'src/rendering/vulkan/streaming/VulkanFeedLifecycleInbox.h').read_text()
game=game.replace('detachWorld(true);','detachWorld();')
start=mirror.index('void VulkanGameMirror::detachWorld(bool destroyingStream)')
end=mirror.index('void VulkanGameMirror::shutdown()',start)
detach=mirror[start:end]
run=game[game.index('void Game::run()'):game.index('bool Game::minimap_panel_open()')]
poll=run[run.index('Frame head: window events'):run.index('Never render or checkpoint')]
handoff=game[game.index('void Game::dispatch_vulkan_lifecycle('):game.index('void Game::teardown_world()')]
app=(root/'src/core/app/Application.cpp').read_text()
playing=app[app.index('class State_Playing'):app.index('class State_Iso_Capture')]
checks={
 'world-local minimap cleanup no longer requires GPU-owned world': 'if(scene_.hasOwnedWorld())' not in detach and 'scene_.detachWorldIdle(destroyingStream);' in detach,
 'GPU idle precedes old world resource cleanup': 'runtime_.waitForIdleForTeardown();' in detach and detach.index('runtime_.waitForIdleForTeardown();')<detach.index('scene_.detachWorldIdle(destroyingStream);'),
 'Game owns graphics transition executor': 'VulkanGraphicsWorldExecutor m_vulkan_graphics_world' in h,
 'Vulkan graphics owner bound after initialization': 'm_vulkan_graphics_world.bindOwner();' in game,
 'render loop services lifecycle requests without needing a frame slot': 'm_vulkan_graphics_world.pump();' in run and run.index('graphics_idle=submission_worker->tryFinish();')<run.index('m_vulkan_graphics_world.pump();')<run.index('submission_worker->submit('),
 'four world detaches routed to graphics owner': game.count('dispatch_vulkan_lifecycle([this]{m_vulkan_game_mirror->detachWorld();});')==4,
 'two world attaches routed to graphics owner': len(re.findall(r'm_vulkan_graphics_world\.invokeOwner\(\[this\]\{\s*m_vulkan_game_mirror->attachWorld\(\*m_chunk_manager_ptr\);',game))==2,
 'GPU mirror destructors run on graphics owner': game.count('dispatch_vulkan_lifecycle([this]{m_vulkan_game_mirror.reset();});')==2,
 'OpenGL shutdown does not invoke an unbound GPU owner': 'if(m_vulkan_game_mirror)dispatch_vulkan_lifecycle([this]{m_vulkan_game_mirror.reset();});' in game[game.index('void Game::shutdown()'):],
 'no Game route enqueues a synchronous remote GPU request': 'm_vulkan_graphics_world.invokeSync(' not in game and game.count('m_vulkan_graphics_world.invokeOwner(')==3 and 'm_vulkan_graphics_world.invokeOwner(' in handoff,
 'future shutdown cancels waiting transitions': 'm_vulkan_graphics_world.stop();' in game,
 'world source generation tracked separately': 'm_vulkan_feed_source_generation' in h and game.count('m_vulkan_feed_source_generation=m_vulkan_feed_lifecycle.generation();')==2,
 'all three unload publishers include captured generation': game.count('}, m_vulkan_feed_source_generation);')==3,
 'GPU callback completion is barrier before new generation': 'drainResetMutex_' in feed and 'std::lock_guard drainLock(drainResetMutex_)' in feed and 'std::lock_guard drainLock(inbox.drainResetMutex_)' in feed,
 'lifecycle handoff pumps only the window': 'm_vulkan_lifecycle_worker->execute(' in handoff and 'm_window_ptr->poll_events();' in handoff and all(x not in handoff for x in ('m_application_ptr','save_world','process_dimension_transition','m_chunk_manager_ptr')),
 'driver lane retained through fallback and normal shutdown': run.index('switch_to_opengl()')<run.index('submission_worker.reset();') and 'shutdown(); // GPU lifecycle' in run and run.rindex('submission_worker.reset();')>run.index('shutdown(); // GPU lifecycle'),
  'busy event pump cannot touch mirror or live chunks': 'm_window_ptr->poll_events();' in poll and 'm_vulkan_game_mirror' not in poll and 'm_chunk_manager_ptr' not in poll and 'm_application_ptr->render()' not in poll and 'm_application_ptr->update(' not in poll,
 'busy route captures real frontend input only for running simulation': 'm_simulation_worker.state()==Simulation_Worker::State::Running' in poll and 'm_input_ptr->update();' in poll and 'm_application_ptr->service_playing_while_presenting(dt);' in poll,
 'busy route gates focus, overlays and world transition': all(x in poll for x in ('m_window_ptr->is_focused()','can_service_playing_while_presenting()','!m_world_session.transition().pending()','m_window_ptr->should_close()')) and all(x in playing for x in ('!panels.inventory','!panels.container','!panels.minimap','if (presenting) { m_close_pending=true;')),
 'old-generation events explicitly rejected': 'if (sourceGeneration != generation_) return false;' in feed,
}
for name,good in checks.items(): print(('PASS ' if good else 'FAIL ')+name)
print(f'RESULT {sum(checks.values())}/{len(checks)}')
raise SystemExit(0 if all(checks.values()) else 1)
