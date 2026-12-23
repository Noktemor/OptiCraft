"""Add Stage107 original Rift Lens icon, recipe, and player-facing strings."""
import json
from pathlib import Path
from PIL import Image,ImageDraw
root=Path(__file__).resolve().parents[2]
atlas=root/'assets/texture/texture_atlas.png'
manifest=root/'assets/atlases/blocks_main.atlas.json'
base=Image.open(atlas).convert('RGBA');out=base.copy();m=json.loads(manifest.read_text())
key='oc_rift_lens';assert key not in m['sprites']
x,y=next((x,y) for y in range(out.height-16,-1,-16) for x in range(out.width-16,-1,-16) if not out.crop((x,y,x+16,y+16)).getchannel('A').getbbox() and not any(x<r['x']+r['w'] and r['x']<x+16 and y<r['y']+r['h'] and r['y']<y+16 for r in m['sprites'].values()))
t=Image.new('RGBA',(16,16));d=ImageDraw.Draw(t)
# Narrow diagonal lavender glass clamped into asymmetric squared brass rails.
d.polygon([(1,10),(2,8),(4,8),(4,5),(8,1),(11,1),(12,4),(14,4),(14,7),(12,8),(12,11),(8,15),(5,15),(4,13),(2,13)],fill='#342838')
d.polygon([(2,9),(5,9),(5,6),(9,2),(11,2),(11,5),(13,5),(13,7),(11,7),(11,10),(7,14),(5,14),(5,12),(2,12)],fill='#965b42')
d.line([(3,9),(6,9),(6,6),(9,3),(10,3)],fill='#e9b16e');d.line([(6,13),(7,13),(10,10),(10,7),(12,6)],fill='#be8e56')
d.polygon([(6,9),(6,7),(9,4),(10,5),(10,8),(7,11),(6,11)],fill='#533f77')
d.polygon([(7,8),(7,7),(9,5),(9,8),(7,10)],fill='#a28dcc')
d.line([(7,8),(8,7),(9,6)],fill='#e4d7f6');d.point((8,8),fill='#7e66ac')
d.point((3,11),fill='#d59d5b');d.point((11,6),fill='#f0cd90')
out.paste(t,(x,y));out.save(atlas,optimize=True)
box=(x,y,x+16,y+16);out.paste(base.crop(box),(x,y));assert out.tobytes()==base.tobytes()
m['sprites'][key]=dict(x=x,y=y,w=16,h=16);manifest.write_text(json.dumps(m,ensure_ascii=False,indent=2)+'\n')
p=root/'assets/blocks.json';old=p.read_text();i=old.index('"id": 526,');end=old.index('\n    },',i)
s=old[i:end];assert s.count('oc_eye_ender')==3 and '"name": "Eye Of Ender"' in s
asset=old[:i]+s.replace('oc_eye_ender',key)+old[end:]
for block in (522,527):
 start=asset.index(f'"id": {block},');stop=asset.index('\n    },',start)
 entry=asset[start:stop]
 asset=asset[:start]+entry.replace('      "state": "Solid",','      "state": "Solid",\n      "orientation": "facing",')+asset[stop:]
p.write_text(asset)
p=root/'assets/recipe.json';s=p.read_text();old=json.loads(s)['recipes'];i=s.rindex('\n  ]')
r=dict(name='rift_lens',type='shapeless',ingredients=[dict(item=k,count=1) for k in ('Lapis Lazuli','Quartz Crystal')],output=dict(item='Eye Of Ender',count=2))
def sig(a):return sorted((str(v.get('item')),v.get('count',1)) for v in a.get('ingredients',[]))
assert not any(a.get('name')==r['name'] or (a.get('type')=='shapeless' and sig(a)==sig(r)) for a in old)
p.write_text(s[:i]+',\n    '+json.dumps(r,indent=2).replace('\n','\n    ')+s[i:])
keys=['item.rift_lens']+['rift.lens.'+q for q in 'seeking no_signal notice arrival above below n ne e se s sw w nw'.split()]
en=['Rift Lens','The lens is searching for a signal...','The lens found no signal.','Rift Lens: {0}, about {1} blocks.','The lens points here.','Above','Below','North','Northeast','East','Southeast','South','Southwest','West','Northwest']
ru=['Линза Разлома','Линза ищет сигнал...','Линза не уловила сигнал.','Линза Разлома: {0}, около {1} бл.','Линза указывает на это место.','Выше','Ниже','Север','Северо-восток','Восток','Юго-восток','Юг','Юго-запад','Запад','Северо-запад']
for lang,vals in [('en',en),('ru',ru)]:
 p=root/f'assets/lang/{lang}.json';s=p.read_text();i=s.rindex('\n}');assert not set(keys)&set(json.loads(s))
 p.write_text(s[:i]+',\n'+',\n'.join('  '+json.dumps(k)+': '+json.dumps(v,ensure_ascii=False) for k,v in zip(keys,vals))+s[i:])
print('Rift Lens original 16×16 icon:',box,'unchanged pixels outside cell')
