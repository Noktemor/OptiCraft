#!/usr/bin/env python3
"""Original luminous rock and dust tiles for OptiCraft."""
from pathlib import Path
import json,random
from PIL import Image,ImageDraw
root=Path(__file__).resolve().parents[2]
atlas=root/'assets/texture/texture_atlas.png'
index=root/'assets/atlases/blocks_main.atlas.json'
im=Image.open(atlas).convert('RGBA')
data=json.loads(index.read_text())
for i,key in enumerate(('oc_glowstone_block','oc_glowstone_dust')):
    x,y=928+16*i,288
    rect=dict(x=x,y=y,w=16,h=16)
    for other,r in data['sprites'].items():
        if other==key:assert r==rect
        else:assert x>=r['x']+r['w'] or x+16<=r['x'] or y>=r['y']+r['h'] or y+16<=r['y'],other
    if key not in data['sprites']:assert not im.crop((x,y,x+16,y+16)).getchannel('A').getbbox()
    tile=Image.new('RGBA',(16,16))
    d=ImageDraw.Draw(tile)
    if i==0:
        r=random.Random(731)
        sites=[(0,0),(5,2),(10,0),(14,4),(1,6),(6,7),(10,6),(1,11),(5,13),(11,11),(15,13)]
        palette=['#69422c','#83512f','#a36d34','#be8343','#dfaa55','#f3c575','#ffe1a2','#fff2c4']
        for py in range(16):
            for px in range(16):
                distances=sorted(min(abs(px-x),16-abs(px-x))**2+min(abs(py-y),16-abs(py-y))**2 for x,y in sites)
                rank=1 if distances[1]-distances[0]<=2 else 7-int(min(5,distances[0]**.5*1.5))
                d.point((px,py),fill=palette[max(0,min(7,rank+r.choice([-1,0,0,0,1])))])
    else:
        d.polygon([(1,11),(4,9),(5,6),(8,7),(10,4),(12,6),(14,8),(15,11),(12,14),(4,14)],fill='#67422a')
        d.polygon([(2,11),(5,9),(6,7),(9,8),(11,5),(13,8),(14,11),(12,13),(4,13)],fill='#bc782e')
        d.line([(4,11),(6,10),(8,10),(10,8),(12,9)],fill='#f0b74b')
        d.line([(5,12),(8,12),(11,11),(13,11)],fill='#d79439')
        d.point([(5,10),(9,9),(11,7),(12,11),(7,12)],fill='#fff0a6')
        d.point([(3,6),(9,3),(13,4),(6,5)],fill='#eec75f')
    im.paste(tile,(x,y))
    data['sprites'][key]=rect
im.save(atlas)
index.write_text(json.dumps(data,ensure_ascii=False,indent=2)+'\n')
