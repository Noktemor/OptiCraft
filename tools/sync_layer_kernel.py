#!/usr/bin/env python3
from pathlib import Path
import sys
root=Path(__file__).resolve().parents[1]
p=root/'assets/vulkan_shaders/worldgen_layers.comp';old=p.read_text()
a=old.find('#define WG_LAYER_CONST');a=old.index('const float kSeaLevel') if a<0 else a
b=old.index('void main()',a)
new=old[:a]+'#define WG_LAYER_CONST const\n'+(root/'src/world/generation/shared/Layers_FP32.inl').read_text()+old[b:]
if '--check' in sys.argv:assert old==new
else:p.write_text(new)
