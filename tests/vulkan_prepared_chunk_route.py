#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Source-level routing assertions; NOT proof of full game compilation."""
from pathlib import Path
import sys
root=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
game=read_game_sources(root)
header=(root/'src/core/game/Game.h').read_text()
feed=(root/'src/rendering/vulkan/streaming/VulkanGameChunkFeed.cpp').read_text()
feedhead=(root/'src/rendering/vulkan/streaming/VulkanGameChunkFeed.h').read_text()
source=(root/'src/rendering/vulkan/streaming/VulkanPreparedChunkFrame.h').read_text()
producer=(root/'src/rendering/vulkan/streaming/Vulkan_Chunk_Capture.cpp').read_text()
owner=(root/'src/rendering/vulkan/streaming/Vulkan_Chunk_Capture.h').read_text()
bridge=game[game.index('void Game::publish_vulkan_chunk_sources('):game.index('void Game::publish_frame_view()')]
renderer=game[game.index('void Game::render_gameplay('):]
checks={
    'prepared chunk frame uses value-owned CPU channels':'std::vector<uint32_t> blockWords, metaWords, lightWords;' in source,
    'producer retains no raw Chunk pointer':'std::shared_ptr<const PreparedChunk>' in source,
    'frame publication atomic and immutable':'std::atomic<Handle> current_' in source and 'std::make_shared<const PreparedChunkFrame>' in source,
    'world reset invalidates source exchange':'m_vulkan_chunk_capture.reset();' in game[game.index('void Game::teardown_world()'):game.index('bool Game::save_world()')],
    'dimension change invalidates source exchange':'m_vulkan_chunk_capture.reset();' in game[game.index('void Game::reload_world('):game.index('void Game::register_tick_systems()')],
    'owner captures actual chunk version':'c->get_blocks_version()' in producer and 'c->get_dirty_epoch()' in producer,
    'owner captures compressed blocks':'grid.copy_palette_words(result->blockPaletteWords);' in producer,
    'owner captures sparse metadata':'packChunkMetadataWords(entries)' in producer and 'grid.packed_meta_entries()' in producer and 'result->packedSparseMeta=entries' in producer and 'std::copy_if(entries.begin()' in producer,
    'owner captures packed block and sky lighting':'light.pack_capture_words(result->lightWords);' in producer,
    'owner captures GPU overlay fallback reference':'result->overlayReference=c->overlay_reference();' in producer,
    'capture source work bounded':'const size_t budget=' in producer and '16u' in producer and '32u' in producer,
    'retained source set follows actual CPU mirror capacity':'capture_capacity=m_capacity.load(' in producer and 'capture_capacity=1024;' not in producer and 'keys.resize(capture_capacity)' in producer,
    'capacity change invalidates cached selection':'m_selection_capacity!=capture_capacity' in producer,
    'graphics publishes CPU mirror capacity':'m_vulkan_chunk_capture.set_capacity(capacity' in renderer and 'cpuMirrorCapacity()' in renderer,
    'resident list selection reused':'m_selected_keys' in producer and 'if(rescan)' in producer,
    'interactive edits prioritized':'std::stable_partition(pending.begin(),pending.end()' in source,
    'stale different-instance data removed':'old->second->instance!=rev->instance' in source,
    'old same-instance data retained under backpressure':'Keep the last valid revision' in source,
    'paused capture rate bounded':'std::chrono::milliseconds(50)' in producer and 'needs_refresh(' in game,
    'world owner publishes source frame':'publish_vulkan_chunk_sources(epoch,tick,feed_revision);' in game,
    'GPU renderer gets immutable source':'render_frame->prepared' in renderer and 'm_vulkan_chunk_capture.exchange().acquire()' not in renderer,
    'GPU renderer checks generation':'chunk_source->worldGeneration==world_frame->world_generation' in renderer,
    'GPU renderer checks resident epoch':'chunk_source->chunkSetEpoch==world_frame->chunk_set_epoch' in renderer,
    'GPU feed no longer receives live Chunk Manager':'acceptFrame(renderable, *m_chunk_manager_ptr' not in renderer,
    'GPU feed consumes prepared snapshot':'m_vulkan_chunk_feed.acceptPreparedFrame(*chunk_source' in renderer,
    'Game skips full resident intersection for trusted publication':'acceptImpl(nullptr,frame,dimension,maxPackets)' in feed,
    'occupancy cache keyed to generation and capture revision':
        'world.feedRevision,world.chunkSetEpoch,world.captureEpoch,dimension' in feed and
        'preparedEligibility_.reset()' in feed,
    'GPU feed has no separate unpack for prepared path':'chunk->writeUploadBlockWords(pkt.blockWords);' in feed,
    'GPU feed uses prepared source light channel':'chunk->writeUploadLightWords(pkt.lightWords);' in feed,
    'packed planes expand only at GPU admission':
        'lightWords.size()==kChunkSide' in source and 'std::fill_n(out.data()+y*wordsPerLayer' in source,
    'CPU fallback remains for GPU-source lease failure':'if(chunk->blocksUniform || !pkt.gpuSourceLease)' in feed,
    'original feed preserved as test fallback':'void VulkanGameChunkFeed::acceptFrame(' in feed and 'void VulkanGameChunkFeed::acceptPreparedFrame(' in feed,
    'new Game source cache owned outside graphics':'Vulkan_Chunk_Capture m_vulkan_chunk_capture;' in header and 'PreparedChunkCache m_cache;' in owner and 'Game.h' not in producer,
    'no new GPU calls during source capture':'m_vulkan_game_mirror->' not in producer+bridge and 'm_vulkan_chunk_capture.publish(' in bridge,
}
for name,ok in checks.items():print(('PASS ' if ok else 'FAIL ')+name)
print('RESULT %d/%d' % (sum(checks.values()),len(checks)))
raise SystemExit(0 if all(checks.values()) else 1)
