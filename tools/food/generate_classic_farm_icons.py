#!/usr/bin/env python3
"""Original 16px sprites for the classic farming set, in blank atlas cells."""
import json
from pathlib import Path
from PIL import Image, ImageDraw

root=Path(__file__).resolve().parents[2]
atlas=root/'assets/texture/texture_atlas.png'
index=root/'assets/atlases/blocks_main.atlas.json'
im=Image.open(atlas).convert('RGBA')
manifest=json.loads(index.read_text())
names=['beetroot_seeds','beetroot',*[f'beetroot_crop_{i}' for i in range(4)],
       'beetroot_soup','pumpkin_pie','gold_nugget','golden_carrot']
for i,name in enumerate(names):
    key='oc_'+name
    x,y=16*i,288
    for other,s in manifest['sprites'].items():
        if other==key:
            assert s==dict(x=x,y=y,w=16,h=16)
        else:
            assert x>=s['x']+s['w'] or x+16<=s['x'] or y>=s['y']+s['h'] or y+16<=s['y'],other
    if key not in manifest['sprites']:
        assert not im.crop((x,y,x+16,y+16)).getchannel('A').getbbox()
    tile=Image.new('RGBA',(16,16)); p=ImageDraw.Draw(tile)
    if name=='beetroot_seeds':
        for u,v in [(4,8),(8,5),(10,10),(6,12),(12,7)]:
            p.rectangle((u,v,u+1,v+1),fill='#67382d')
            p.point((u,v),fill='#c29963')
    elif name=='beetroot':
        p.polygon([(3,8),(6,5),(10,6),(12,9),(11,12),(8,13),(7,15),(6,13),(4,12)],fill='#632738')
        p.polygon([(4,8),(7,6),(10,7),(11,9),(10,11),(6,12),(4,10)],fill='#ab3a55')
        p.line([(5,8),(6,7),(8,7)],fill='#d66371')
        p.line([(8,6),(6,2),(4,1)],fill='#3f773b',width=2)
        p.line([(8,6),(10,2),(12,1)],fill='#72ad49',width=2)
        p.point((7,3),fill='#9fcd5e')
    elif name.startswith('beetroot_crop_'):
        stage=int(name[-1])
        height=[4,6,9,11][stage]
        for u,offset in [(3,1),(7,0),(11,2),(13,3)]:
            peak=15-height+offset
            p.line((u,15,u,peak),fill='#365c2f')
            p.line((u,peak+4,u-2,peak+1),fill='#568744')
            p.line((u,peak+3,min(u+2,15),peak),fill='#79a24d')
        if stage>=2:
            p.rectangle((4,13,6,15),fill='#84314a')
            p.rectangle((8,12 if stage==3 else 14,10,15),fill='#a73754')
        if stage==3:
            p.rectangle((11,13,13,15),fill='#bf5264')
    elif name=='beetroot_soup':
        p.polygon([(1,7),(3,5),(12,5),(14,7),(14,10),(11,14),(4,14),(1,10)],fill='#43282a')
        p.polygon([(2,8),(13,8),(13,9),(11,12),(4,13),(2,10)],fill='#a5693d')
        p.polygon([(3,7),(5,6),(11,6),(12,8),(10,9),(4,9)],fill='#ab2946')
        p.line((5,8,10,8),fill='#d34c66')
        p.point((8,7),fill='#bed28b')
        p.line((5,11,9,11),fill='#d08c52')
    elif name=='pumpkin_pie':
        p.polygon([(1,8),(6,4),(9,4),(14,7),(14,11),(11,14),(4,14),(1,11)],fill='#623724')
        p.polygon([(2,8),(6,5),(9,5),(13,8),(10,11),(5,11)],fill='#dc8b3e')
        p.line([(3,8),(6,6),(9,6),(12,8)],fill='#f6ba67')
        p.line([(4,12),(10,12),(13,10)],fill='#a36d45')
    elif name=='gold_nugget':
        p.polygon([(3,8),(6,5),(11,6),(13,9),(10,12),(5,12)],fill='#9f5a24')
        p.polygon([(4,8),(7,6),(11,7),(12,9),(9,11),(5,10)],fill='#edb948')
        p.line((6,7,9,7),fill='#fff0a1')
    else:
        p.polygon([(2,14),(4,8),(7,5),(10,5),(12,8),(10,11),(4,14)],fill='#ab6a1c')
        p.polygon([(3,13),(5,8),(8,5),(11,7),(9,10)],fill='#ffc044')
        p.line((7,7,9,6),fill='#ffe992')
        p.line([(10,6),(10,2),(11,1)],fill='#668837',width=2)
        p.line([(11,6),(13,4),(14,4)],fill='#9bb64e',width=2)
    im.paste(tile,(x,y))
    manifest['sprites'][key]=dict(x=x,y=y,w=16,h=16)
im.save(atlas,optimize=True)
index.write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+'\n')
