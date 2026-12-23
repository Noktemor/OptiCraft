#!/usr/bin/env python3
"""Paint original OptiCraft quartz textures in six free atlas cells."""
import json,random
from pathlib import Path
from PIL import Image,ImageDraw
root=Path(__file__).resolve().parents[2]
atlas=root/'assets/texture/texture_atlas.png'
index=root/'assets/atlases/blocks_main.atlas.json'
im=Image.open(atlas).convert('RGBA')
original=im.copy()
data=json.loads(index.read_text())
keys=('oc_quartz_crystal','oc_quartz_face','oc_quartz_cap','oc_quartz_chiseled','oc_quartz_pillar','oc_quartz_pillar_end')
def bed(tile,seed):
    r=random.Random(seed)
    for y in range(16):
        for x in range(16):
            t=r.choice([0,0,0,2,3,-2,-3])
            tile.putpixel((x,y),(228+t,220+t,209+t,255))
for i,k in enumerate(keys):
    x,y=816+16*i,288
    rect=dict(x=x,y=y,w=16,h=16)
    for other,b in data['sprites'].items():
        if other==k:assert b==rect
        else:assert x>=b['x']+b['w'] or x+16<=b['x'] or y>=b['y']+b['h'] or y+16<=b['y'],other
    if k not in data['sprites']:
        assert not im.crop((x,y,x+16,y+16)).getchannel('A').getbbox()
    tile=Image.new('RGBA',(16,16))
    d=ImageDraw.Draw(tile)
    if i==0:
        d.polygon([(1,10),(3,5),(8,1),(12,3),(14,8),(12,12),(7,15),(2,13)],fill='#75666e')
        d.polygon([(2,10),(4,5),(8,2),(10,4),(8,9),(7,14),(3,12)],fill='#f4e3d6')
        d.polygon([(8,2),(12,4),(13,8),(10,11),(7,14),(8,9),(10,4)],fill='#bc9b99')
        d.polygon([(3,11),(8,8),(12,7),(11,10),(7,13),(4,12)],fill='#d6b4aa')
        d.line([(4,8),(6,5),(8,4)],fill='#fffae5')
        d.line([(8,6),(10,6),(12,7)],fill='#e0c7bc')
        d.point((6,10),fill='#fff6dd')
    else:
        bed(tile,i)
        if i in (1,2,3,5):
            d.line([(0,15),(15,15),(15,0)],fill='#c8b7ac')
            d.line([(1,14),(14,14),(14,1)],fill='#dbcec0')
            d.line([(0,14),(0,0),(14,0)],fill='#f3ebdc')
        if i==2:
            d.line([(3,4),(3,3),(12,3),(12,12),(3,12)],fill='#e6d9cd')
            d.line([(4,4),(11,4),(11,11)],fill='#eee2d5')
        elif i==3:
            d.polygon([(7,2),(13,7),(13,8),(8,13),(7,13),(2,8),(2,7)],fill='#bcaa9e')
            d.polygon([(7,3),(12,7),(8,12),(3,8)],fill='#f3eadc')
            d.polygon([(7,5),(10,7),(8,10),(5,8)],fill='#d1bfb2')
            d.rectangle((7,7,8,8),fill='#fff1df')
        elif i==4:
            for px in (0,4,8,12):
                d.line((px,0,px,15),fill='#c2aea3')
                d.line((px+1,0,px+1,15),fill='#e5d5c8')
                d.line((px+2,0,px+2,15),fill='#f5eade')
        elif i==5:
            for x0,y0,x1,y1 in ((2,2,13,13),(5,5,10,10)):
                d.rectangle((x0,y0,x1,y1),outline='#c9b6a9')
                d.line((x0+1,y0+1,x1-1,y0+1),fill='#f7ede0')
    im.paste(tile,(x,y))
    data['sprites'][k]=rect
for box in ((0,0,im.width,288),(0,288,816,304),(912,288,im.width,304),(0,304,im.width,im.height)):
    assert im.crop(box).tobytes()==original.crop(box).tobytes()
im.save(atlas)
index.write_text(json.dumps(data,ensure_ascii=False,indent=2)+'\n')
