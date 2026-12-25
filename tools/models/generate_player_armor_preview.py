#!/usr/bin/env python3
"""Produce seven material sets of four transparent equipped-skin sprites.
Palette/texels follow Mob_Armor_Texture; shapes follow the six-cuboid Explorer."""
from pathlib import Path
import json
from PIL import Image
ROOT=Path(__file__).resolve().parents[2]
palette=((120,78,54),(232,195,56),(187,191,198),(92,219,217),(126,126,126))
def pixel(material,x,y):
    if material==5:
        a=(x+2*((y//4)%2))%4;b=y%4
        if (a in (0,3))==(b in (0,3)):return (0,0,0,0)
        return (197,209,215,255) if b==0 or a==0 else (104,115,125,255)
    if material==6:
        shade=min(255,(pixel(0,x,y)[0]*255+85)//170)
        return shade,shade,shade,255
    h=((x//2)*37+(y//2)*73+material*19)^((x//2)*(y//2)*11)
    delta=h%9-4
    if material==0:
        delta*=3
        if x in (0,15) or y in (0,15):delta-=14
        if y in (1,14) and x%3==1:delta+=38
    else:
        delta*=2
        if y==0 or x==0:delta+=26
        elif y==15 or x==15:delta-=42
        elif y==1 or x==1:delta+=13
        elif x+y in (8,9) and 2<=x<=6:delta+=16
        elif (x,y) in ((12,11),(4,12)):delta-=13
    return tuple(max(0,min(255,c+delta)) for c in palette[material])+(255,)
# Body shape coordinates in the existing 16 x 32 front skin.
shapes=(
 ((4,0,12,3),(4,3,5,8),(11,3,12,8)), # open-faced helmet
 ((4,8,12,20),(0,8,4,13),(12,8,16,13)),
 ((4,20,8,29),(8,20,12,29)),
 ((4,29,8,32),(8,29,12,32)))
def overlay(material,slot):
    im=Image.new('RGBA',(16,32))
    for x0,y0,x1,y1 in shapes[slot]:
        for y in range(y0,y1):
            for x in range(x0,x1):
                u=min(15,int((x-x0+.5)*16/(x1-x0)))
                v=min(15,int((y-y0+.5)*16/(y1-y0)))
                im.putpixel((x,y),pixel(material,u,v))
    return im
def main():
    path=ROOT/'assets/texture/ui_atlas.png';atlas=Image.open(path).convert('RGBA')
    jpath=ROOT/'assets/atlases/ui_main.atlas.json';doc=json.loads(jpath.read_text())
    for material in range(7):
        for slot in range(4):
            x=material*18+1;y=113+slot*34;name=f'pa_{material}{slot}'
            for other,r in doc['sprites'].items():
                if other==name:continue
                assert x+16<=r['x'] or x>=r['x']+r['w'] or y+32<=r['y'] or y>=r['y']+r['h'],(name,other)
            atlas.paste(overlay(material,slot),(x,y))
            doc['sprites'][name]={'x':x,'y':y,'w':16,'h':32}
    atlas.save(path);jpath.write_text(json.dumps(doc,indent=1,ensure_ascii=False)+'\n')
    print('28 transparent skin overlays, originals preserved')
if __name__=='__main__':main()
