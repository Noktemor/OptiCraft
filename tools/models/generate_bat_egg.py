#!/usr/bin/env python3
"""Append one original bat spawn egg to a free atlas cell."""
import json
from pathlib import Path
from PIL import Image
ROOT=Path(__file__).resolve().parents[2]
atlas=ROOT/"assets/atlases/blocks_main.atlas.json"
image=ROOT/"assets/texture/texture_atlas.png"
name="oc_bat_spawn_egg"
d=json.loads(atlas.read_text());im=Image.open(image).convert("RGBA")
if name in d["sprites"]:
    x,y=(d["sprites"][name][k] for k in ("x","y"))
else:
    occupied=list(d["sprites"].values())
    x=y=-1
    for yy in range(0,im.height,16):
        for xx in range(0,im.width,16):
            if all(xx+16<=r["x"] or xx>=r["x"]+r["w"] or yy+16<=r["y"] or yy>=r["y"]+r["h"] for r in occupied):
                x,y=xx,yy;break
        if x>=0:break
    if x<0:raise RuntimeError("No free atlas cell")
    s=atlas.read_text();needle='  "sprites": {\n'
    entry=f'    "{name}": {{\n      "x": {x},\n      "y": {y},\n      "w": 16,\n      "h": 16\n    }},\n'
    atlas.write_text(s.replace(needle,needle+entry,1))
tile=Image.new("RGBA",(16,16))
rows=[(0,0),(6,9),(5,10),(4,11),(4,11),(3,12),(3,12),(2,13),(2,13),(2,13),(3,12),(3,12),(4,11),(5,10),(6,9),(0,0)]
for yy,(l,r) in enumerate(rows):
    if l==r==0:continue
    for xx in range(l,r+1):
        edge=xx==l or xx==r or yy in (1,14)
        shade=(40,26,29) if edge else (84,56,46) if xx<8 else (64,42,41)
        if not edge and (xx,yy) in {(6,4),(7,4),(6,5),(9,7),(10,7),(9,8),(5,10),(6,10),(8,12)}:
            shade=(153,103,72)
        tile.putpixel((xx,yy),shade+(255,))
im.paste(tile,(x,y));im.save(image)
print(name,x,y)
