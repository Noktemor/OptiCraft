#!/usr/bin/env python3
"""Embed the canonical kernel for drivers without GLSL #include support."""
from pathlib import Path
import sys
root = Path(__file__).resolve().parents[1]
core = (root/'src/world/generation/shared/OpenSimplex_FP32.inl').read_text()
core = '#define WG_CONST\n#define WG_IDS uint ids[10]\n' + core + '#undef WG_IDS\n#undef WG_CONST\n'
core += (root/'src/world/generation/shared/Ridge_Material_V6.glsl').read_text()
for name in ('assets/shaders/worldgen_material.comp', 'assets/vulkan_shaders/worldgen_material.comp'):
    path = root/name
    old = path.read_text()
    start = old.find('#define WG_CONST')
    if start < 0:
        start = old.find('#define WG_IDS')
    if start < 0:
        start = old.find('// Shared CPU/GLSL kernel.')
    if start < 0:
        start = old.index('float open_simplex3(')
    end = old.index('bool uncertain(', start)
    new = old[:start] + core + old[end:]
    if '--check' in sys.argv:
        assert old == new, f'{name}: run tools/sync_worldgen_kernel.py'
    else:
        path.write_text(new)
