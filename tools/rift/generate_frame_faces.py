"""Draw original Rift frame masonry and inset lens tiles from the Stage107 atlas."""
import json,random
from pathlib import Path
from PIL import Image,ImageDraw
root=Path(__file__).resolve().parents[2];ap=root/'assets/texture/texture_atlas.png';mp=root/'assets/atlases/blocks_main.atlas.json'
base=Image.open(ap).convert('RGBA');out=base.copy();m=json.loads(mp.read_text());changed=[]
for kind in ('empty_top','filled_top','carved_side','stone_bottom'):
 key='oc_rift_frame_'+kind;assert key not in m['sprites'];top=kind.endswith('top')
 x,y=next((x,y) for y in range(out.height-16,-1,-16) for x in range(out.width-16,-1,-16) if not out.crop((x,y,x+16,y+16)).getchannel('A').getbbox() and not any(x<r['x']+r['w'] and r['x']<x+16 and y<r['y']+r['h'] and r['y']<y+16 for r in m['sprites'].values()))
 rng=random.Random(522 if top else 527);t=Image.new('RGBA',(16,16))
 for a in range(16):
  for b in range(16):
   g=rng.choice((-4,-2,0,0,1,3,5))
   t.putpixel((a,b),(61+g,54+g,76+g,255))
 d=ImageDraw.Draw(t)
 d.line([(0,15),(0,0),(15,0)],fill='#736682');d.line([(1,14),(1,1),(14,1)],fill='#5e506e')
 d.line([(15,1),(15,15),(0,15)],fill='#242131');d.line([(14,2),(14,14),(1,14)],fill='#181624')
 if top:
  d.polygon([(5,3),(10,3),(12,5),(12,10),(10,12),(5,12),(3,10),(3,5)],fill='#87738f')
  d.polygon([(5,4),(10,4),(11,5),(11,10),(10,11),(5,11),(4,10),(4,5)],fill='#241c31')
  d.line([(4,9),(4,5),(5,4),(10,4),(11,5)],fill='#171321')
  d.line([(5,11),(10,11),(11,10),(11,7)],fill='#493b56')
  d.polygon([(5,6),(6,5),(9,5),(10,6),(10,9),(9,10),(6,10),(5,9)],fill='#1c1829')
  for p in [(2,2),(13,2),(2,13),(13,13)]:d.point(p,fill='#88726c')
  d.line([(6,1),(7,1),(7,2),(8,2),(8,1),(9,1)],fill='#a0849b')
  d.line([(6,14),(7,14),(7,13),(8,13),(8,14),(9,14)],fill='#7e607d')
  if kind=='filled_top':
   d.polygon([(6,6),(9,5),(10,7),(9,10),(6,10),(5,8)],fill='#694940')
   d.line([(5,8),(6,6),(9,5)],fill='#e0aa72');d.line([(6,10),(9,10),(10,8)],fill='#4a3342')
   d.polygon([(7,6),(9,6),(9,8),(8,9),(6,9),(6,8)],fill='#c7a4e0')
   d.line([(6,8),(7,7),(8,6),(9,6)],fill='#f6dcff');d.point((8,8),fill='#9573b5');d.point((10,7),fill='#f2ca91');d.point((7,9),fill='#d5b8ec')
  else:
   d.line([(6,9),(9,9),(9,8)],fill='#51435b');d.point((7,7),fill='#393047');d.point((8,8),fill='#30293d')
 elif kind=='carved_side':
  d.rectangle((2,3,13,12),fill='#42374f',outline='#2a2235')
  d.line([(2,12),(2,3),(13,3)],fill='#72627d');d.line([(13,4),(13,12),(3,12)],fill='#282232')
  d.line([(4,7),(6,5),(7,5),(9,7),(11,5)],fill='#8a7692');d.line([(4,8),(6,6),(7,6),(9,8),(11,6)],fill='#352a43')
  d.line([(5,9),(8,9),(9,10),(11,10)],fill='#896f87');d.point((3,5),fill='#aa876c');d.point((12,10),fill='#80695e')
 else:
  d.line([(2,8),(6,8),(8,6),(12,6),(13,5)],fill='#302739')
  d.line([(2,9),(6,9),(8,7),(12,7),(13,6)],fill='#4a4055')
 out.paste(t,(x,y));m['sprites'][key]=dict(x=x,y=y,w=16,h=16);changed.append((x,y,x+16,y+16))
out.save(ap,optimize=True)
for b in changed:out.paste(base.crop(b),b[:2])
assert out.tobytes()==base.tobytes()
mp.write_text(json.dumps(m,ensure_ascii=False,indent=2)+'\n')
p=root/'assets/blocks.json';s=p.read_text();old=json.loads(s)['blocks']
for frame,key in ((522,'oc_end_frame'),(527,'oc_end_frame_filled')):
 i=s.index(f'"id": {frame},');j=s.index('\n    },',i);entry=s[i:j]
 textures=dict(top='oc_rift_frame_'+('empty' if frame==522 else 'filled')+'_top',side='oc_rift_frame_carved_side',bottom='oc_rift_frame_stone_bottom')
 for face,name in textures.items():
  expr=f'"{face}": "{key}"';assert entry.count(expr)==1;entry=entry.replace(expr,f'"{face}": "{name}"')
 s=s[:i]+entry+s[j:]
for a,b in zip(old,json.loads(s)['blocks']):
 if a['id'] in (522,527):b['texture']=a['texture']
 assert a==b
p.write_text(s)
print('Frame tiles:',changed,'all prior RGBA and non-texture fields preserved.')
