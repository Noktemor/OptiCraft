"""Append original muted sage Weakness variants to the Stage125 catalog."""
import copy,json
from pathlib import Path
from PIL import Image,ImageDraw
root=Path(__file__).resolve().parents[2]
atlas=root/'assets/texture/texture_atlas.png';manifest=root/'assets/atlases/blocks_main.atlas.json'
base=Image.open(atlas).convert('RGBA');out=base.copy();m=json.loads(manifest.read_text());tiles=[]
blocks=[];recs=[];locale={'en':{},'ru':{}}
ru=['Слабость','Бросковая слабость','Туманная слабость','Стрела слабости']
en=['Weakness Draught','Weakness Splash','Lingering Weakness','Tipped Arrow of Weakness']
keys=['draught','splash','lingering','arrow']
refs=['Weakness Draught','Weakness Splash','Lingering Regeneration','Tipped Arrow of Regeneration']
ids={(0,2):1262,(1,2):1263,(2,0):1264,(2,2):1265,(3,0):1266,(3,2):1267}
old=json.loads((root/'assets/blocks.json').read_text())['blocks']
assert not any(1262<=b['id']<=1267 for b in old)
for form in range(4):
 for tier in ((2,) if form<2 else (0,2)):
  ident=ids[form,tier]
  key='oc_weakness_'+keys[form]+['','_ii','_extended'][tier]
  display=en[form]+['',' II',' Extended'][tier]
  x,y=next((x,y) for y in range(out.height-16,-1,-16) for x in range(out.width-16,-1,-16) if not out.crop((x,y,x+16,y+16)).getchannel('A').getbbox() and not any(x<r['x']+r['w'] and r['x']<x+16 and y<r['y']+r['h'] and r['y']<y+16 for r in m['sprites'].values()))
  t=Image.new('RGBA',(16,16));d=ImageDraw.Draw(t)
  outline='#242c3e';glass='#b3bbac';gleam='#ececce'
  ember=[('#54665c','#8ba495','#c9dac4'),('#455e50','#80af93','#bde1c8'),('#617875','#a5beb1','#e6e3bc')][tier]
  if form==0:
   d.polygon([(5,1),(10,1),(10,6),(13,9),(13,12),(11,14),(4,14),(2,12),(2,9),(5,6)],fill=outline)
   d.polygon([(6,4),(9,4),(9,6),(12,9),(12,12),(10,13),(4,13),(3,11),(3,9),(6,7)],fill=glass)
   d.rectangle((5,1,10,3),fill='#9b634e');d.line((5,1,10,1),fill='#d6a17b')
   d.line([(6,5),(6,7),(4,9)],fill=gleam)
   d.polygon([(3,10),(12,9),(12,12),(10,13),(4,13)],fill=ember[0])
  elif form==1:
   d.polygon([(10,1),(13,2),(14,4),(11,6),(13,8),(14,11),(11,14),(5,14),(2,11),(3,7),(8,6),(10,4)],fill=outline)
   d.polygon([(4,8),(8,7),(11,8),(13,11),(10,13),(5,13),(3,11)],fill=glass)
   d.polygon([(4,10),(10,8),(13,11),(10,13),(5,13)],fill=ember[0])
   d.line([(9,6),(11,5),(12,3)],fill=gleam);d.line((10,1,13,2),fill='#c1805e')
  elif form==2:
   d.polygon([(6,1),(9,1),(10,3),(10,6),(12,7),(14,10),(13,13),(10,14),(4,14),(1,12),(2,9),(5,6),(5,3)],fill=outline)
   d.polygon([(6,4),(9,4),(9,7),(12,8),(13,11),(12,12),(9,13),(4,13),(2,11),(4,8),(6,7)],fill=glass)
   d.polygon([(3,11),(5,9),(9,9),(12,11),(9,13),(4,13)],fill=ember[0])
   d.rectangle((6,2,9,4),fill='#9b634e');d.line((6,2,9,2),fill=gleam)
   d.arc((3,8,12,13),190,340,fill=gleam)
  else:
   d.line([(2,13),(13,2)],fill=outline,width=3)
   d.line([(3,12),(11,4)],fill='#c0966c')
   d.polygon([(10,2),(14,1),(14,5),(11,6),(9,4)],fill=ember[0])
   d.line([(11,2),(14,1),(13,4)],fill=ember[2])
   d.polygon([(1,10),(3,9),(5,12),(3,14),(1,14)],fill=ember[1])
   d.line((1,13,3,11),fill=gleam)
  if form<3:
   d.polygon([(6,11),(7,8),(8,10),(9,9),(10,11),(8,12)],fill=ember[1]);d.point((8,11),fill=ember[2])
  if tier==1:
   d.point((3,4),fill=ember[2]);d.point((4,5),fill=ember[1])
  if tier==2:
   d.line((2,4,4,4),fill=ember[2]);d.point((2,5),fill=ember[1])
  out.paste(t,(x,y));tiles.append((x,y,x+16,y+16));m['sprites'][key]=dict(x=x,y=y,w=16,h=16)
  item=copy.deepcopy(next(b for b in old if b['name']==refs[form]))
  item.update(id=ident,name=display)
  for side in ('top','side','bottom'):item['texture'][side]=key
  blocks.append(item)
  lk='item.'+('weakness' if form<2 else 'lingering' if form==2 else 'tipped')+'.'+str(ident)
  locale['en'][lk]=display;locale['ru'][lk]=ru[form]+['',' II',' (длительная)'][tier]
  if form==3:recs.append(dict(name='tipped_arrow_weakness'+['','_ii','_extended'][tier],type='shaped',pattern=['AAA','APA','AAA'],key={'A':'Arrow','P':en[2]+['',' II',' Extended'][tier]},output={'item':display,'count':8}))
out.save(atlas,optimize=True)
for b in tiles:out.paste(base.crop(b),b[:2])
assert out.tobytes()==base.tobytes()
manifest.write_text(json.dumps(m,ensure_ascii=False,indent=2)+'\n')
for p,k,v in [((root/'assets/blocks.json'),'blocks',blocks),((root/'assets/recipe.json'),'recipes',recs)]:
 s=p.read_text();data=json.loads(s)[k];i=s.rindex('\n  ]')
 assert not any(n['name']==old['name'] for n in v for old in data)
 p.write_text(s[:i]+',\n'+',\n'.join('    '+json.dumps(a,indent=2).replace('\n','\n    ') for a in v)+s[i:])
 assert json.loads(p.read_text())[k][:-len(v)]==data
for c,vals in locale.items():
 p=(root/f'assets/lang/{c}.json');s=p.read_text();i=s.rindex('\n}')
 assert not (set(json.loads(s))&set(vals))
 p.write_text(s[:i]+',\n'+',\n'.join('  '+json.dumps(k)+': '+json.dumps(v,ensure_ascii=False) for k,v in vals.items())+s[i:])
print('New original 16x16 tiles (all existing pixels preserved):',tiles)
