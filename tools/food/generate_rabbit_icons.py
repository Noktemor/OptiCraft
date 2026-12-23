#!/usr/bin/env python3
"""Original pixel art for the classic rabbit and mushroom ingredient set."""
from pathlib import Path
import json
from PIL import Image, ImageDraw

root=Path(__file__).resolve().parents[2]
atlas=root/'assets/texture/texture_atlas.png'
index=root/'assets/atlases/blocks_main.atlas.json'
before=Image.open(atlas).convert('RGBA')
image=before.copy()
data=json.loads(index.read_text())
names=('raw_rabbit','cooked_rabbit','rabbit_hide','rabbit_foot',
       'rabbit_stew','brown_mushroom','mushroom_stew','dandelion')
for i,name in enumerate(names):
    key='oc_'+name
    x,y=240+16*i,288
    rect=dict(x=x,y=y,w=16,h=16)
    for other,s in data['sprites'].items():
        if other==key:
            assert s==rect
        else:
            assert x>=s['x']+s['w'] or x+16<=s['x'] or y>=s['y']+s['h'] or y+16<=s['y'],other
    if key not in data['sprites']:
        assert not image.crop((x,y,x+16,y+16)).getchannel('A').getbbox()
    tile=Image.new('RGBA',(16,16))
    p=ImageDraw.Draw(tile)
    if i in (0,1):
        edge,base,light,shade=(('#6e3138','#b8676a','#e59391','#963f4f'),
                               ('#4e2a20','#9a502b','#d48c4b','#703922'))[i]
        p.polygon([(1,11),(3,8),(5,8),(7,5),(9,3),(12,3),(14,5),(14,9),(12,11),(9,12),(8,13),(3,14)],fill=edge)
        p.polygon([(2,11),(5,9),(7,9),(8,6),(10,4),(12,4),(13,6),(13,9),(11,10),(8,11),(6,12),(3,13)],fill=base)
        p.line([(7,8),(8,6),(10,5),(12,5)],fill=light)
        p.line([(5,11),(7,11),(9,9),(11,8)],fill=shade)
        p.line([(2,11),(2,12),(4,12)],fill='#f0c6a6' if i==0 else '#dbb490')
        p.point([(9,7),(11,6),(12,8),(5,10)],fill=light)
    elif i==2:
        p.polygon([(2,2),(5,2),(7,4),(9,4),(11,2),(14,2),(14,5),(12,7),(12,10),(14,13),(11,14),(9,12),(6,12),(4,14),(1,13),(3,10),(3,7),(1,5)],fill='#604135')
        p.polygon([(2,3),(5,3),(7,5),(10,5),(12,3),(13,3),(13,5),(11,7),(11,10),(12,12),(11,13),(9,11),(6,11),(4,13),(3,12),(4,10),(4,6)],fill='#a67a5e')
        p.polygon([(5,5),(9,5),(10,7),(10,10),(5,11),(4,9)],fill='#c6a386')
        p.point([(6,7),(9,6),(7,9),(8,8),(11,4),(3,4)],fill='#dfbca0')
    elif i==3:
        p.polygon([(6,2),(10,1),(13,3),(14,6),(12,9),(10,10),(9,13),(7,14),(4,13),(3,11),(4,8),(5,6),(4,4)],fill='#543735')
        p.polygon([(6,3),(10,2),(12,3),(13,6),(11,8),(9,9),(8,12),(7,13),(5,12),(4,11),(5,8),(6,6),(5,4)],fill='#d3b59b')
        p.line([(6,11),(8,10),(9,8),(11,7),(12,5)],fill='#aa786c')
        p.point([(7,4),(9,3),(11,4),(8,6),(6,9)],fill='#f3d9b6')
    elif i in (4,6):
        p.polygon([(1,6),(3,4),(6,3),(10,3),(13,4),(15,6),(14,10),(11,13),(5,13),(2,10)],fill='#55352b')
        p.polygon([(2,8),(5,9),(11,9),(14,8),(13,10),(11,12),(5,12),(3,10)],fill='#99623b')
        p.polygon([(2,6),(4,5),(7,4),(11,4),(13,5),(14,6),(12,8),(4,8)],fill='#cc8c43' if i==4 else '#a67756')
        p.line([(2,8),(5,9),(11,9),(14,7)],fill='#db9b5a')
        if i==4:
            p.line([(4,6),(7,5),(8,6)],fill='#7b4136',width=2)
            p.point([(10,5),(11,6),(6,7)],fill='#ffad55')
            p.point([(11,5),(9,7),(3,6)],fill='#84934b')
        else:
            for a,b in ((4,6),(9,5),(11,7)):
                p.line((a,b,a+1,b),fill='#ead4ad')
                p.point((a,b+1),fill='#704939')
    elif i==5:
        p.polygon([(1,6),(4,3),(10,3),(14,6),(14,8),(11,9),(9,9),(9,13),(6,13),(6,9),(3,9),(1,8)],fill='#52352b')
        p.polygon([(2,6),(5,4),(10,4),(13,6),(12,8),(3,8),(2,7)],fill='#aa7752')
        p.line((5,4,9,4),fill='#d3a071')
        p.rectangle((7,9,8,12),fill='#dcc19a')
        p.point([(3,6),(7,5),(10,6),(12,7),(6,7)],fill='#cd955e')
    else:
        p.line([(7,14),(8,10),(7,6)],fill='#31633a',width=2)
        p.polygon([(8,12),(10,8),(13,8),(12,10)],fill='#579545')
        p.polygon([(7,12),(4,11),(2,8),(5,9)],fill='#73a44a')
        p.polygon([(4,4),(5,2),(7,3),(8,1),(10,3),(12,3),(12,6),(10,7),(9,9),(7,8),(5,8),(4,6),(3,5)],fill='#c48120')
        p.polygon([(4,5),(6,4),(8,3),(10,4),(11,5),(9,7),(7,7),(6,6)],fill='#f2c43c')
        p.point([(6,4),(8,4),(10,4),(7,5),(9,6)],fill='#ffdf72')
    assert tile.getchannel('A').getbbox()
    image.paste(tile,(x,y))
    data['sprites'][key]=rect
# Every old atlas pixel outside the new row segment must survive bit-for-bit.
for box in [(0,0,image.width,288),(0,288,240,304),(368,288,image.width,304),(0,304,image.width,image.height)]:
    assert before.crop(box).tobytes()==image.crop(box).tobytes()
image.save(atlas)
index.write_text(json.dumps(data,ensure_ascii=False,indent=2)+'\n')
