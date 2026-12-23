#!/usr/bin/env python3
"""Draw the original cocoa crop textures and food tiles in free atlas cells."""
from pathlib import Path
import json
from PIL import Image,ImageDraw
root=Path(__file__).resolve().parents[2]
atlas=root/'assets/texture/texture_atlas.png'
index=root/'assets/atlases/blocks_main.atlas.json'
im=Image.open(atlas).convert('RGBA');data=json.loads(index.read_text())
for i,name in enumerate(('cocoa_beans','cookie','cocoa_pod_0','cocoa_pod_1','cocoa_pod_2')):
    key='oc_'+name;x,y=160+16*i,288
    for other,s in data['sprites'].items():
        if other==key:
            assert s==dict(x=x,y=y,w=16,h=16)
        else:
            assert x>=s['x']+s['w'] or x+16<=s['x'] or y>=s['y']+s['h'] or y+16<=s['y'],other
    if key not in data['sprites']:
        assert not im.crop((x,y,x+16,y+16)).getchannel('A').getbbox()
    tile=Image.new('RGBA',(16,16));d=ImageDraw.Draw(tile)
    if i==0:
        for a,b in ((3,9),(6,4),(10,8)):
            d.polygon([(a-1,b+2),(a,b),(a+2,b-1),(a+4,b+1),(a+3,b+4),(a+1,b+5)],fill='#503130')
            d.line((a,b+3,a+2,b+1),fill='#b96e4b')
            d.point((a+3,b+2),fill='#7d4538')
    elif i==1:
        d.polygon([(1,6),(4,3),(9,2),(13,4),(15,8),(13,12),(10,14),(5,14),(2,12)],fill='#6b3a28')
        d.polygon([(2,7),(5,4),(10,3),(13,5),(14,9),(12,12),(9,13),(5,13),(3,11)],fill='#bb793d')
        d.line([(4,6),(6,5),(10,4),(12,6)],fill='#ebad68')
        for a,b in ((6,6),(10,6),(5,10),(9,10),(12,9)):d.rectangle((a,b,a+1,b+1),fill='#62402d')
    else:
        stage=i-2
        base=('#769f44','#a0a74b','#bb6833')[stage]
        light=('#9ab95a','#d3c36b','#e49649')[stage]
        dark=('#4b7535','#717b3c','#793e2a')[stage]
        d.rectangle((0,0,15,15),fill=base)
        for a in (2,6,10,14):
            d.line((a,0,a-1,15),fill=dark,width=2)
            d.line((a+1,2,a,12),fill=light)
        d.line((0,0,15,0),fill=light);d.line((0,15,15,15),fill=dark)
    im.paste(tile,(x,y));data['sprites'][key]=dict(x=x,y=y,w=16,h=16)
im.save(atlas,optimize=True);index.write_text(json.dumps(data,ensure_ascii=False,indent=2)+'\n')
