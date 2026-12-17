#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Static wiring checks, independent of executable lifetime tests."""
from pathlib import Path
import sys
root=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]
def read(path):return (root/'src'/path).read_text()
chunk=read('world/chunks/Chunk.h'); impl=read('world/chunks/Chunk.cpp'); mgr=read('world/chunks/Chunk_Manager.cpp'); mh=read('world/chunks/Chunk_Manager.h'); game=read_game_sources(root); renderer=read('rendering/Renderer.cpp'); rh=read('rendering/Renderer.h')
render=game[game.index('void Game::render_gameplay('):game.index('void Game::render_gameplay(')+game[game.index('void Game::render_gameplay('):].index('\n}\n')]
producer=game[game.index('void Game::publish_world_frame('):game.index('void Game::publish_vulkan_chunk_sources(')]
checks={
 'immutable mesh owner':'std::shared_ptr<const Chunk_Meshes> m_meshes;' in chunk,
 'no mutable mesh accessor':'get_meshes_mutable' not in chunk,
 'all upload fields immutable':not any(x in chunk for x in ('mutable bool urgent_update','mutable bool gpu_upload_pending','mutable std::vector<uint32_t> gpu_words','mutable std::array<std::array<uint32_t, 3>, kGpuMeshChannelCount> gpu_channels')),
 'owning renderable entry':'std::shared_ptr<const Chunk_Meshes> meshes;' in mh,
 'owner captures handle':'Renderable_Chunk renderable{key, chunk->get_mesh_handle(), chunk->get_mesh_version()}' in mgr,
 'mesh publication admits allocation before mutation':'next = std::make_shared<const Chunk_Meshes>(std::move(meshes))' in impl and 'catch (const std::bad_alloc&)' in impl and 'm_meshes = std::move(next)' in impl,
 'failed publication schedules retry':'if (!chunk->apply_mesh(std::move(result.meshes))) continue;' in mgr and 'mark_mesh_dirty();\n        return false;' in impl,
 'graphics acknowledgement instead of shared write':'submitted_urgent_version' in rh and 'meshes.urgent_update = false' not in renderer and 'res.submitted_urgent_version = chunk.mesh_version' in renderer,
 'priority retained in graphics cache':'if (is_urgent(chunk)) return 0;' in renderer and ('is_urgent);' in renderer or ('return pending_priority(a) < pending_priority(b);' in renderer and 'for (const Renderable_Chunk* chunk_ptr : pending)' in renderer)),
 'GL capture on owner path retains offscreen meshes':'get_renderable_chunks(&frustum, &eye, m_options.flora_distance, frame->player.spectator, true)' in producer,
 'visibility does not remove retained meshes':'if (!visible && !retain_offscreen) continue;' in mgr,
 'visibility keeps LOD/streaming priority':'if (visible && wanted_lod' in mgr and 'if (visible) m_visible_chunks.insert' in mgr,
 'final cull belongs to current graphics frame':'const Frustum frame_frustum(projection * view);' in renderer and 'frame_frustum.intersects_chunk(' in renderer,
 'no live chunk list read on render path':'get_renderable_chunks(' not in render,
 'draw list from exchange for both backends':'const auto& renderable = world_frame && world_frame->residents' in render,
 'Vulkan membership has no GL payload':'value.meshes = nullptr;' in producer,
}
for name,ok in checks.items(): print(('PASS ' if ok else 'FAIL ')+name)
print(f'RESULT {sum(checks.values())}/{len(checks)}')
raise SystemExit(not all(checks.values()))
