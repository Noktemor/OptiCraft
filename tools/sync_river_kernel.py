#!/usr/bin/env python3
from pathlib import Path
import sys
root=Path(__file__).resolve().parents[1]
p=root/'assets/vulkan_shaders/worldgen_river_graph.comp';s=p.read_text()
a=s.find('// BEGIN SHARED LAKE');b=s.find('// END SHARED LAKE')
if a>=0:s=s[:a]+s[b+len('// END SHARED LAKE\n'):]
core='// BEGIN SHARED LAKE\n#define WG_INLINE\n#define WG_FLOAT_BITS floatBitsToUint\n#define WG_BITS_FLOAT uintBitsToFloat\n'+(root/'src/world/generation/shared/River_Lake_FP32.inl').read_text()+'// END SHARED LAKE\n'
s=s.replace('int count(){',core+'int count(){',1)
s=s.replace('precise float depth=1.5*(1.0+log2(float(basins[b].inflow)/400.0));\n   basins[b].level=basins[b].bottom+min(basins[b].spill-basins[b].bottom,depth);','basins[b].level=riverLakeLevel(basins[b].spill,basins[b].bottom,basins[b].inflow);')
if '--check' in sys.argv:assert p.read_text()==s
else:p.write_text(s)
