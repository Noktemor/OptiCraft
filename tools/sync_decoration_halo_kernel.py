#!/usr/bin/env python3
"""Decoration anchors cover chunk +/-8. Keep halo rasterization identical to base."""
from pathlib import Path
import sys
root=Path(__file__).resolve().parents[1]
directory=root/'assets/vulkan_shaders'
outputs={}
stamps=(directory/'worldgen_cave_stamps.comp').read_text()
outputs['worldgen_decor_cave_stamps.comp']=stamps.replace('chunk_x+31','chunk_x+47').replace('chunk_z+31','chunk_z+47')
prepare=(directory/'worldgen_cave_prepare.comp').read_text().replace('1156u','2500u').replace('/34u','/50u').replace('%34u','%50u')
outputs['worldgen_decor_cave_prepare.comp']=prepare
carve=(directory/'worldgen_cave_carve_generated.comp').read_text().replace('origin_x+31','origin_x+47').replace('origin_z+31','origin_z+47').replace('(lz+1)*34','(lz+1)*50').replace('(y+150)*32+lz','(y+150)*48+lz').replace('1u<<uint(lx)','1u<<uint(lx&31)')
carve=carve.replace('masks[row]','masks[row*2u+uint(lx/32)]').replace('masks[8992u+row]','masks[26976u+row*2u+uint(lx/32)]')
outputs['worldgen_decor_cave_carve.comp']=carve
resolve=(directory/'worldgen_cave_resolve.comp').read_text().replace('35968u','80928u').replace('row=i/4u','row=i/6u').replace('row/32u','row/48u').replace('row%32u','row%48u').replace('i%4u','i%6u').replace('1u<<uint(lx)','1u<<uint(lx&31)').replace('(z+1)*34','(z+1)*50').replace('h+34','h+50').replace('h-34','h-50')
resolve=resolve.replace('masks[row]','masks[row*2u+uint(lx/32)]').replace('masks[8992u+row]','masks[26976u+row*2u+uint(lx/32)]')
outputs['worldgen_decor_cave_resolve.comp']=resolve
for name,source in outputs.items():
 p=directory/name
 if '--check' in sys.argv:assert p.read_text()==source,p
 else:p.write_text(source)
