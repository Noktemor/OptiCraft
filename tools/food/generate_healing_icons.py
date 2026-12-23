#!/usr/bin/env python3
"""Paint original 16-pixel healing ingredients and flasks in free atlas cells."""
from pathlib import Path
import json
from PIL import Image,ImageDraw
root=Path(__file__).resolve().parents[2]
atlas=root/'assets/texture/texture_atlas.png'
index=root/'assets/atlases/blocks_main.atlas.json'
im=Image.open(atlas).convert('RGBA');data=json.loads(index.read_text())
before=im.copy()
for i,key in enumerate(('oc_glistering_melon','oc_healing_drink','oc_healing_drink_ii','oc_healing_splash','oc_healing_splash_ii')):
    x,y=368+16*i,288
    rect=dict(x=x,y=y,w=16,h=16)
    for other,s in data['sprites'].items():
        if other==key:assert s==rect
        else:assert x>=s['x']+s['w'] or x+16<=s['x'] or y>=s['y']+s['h'] or y+16<=s['y'],other
    if key not in data['sprites']:assert not im.crop((x,y,x+16,y+16)).getchannel('A').getbbox()
    tile=Image.new('RGBA',(16,16));d=ImageDraw.Draw(tile)
    if i==0:
        d.polygon([(1,7),(13,3),(15,6),(14,10),(11,12),(7,13),(3,12),(1,10)],fill='#76402a')
        d.polygon([(2,7),(13,4),(14,6),(13,9),(11,11),(7,12),(4,11),(2,10)],fill='#e4a73a')
        d.polygon([(3,7),(13,4),(12,8),(10,10),(6,10),(3,9)],fill='#d46a40')
        d.line([(3,7),(7,6),(13,4)],fill='#f8d37d')
        d.line([(3,10),(7,11),(10,10),(13,7)],fill='#fbcb57')
        d.point([(5,8),(9,7),(11,6)],fill='#773935')
        d.point([(4,5),(11,3),(8,12),(14,9)],fill='#fff1b2')
        d.line([(5,3),(5,5)],fill='#ffd666');d.point([(4,4),(6,4)],fill='#ffd666')
    else:
        splash=i>=3
        p=([(2,2),(6,1),(8,3),(7,5),(11,5),(14,8),(14,12),(12,14),(5,14),(2,11),(2,8),(4,5),(2,4)]
           if splash else [(6,1),(10,1),(11,3),(10,4),(10,6),(13,8),(14,11),(13,14),(3,14),(2,11),(3,8),(6,6),(6,4),(5,3)])
        d.polygon(p,fill='#3e2a45')
        d.polygon([(4,8),(7,6),(10,6),(12,8),(13,11),(12,13),(4,13),(3,11)],fill='#d7bdcb')
        d.polygon([(4,9),(7,8),(10,8),(12,9),(12,11),(11,12),(5,12),(4,11)],fill='#b03455')
        d.line([(5,10),(7,9),(10,9)],fill='#f67982')
        d.line([(5,8),(5,10)],fill='#ffdfd5')
        if splash:
            d.line([(3,3),(6,2),(7,3)],fill='#d38d65')
            d.line([(2,5),(3,6)],fill='#f4d084')
        else:
            d.rectangle((6,2,10,3),fill='#be8058')
            d.point([(7,2),(8,2)],fill='#f7cb8c')
        if i in (2,4):
            d.line([(9,10),(9,12)],fill='#ffe097')
            d.line([(11,10),(11,12)],fill='#ffedac')
        else:d.point((10,11),fill='#ff97a4')
    im.paste(tile,(x,y));data['sprites'][key]=rect
for box in [(0,0,im.width,288),(0,288,368,304),(448,288,im.width,304),(0,304,im.width,im.height)]:
    assert im.crop(box).tobytes()==before.crop(box).tobytes()
im.save(atlas);index.write_text(json.dumps(data,ensure_ascii=False,indent=2)+'\n')
