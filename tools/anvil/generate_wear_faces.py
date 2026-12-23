"""Generate two stages of OptiCraft anvil wear from its existing original faces."""
import copy,json
from pathlib import Path
from PIL import Image,ImageDraw

root=Path(__file__).resolve().parents[2]
a=root/'assets/texture/texture_atlas.png'
m=root/'assets/atlases/blocks_main.atlas.json'
raw=Image.open(a).convert('RGBA')
atlas=raw.copy()
manifest=json.loads(m.read_text())
sprites=manifest['sprites']
tiles=[]
def texture(key):
 r=sprites[key];x,y,w,h=(r[k] for k in ('x','y','w','h'))
 assert w==h==16
 return raw.crop((x,y,x+w,y+h))
def free():
 for y in range(atlas.height-16,-1,-16):
  for x in range(atlas.width-16,-1,-16):
   if atlas.crop((x,y,x+16,y+16)).getchannel('A').getbbox():continue
   if any(x<r['x']+r['w'] and r['x']<x+16 and y<r['y']+r['h'] and r['y']<y+16 for r in sprites.values()):continue
   return x,y
 raise RuntimeError('Four isolated 16px cells required')
def wear(stage,face):
 t=texture('oc_forge_'+face);d=ImageDraw.Draw(t)
 void='#26222a';deep='#322a33';metal='#66606b';steel='#8d8086'
 if face=='top':
  if stage=='chipped':
   d.polygon([(1,1),(5,1),(4,3),(2,3),(2,5),(1,5)],fill=deep)
   d.line([(2,5),(2,3),(4,3),(5,1)],fill=metal)
   d.line([(1,2),(3,2),(4,3),(5,3),(6,5)],fill=void)
   d.point((5,4),fill=steel)
  else:
   d.polygon([(0,0),(7,0),(5,2),(4,2),(3,5),(1,5),(0,7)],fill=deep)
   d.line([(1,5),(3,5),(4,2),(5,2),(7,0)],fill=metal)
   d.line([(1,1),(4,2),(6,5),(5,7),(8,8),(8,11),(11,12),(12,14),(14,15)],fill=void)
   d.line([(6,8),(5,10),(3,10),(2,12)],fill=void)
   d.line([(8,8),(10,7),(11,4)],fill=deep)
   d.point((6,4),fill=steel);d.point((7,8),fill=metal);d.point((10,11),fill=metal)
   d.polygon([(12,14),(13,12),(15,12),(15,15),(13,15)],fill=deep)
   d.point((14,12),fill=steel)
 else:
  if stage=='chipped':
   d.polygon([(0,1),(5,1),(4,3),(2,3),(1,5),(0,5)],fill=deep)
   d.line([(1,5),(2,3),(4,3),(5,1)],fill=metal)
   d.line([(3,3),(4,4),(6,4),(6,6)],fill=void)
   d.point((5,5),fill=steel)
  else:
   d.polygon([(0,0),(7,0),(6,2),(4,2),(3,4),(2,4),(2,6),(0,7)],fill=deep)
   d.line([(2,6),(2,4),(3,4),(4,2),(6,2),(7,0)],fill=metal)
   d.line([(4,2),(5,4),(7,4),(8,6),(7,8),(8,9),(8,11),(11,12),(12,15)],fill=void)
   d.line([(7,8),(5,8),(4,10),(2,10)],fill=void)
   d.line([(8,6),(10,5),(12,5),(13,3)],fill=deep)
   d.line([(9,9),(9,11),(11,11)],fill=metal);d.point((7,5),fill=steel)
   d.polygon([(12,14),(14,11),(15,11),(15,15),(13,15)],fill=deep)
   d.point((14,12),fill=steel)
 return t
for stage in ('chipped','damaged'):
 for face in ('top','side'):
  key=f'oc_anvil_{stage}_{face}';assert key not in sprites
  x,y=free();t=wear(stage,face);atlas.paste(t,(x,y))
  sprites[key]=dict(x=x,y=y,w=16,h=16);tiles.append((x,y,x+16,y+16))
atlas.save(a,optimize=True)
for r in tiles:atlas.paste(raw.crop(r),r[:2])
assert atlas.tobytes()==raw.tobytes()
m.write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+'\n')
p=root/'assets/blocks.json';s=p.read_text();base=json.loads(s)['blocks'];assert not any(b['id'] in (1257,1258) for b in base)
original=next(b for b in base if b['id']==678)
rows=[]
for id_,name,stage in [(1257,'Chipped Anvil','chipped'),(1258,'Damaged Anvil','damaged')]:
 row=copy.deepcopy(original);row.update(id=id_,name=name,drop=name)
 for f in ['top','side']:row['texture'][f]=f'oc_anvil_{stage}_{f}'
 rows.append(row)
i=s.rindex('\n  ]');out=s[:i]+',\n'+',\n'.join('    '+json.dumps(v,indent=2).replace('\n','\n    ') for v in rows)+s[i:]
assert json.loads(out)['blocks'][:-2]==base;p.write_text(out)
for lang,values in [('en',('Chipped Anvil','Damaged Anvil')),('ru',('Наковальня со сколом','Треснувшая наковальня'))]:
 p=root/f'assets/lang/{lang}.json';s=p.read_text();initial=json.loads(s);i=s.rindex('\n}')
 entries=dict(zip(('item.anvil.chipped','item.anvil.damaged'),values))
 assert not entries.keys()&initial.keys()
 out=s[:i]+',\n'+',\n'.join('  '+json.dumps(k)+': '+json.dumps(v,ensure_ascii=False) for k,v in entries.items())+s[i:]
 assert json.loads(out)==(initial|entries);p.write_text(out)
print('New textures in unused 16×16 tiles only:',tiles)
