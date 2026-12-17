#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Static callsite audit, not proof of concurrency freedom or a full game build."""
from pathlib import Path
import re
root=Path(__file__).resolve().parents[1]
game=read_game_sources(Path(__file__).resolve().parents[1])
header=(root/'src/core/game/Game.h').read_text()
feed=(root/'src/rendering/vulkan/streaming/VulkanGameChunkFeed.cpp').read_text()
inbox=(root/'src/rendering/vulkan/streaming/VulkanFeedLifecycleInbox.h').read_text()
render=game[game.index('void Game::render_gameplay('):]
teardown=game[game.index('void Game::teardown_world()'):game.index('bool Game::save_world()')]
reload=game[game.index('void Game::reload_world('):game.index('void Game::reload_world(')+9000]
route={
    'Game owns inbox alongside feed': 'VulkanFeedLifecycleInbox m_vulkan_feed_lifecycle' in header,
    'sim unloads route to lifecycle inbox': game.count('m_vulkan_feed_lifecycle.chunkUnloaded(')==3,
    'sim teardown resets lifecycle generation': 'm_vulkan_feed_lifecycle.resetWorld();' in teardown,
    'sim dimension reload resets lifecycle generation': 'm_vulkan_feed_lifecycle.resetWorld();' in reload,
    'no direct feed unload from Game': 'm_vulkan_chunk_feed.chunkUnloaded(' not in game,
    'no direct feed reset from Game outside sink configuration': 'm_vulkan_chunk_feed.clear();' not in game,
    'graphics owner applies commands before uploads': render.index('drainVulkanFeedLifecycle(')<render.index('acceptPreparedFrame('),
    'graphics checks source and world generation': 'chunk_source->worldGeneration==world_frame->world_generation' in render,
    'graphics checks lifecycle generation': 'chunk_source->worldGeneration==m_vulkan_feed_lifecycle.generation()' in render,
    'graphics still uses prepared rather than live chunks': 'm_vulkan_chunk_feed.acceptPreparedFrame(' in render and 'm_vulkan_chunk_feed.acceptFrame(' not in render,
    'reset coalesces old-world unloads': 'unloads_.clear();' in inbox and '++generation_' in inbox,
    'producer cannot invoke Vulkan callbacks': 'evict_' not in inbox and 'upload_' not in inbox,
    'transport bounded with safe overflow fallback': 'maxPendingUnloads = 4096' in inbox and 'resetPending_ = true;' in inbox,
    'failed unload acknowledged after GPU callback': bool(re.search(r'void VulkanGameChunkFeed::chunkUnloaded.*?if\(evict_\)evict_\(key\);\s*sent_\.erase\(it\);',feed,re.S)),
    'partial reset erases after each accepted callback': 'if(evict_)evict_(it->first);\n        it=sent_.erase(it);' in feed,
    'GPU callback route unchanged': 'm_vulkan_game_mirror->evictSink()' in game,
    'world residency data still immutable': 'render_frame->prepared' in render and 'm_vulkan_chunk_capture.exchange().acquire()' not in render,
}
for n,passed in route.items():print(('PASS ' if passed else 'FAIL ')+n)
print('RESULT %d/%d'%(sum(route.values()),len(route)))
raise SystemExit(0 if all(route.values()) else 1)
