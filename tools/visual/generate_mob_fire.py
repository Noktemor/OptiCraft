#!/usr/bin/env python3
"""Animate the existing oc_fire tile, without introducing a new palette."""
from pathlib import Path
import json
from PIL import Image
root=Path(__file__).resolve().parents[2]
index=root/'assets/atlases/blocks_main.atlas.json'
path=root/'assets/texture/texture_atlas.png'
data=json.loads(index.read_text())
atlas=Image.open(path).convert('RGBA')
before=atlas.copy()
base=data['sprites']['oc_fire']
original=atlas.crop((base['x'],base['y'],base['x']+base['w'],base['y']+base['h']))
assert original.size==(16,16)
colors={color for count,color in original.getcolors(256)}
# The previous experiment used eight full-height tiles in this reserved strip.
# Remove those tiles before replacing them with just five sprite variants.
for i in range(8):
    name=f'oc_mob_fire_{i}'
    x=448+16*i
    if name in data['sprites']:
        r=data['sprites'].pop(name)
        assert r['x']==x and r['y']==288 and r['w']==16 and r['h'] in (16,32)
    for other,r in data['sprites'].items():
        if other.startswith('oc_mob_fire_'):continue
        assert x>=r['x']+r['w'] or x+16<=r['x'] or 288>=r['y']+r['h'] or 320<=r['y'],other
    atlas.paste((0,0,0,0),(x,288,x+16,320))
# All variants retain the exact 16-pixel style: steady base, subtly rising and
# falling tips, and a core that shifts by one pixel as the flame flickers.
nudges=((-1,0,1),(0,-1,0),(1,-1,-1),(1,0,-1),(0,1,0))
for i,(a,b,c) in enumerate(nudges,1):
    tile=original.copy()
    for x in range(16):
        rise=(a if x<6 else b if x<11 else c)
        for y in range(14):
            sy=y+rise
            tile.putpixel((x,y),original.getpixel((x,sy)) if 0<=sy<16 else (0,0,0,0))
    assert {color for count,color in tile.getcolors(256)}<=colors|{(0,0,0,0)}
    x=448+16*i
    atlas.paste(tile,(x,288))
    data['sprites'][f'oc_mob_fire_{i}']=dict(x=x,y=288,w=16,h=16)
for box in [(0,0,atlas.width,288),(0,288,448,320),(576,288,atlas.width,320),(0,320,atlas.width,atlas.height)]:
    assert atlas.crop(box).tobytes()==before.crop(box).tobytes()
atlas.save(path);index.write_text(json.dumps(data,ensure_ascii=False,indent=2)+'\n')
