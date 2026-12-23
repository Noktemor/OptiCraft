#!/usr/bin/env python3
"""Original pixel tiles for ocean ruin masonry and lanterns."""
from pathlib import Path
import random,json
from PIL import Image,ImageDraw
root=Path(__file__).resolve().parents[2]
atlas=root/'assets/texture/texture_atlas.png'
index=root/'assets/atlases/blocks_main.atlas.json'
im=Image.open(atlas).convert('RGBA')
before=im.copy()
j=json.loads(index.read_text())
keys=('oc_prismarine_shard','oc_prismarine_crystals','oc_prismarine','oc_prismarine_bricks','oc_dark_prismarine','oc_sea_lantern')
for i,key in enumerate(keys):
    x,y=928+16*i,272
    rect=dict(x=x,y=y,w=16,h=16)
    for other,r in j['sprites'].items():
        if other==key:assert r==rect
        else:assert x>=r['x']+r['w'] or x+16<=r['x'] or y>=r['y']+r['h'] or y+16<=r['y'],other
    if key not in j['sprites']:assert not im.crop((x,y,x+16,y+16)).getchannel('A').getbbox()
    tile=Image.new('RGBA',(16,16))
    d=ImageDraw.Draw(tile)
    r=random.Random(100+i)
    def grains(box,c0,c1,c2):
        x0,y0,x1,y1=box
        for yy in range(y0,y1):
            for xx in range(x0,x1):d.point((xx,yy),fill=r.choice((c0,c0,c0,c1,c2)))
    if i==0:
        d.polygon([(1,12),(4,4),(10,1),(14,3),(15,7),(11,13),(7,15),(3,14)],fill='#24565a')
        d.polygon([(2,12),(5,5),(10,2),(13,4),(10,8),(7,13),(4,13)],fill='#70ad90')
        d.polygon([(13,4),(14,7),(10,12),(7,14),(7,12),(10,8)],fill='#387e78')
        d.line([(4,11),(6,7),(10,3)],fill='#bcd4a8')
        d.point([(5,12),(8,8),(9,10)],fill='#54948a')
    elif i==1:
        for cx,cy,h,c in ((4,12,6,'#6db8ae'),(8,13,10,'#9fd4bb'),(12,12,7,'#72bbb9')):
            d.polygon([(cx-2,cy),(cx-2,cy-h+2),(cx,cy-h),(cx+2,cy-h+2),(cx+2,cy),(cx,cy+1)],fill='#347c82')
            d.polygon([(cx-1,cy-1),(cx-1,cy-h+2),(cx,cy-h+1),(cx+1,cy-h+2),(cx,cy-1)],fill=c)
            d.point((cx,cy-h+2),fill='#ecf8d6')
    elif i==2:
        grains((0,0,16,16),'#5b8f7f','#64998b','#528275')
        for yy in (1,6,11):
            for xx in (0,5,10,15):
                ex=(xx+(yy//5)*2)%16
                pts=[((ex+k)%16,yy+(k%2)) for k in range(4)]
                d.line(pts,fill='#386b66') if ex<12 else d.point(pts,fill='#386b66')
    elif i==3:
        grains((0,0,16,16),'#558b82','#608f82','#457771')
        for yy in (0,4,8,12):
            d.line((0,yy,15,yy),fill='#35665f')
            for xx in ((0,8) if yy%8==0 else (4,12)):
                d.line((xx,yy,xx,yy+3),fill='#376c68')
                d.point(((xx+1)%16,yy+1),fill='#79a59a')
    elif i==4:
        grains((0,0,16,16),'#244748','#2b5550','#1e393f')
        for yy in (0,8):
            for xx in (0,8):
                d.rectangle((xx,yy,xx+7,yy+7),outline='#1b343a')
                d.line((xx+1,yy+1,xx+5,yy+1),fill='#366b61')
                d.point((xx+6,yy+6),fill='#2b5a56')
    else:
        grains((0,0,16,16),'#386a6d','#447d7e','#2b575d')
        d.rectangle((1,1,14,14),outline='#548f8d')
        d.rectangle((2,2,13,13),fill='#8dc5b7')
        d.polygon([(4,3),(11,3),(12,4),(12,11),(11,12),(4,12),(3,11),(3,4)],fill='#c6eedd')
        d.rectangle((5,4,10,11),fill='#f2ffe8')
        d.line((4,6,4,9),fill='#ddffed')
        d.line((11,6,11,9),fill='#dbf3e3')
        d.point([(0,0),(15,0),(0,15),(15,15)],fill='#28555d')
    im.paste(tile,(x,y));j['sprites'][key]=rect
for box in ((0,0,im.width,272),(0,272,928,288),(0,288,im.width,im.height)):
    assert im.crop(box).tobytes()==before.crop(box).tobytes()
im.save(atlas);index.write_text(json.dumps(j,ensure_ascii=False,indent=2)+'\n')
