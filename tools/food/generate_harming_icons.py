#!/usr/bin/env python3
"""Add original pixel eyes and recolor the project's glass for Harming."""
from pathlib import Path
import json
from PIL import Image, ImageDraw
root=Path(__file__).resolve().parents[2]
a=root/'assets/texture/texture_atlas.png'
m=root/'assets/atlases/blocks_main.atlas.json'
im=Image.open(a).convert('RGBA')
j=json.loads(m.read_text())
original=im.copy()
icons=('oc_spider_eye','oc_fermented_spider_eye','oc_harming_drink','oc_harming_drink_ii','oc_harming_splash','oc_harming_splash_ii')
flasks=('oc_healing_drink','oc_healing_drink_ii','oc_healing_splash','oc_healing_splash_ii')
dyes={
    (176,52,85):(95,33,92), (246,121,130):(171,79,150),
    (255,151,164):(198,117,194), (255,224,151):(224,159,224),
    (255,237,172):(245,208,246), (255,223,213):(237,192,221),
}
for i,k in enumerate(icons):
    x,y=720+i*16,288
    rect={'x':x,'y':y,'w':16,'h':16}
    for other,r in j['sprites'].items():
        if other==k:assert r==rect
        else:assert x>=r['x']+r['w'] or x+16<=r['x'] or y>=r['y']+r['h'] or y+16<=r['y'],other
    if k not in j['sprites']:assert not im.crop((x,y,x+16,y+16)).getchannel('A').getbbox()
    if i<2:
        tile=Image.new('RGBA',(16,16))
        d=ImageDraw.Draw(tile)
        d.polygon([(1,8),(4,4),(8,3),(12,4),(15,7),(14,10),(11,13),(6,13),(2,11)],fill='#392433')
        d.polygon([(2,8),(5,5),(8,4),(11,5),(14,7),(13,10),(10,12),(6,12),(3,10)],fill='#963d43' if i==0 else '#704440')
        d.polygon([(3,8),(6,6),(10,5),(13,7),(11,10),(6,11)],fill='#d68876' if i==0 else '#a36f64')
        d.polygon([(7,6),(10,6),(12,8),(10,10),(7,10),(6,8)],fill='#bd3553' if i==0 else '#82545e')
        d.line([(9,6),(8,9)],fill='#482339')
        d.point((8,7),fill='#ffe1ae' if i==0 else '#ded0ab')
        if i:
            d.line([(12,5),(13,7),(12,9)],fill='#625735')
            d.point([(11,6),(13,8),(4,10),(6,11)],fill='#92804c')
        else:
            d.line([(3,8),(5,7)],fill='#f7ad8b')
    else:
        q=j['sprites'][flasks[i-2]]
        tile=im.crop((q['x'],q['y'],q['x']+16,q['y']+16))
        for ty in range(16):
            for tx in range(16):
                *c,alpha=tile.getpixel((tx,ty))
                if alpha and tuple(c) in dyes:
                    tile.putpixel((tx,ty),(*dyes[tuple(c)],alpha))
    im.paste(tile,(x,y))
    j['sprites'][k]=rect
for box in ((0,0,im.width,288),(0,288,720,304),(816,288,im.width,304),(0,304,im.width,im.height)):
    assert im.crop(box).tobytes()==original.crop(box).tobytes()
im.save(a)
m.write_text(json.dumps(j,ensure_ascii=False,indent=2)+'\n')
