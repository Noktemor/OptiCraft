#!/usr/bin/env python3
"""Original low-resolution textures for the classic Nether crop, sand and bricks."""
from pathlib import Path
import json
import random
from PIL import Image,ImageDraw
root=Path(__file__).resolve().parents[2]
atlas=root/'assets/texture/texture_atlas.png'
index=root/'assets/atlases/blocks_main.atlas.json'
im=Image.open(atlas).convert('RGBA');before=im.copy()
data=json.loads(index.read_text())
keys=('wart_item','soul_sand','wart_age0','wart_age1','wart_age3',
      'wart_block','nether_brick_item','nether_bricks','red_nether_bricks')
for i,name in enumerate(keys):
    x,y=576+16*i,288;key='oc_'+name
    rect=dict(x=x,y=y,w=16,h=16)
    for other,r in data['sprites'].items():
        if other==key:assert r==rect
        else:assert x>=r['x']+r['w'] or x+16<=r['x'] or y>=r['y']+r['h'] or y+16<=r['y'],other
    if key not in data['sprites']:assert not im.crop((x,y,x+16,y+16)).getchannel('A').getbbox()
    tile=Image.new('RGBA',(16,16));d=ImageDraw.Draw(tile)
    rng=random.Random(125+int(i==8))
    if i in (0,2,3,4,5):
        edge,red,mid,light=('#55232c','#992834','#bc3f43','#e36556')
        if i==5:
            d.rectangle((0,0,15,15),fill=edge)
            pts=[(x0,y0) for x0 in (0,4,9,13) for y0 in (1,5,9,13)]
        elif i==0:
            pts=[(3,8),(7,4),(11,8),(7,11)]
        else:
            pts={2:[(4,12),(10,11)],3:[(4,10),(8,8),(12,10),(8,13)],
                4:[(3,11),(6,6),(10,7),(13,10),(8,12)]}[i]
            for a,b in pts:d.line([(7,15),(a,b+1)],fill='#482d29',width=2)
        for a,b in pts:
            d.polygon([(a-2,b),(a,b-2),(a+2,b-1),(a+3,b+1),(a+1,b+3),(a-1,b+2)],fill=edge)
            d.polygon([(a-1,b),(a,b-1),(a+2,b),(a+2,b+1),(a,b+2),(a-1,b+1)],fill=red)
            d.line((a,b,a+1,b),fill=mid)
            d.point((a,b-1),fill=light)
    elif i==1:
        d.rectangle((0,0,15,15),fill='#665043')
        for y0 in range(16):
            for x0 in range(16):
                d.point((x0,y0),fill=rng.choice(('#675044','#6f594a','#775e4b','#5e483c','#694f41')))
        for a,b in ((4,4),(11,8),(5,12)):
            d.polygon([(a-2,b-2),(a+2,b-2),(a+3,b),(a+2,b+3),(a-2,b+2),(a-3,b)],fill='#8a7160')
            d.point((a-1,b),fill='#46382e');d.point((a+1,b),fill='#46382e')
            d.line((a,b+1,a,b+2),fill='#544136')
    elif i==6:
        d.polygon([(1,6),(10,3),(14,5),(14,9),(5,13),(1,11)],fill='#431e27')
        d.polygon([(2,7),(10,4),(13,5),(6,8),(2,9)],fill='#a15a55')
        d.polygon([(6,9),(13,6),(13,8),(6,12)],fill='#76343c')
        d.line([(2,7),(7,6),(10,4)],fill='#b36c65')
    else:
        mortar='#4f222d' if i==7 else '#5c202a'
        faces=('#6d3540','#7a4148','#70353b') if i==7 else ('#a23640','#8a2b38','#b14145')
        edge='#9e5360' if i==7 else '#c25852'
        d.rectangle((0,0,15,15),fill=mortar)
        for row in range(4):
            y0=row*4
            for x0 in range(-4 if row%2 else 0,16,8):
                d.rectangle((x0,y0,x0+6,y0+2),fill=rng.choice(faces))
                d.line((x0,y0,x0+6,y0),fill=edge)
                d.point((x0+2,y0+1),fill=rng.choice(faces))
    im.paste(tile,(x,y));data['sprites'][key]=rect
for box in [(0,0,im.width,288),(0,288,576,304),(720,288,im.width,304),(0,304,im.width,im.height)]:
    assert im.crop(box).tobytes()==before.crop(box).tobytes()
im.save(atlas);index.write_text(json.dumps(data,ensure_ascii=False,indent=2)+'\n')
