#!/usr/bin/env python3
from game_source_files import read_game_sources
from pathlib import Path
import argparse,zipfile
p=argparse.ArgumentParser();p.add_argument('--archive',type=Path);a=p.parse_args();root=Path(__file__).resolve().parents[1];z=zipfile.ZipFile(a.archive) if a.archive else None
read=lambda n:z.read('OptiCraft/'+n).decode() if z else (root/n).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'));r=read('src/rendering/Renderer.cpp');h=read('src/rendering/Renderer.h');e=read('src/core/game/Game_World_Frame_Exchange.h');iso=read('src/rendering/capture/Isometric_Capture.cpp')
checks={
 'world owner posts only':'void invalidate_chunk_cache(const glm::ivec3& chunk_pos) { m_chunk_cache_inbox.post(chunk_pos); }' in h and 'void Renderer::invalidate_chunk_cache(' not in r,
 'owner-only cache mutation':'void Renderer::erase_chunk_cache_on_graphics_owner(' in r and 'void Renderer::apply_chunk_cache_batch(' in r,
 'world reset before new publication':g.count('m_renderer_ptr->reset_chunk_cache();')==2,
 'regular unload notification retained':'m_renderer_ptr->invalidate_chunk_cache(position);' in g,
 'revision captured with snapshot':'m_renderer_ptr->chunk_cache_revision());' in g and 's.gl_cache_revision = gl_cache_revision;' in e,
 'render receives snapshot revision':'render_chunks(renderable, world_frame ? world_frame->gl_cache_revision : 0,' in g,
 'cache fence before frame work':'if (!prepare_chunk_cache(cache_revision))' in r and r.index('if (!prepare_chunk_cache(cache_revision))')<r.index('for (Gpu_Frame_Timer_Query& timer',r.index('void Renderer::render_chunks(')),
 'already admitted frame avoids lock':'if (snapshot_revision == m_applied_cache_revision) return true;' in r,
 'old frame cannot rebuild evicted chunks':'if (snapshot_revision < m_applied_cache_revision) return false;' in r and 'm_chunk_cache_inbox.take_for(snapshot_revision)' in r,
 'full reset clears cache and HiZ':'void Renderer::apply_chunk_cache_batch(' in r and 'm_chunk_gl_cache.clear();' in r[r.index('void Renderer::apply_chunk_cache_batch('):] and 'm_gpu_hiz_valid = false;' in r[r.index('void Renderer::apply_chunk_cache_batch('):],
 'menu drains without world snapshot':'m_renderer_ptr->drain_chunk_cache();' in g[g.index('void Game::clear_menu_frame()'):g.index('void Game::render_hud_screen(')],
 'isometric capture passes revision':'render_chunks(renderables, cache_revision,' in iso and 'm_renderer.chunk_cache_revision()' in iso,
}
for name,ok in checks.items():print(('PASS ' if ok else 'FAIL ')+name)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
