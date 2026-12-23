#!/usr/bin/env python3
"""Paint the original OptiCraft rotten flesh sprite."""
from pathlib import Path
import json
from PIL import Image, ImageDraw
root=Path(__file__).resolve().parents[2]
atlas=root/'assets/texture/texture_atlas.png'
index=root/'assets/atlases/blocks_main.atlas.json'
im=Image.open(atlas).convert('RGBA')
data=json.loads(index.read_text())
key='oc_rotten_flesh'
x,y=912,288
rect=dict(x=x,y=y,w=16,h=16)
for other,r in data['sprites'].items():
    if other==key:assert r==rect
    else:assert x>=r['x']+r['w'] or x+16<=r['x'] or y>=r['y']+r['h'] or y+16<=r['y'],other
if key not in data['sprites']:assert not im.crop((x,y,x+16,y+16)).getchannel('A').getbbox()
tile=Image.new('RGBA',(16,16))
d=ImageDraw.Draw(tile)
d.polygon([(1,9),(2,6),(5,5),(6,3),(10,2),(12,3),(14,2),(15,5),(14,8),(12,9),(11,12),(8,14),(4,14),(3,12),(1,12)],fill='#4c3028')
d.polygon([(2,9),(3,7),(6,6),(7,4),(10,3),(12,4),(14,3),(14,6),(12,8),(11,10),(10,12),(8,13),(4,13),(4,11),(2,11)],fill='#97674a')
d.polygon([(4,8),(7,7),(8,5),(10,4),(12,5),(13,4),(12,7),(10,9),(8,11),(5,12),(4,10)],fill='#b37a5b')
d.line([(3,9),(5,8),(6,9),(8,7),(10,7),(12,5)],fill='#d39b75')
d.line([(7,12),(8,10),(10,10),(11,8)],fill='#704a39')
d.line([(2,10),(4,10),(5,12),(7,12)],fill='#696c3d')
d.line([(8,5),(9,4),(10,5)],fill='#808352')
d.point([(11,6),(6,10),(13,4),(8,8)],fill='#9a9961')
im.paste(tile,(x,y))
data['sprites'][key]=rect
im.save(atlas)
index.write_text(json.dumps(data,ensure_ascii=False,indent=2)+'\n')
