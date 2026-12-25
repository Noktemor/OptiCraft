#!/usr/bin/env python3
"""Original pixel sprites and registry entries for existing fauna spawn eggs."""
import json
from pathlib import Path
from PIL import Image
ROOT=Path(__file__).resolve().parents[2]
atlas=ROOT/"assets/atlases/blocks_main.atlas.json"
image=ROOT/"assets/texture/texture_atlas.png"
blocks=ROOT/"assets/blocks.json"
new=[
 (1347,"Wolf Spawn Egg","wolf_spawn_egg","Яйцо призыва волка",((39,43,47),(148,159,166),(109,121,126),(67,76,82))),
 (1348,"Ocelot Spawn Egg","ocelot_spawn_egg","Яйцо призыва оцелота",((90,50,25),(217,169,76),(174,124,47),(72,46,29))),
 (1349,"Rabbit Spawn Egg","rabbit_spawn_egg","Яйцо призыва кролика",((92,67,56),(219,190,151),(178,146,108),(132,85,72))),
 (1350,"Squid Spawn Egg","squid_spawn_egg","Яйцо призыва спрута",((25,30,52),(74,89,132),(48,57,91),(133,171,185))),
 (1351,"Villager Spawn Egg","villager_spawn_egg","Яйцо призыва жителя",((59,38,26),(169,111,67),(126,84,48),(225,186,140))),
]
# Fix existing cow icon, which was sharing the horse's sprite.
cow=(492,"Cow Spawn Egg","cow_spawn_egg","Яйцо призыва коровы",((40,35,31),(201,190,170),(154,144,126),(66,49,42)))
d=json.loads(atlas.read_text());im=Image.open(image).convert("RGBA")
rows=[(0,0),(6,9),(5,10),(4,11),(4,11),(3,12),(3,12),(2,13),(2,13),(2,13),(3,12),(3,12),(4,11),(5,10),(6,9),(0,0)]
marks={(6,4),(7,4),(6,5),(9,7),(10,7),(9,8),(5,10),(6,10),(8,12)}
for idx,display,key,ru,palette in new+[cow]:
 name="oc_"+key
 if name in d["sprites"]:
  x,y=(d["sprites"][name][k] for k in ("x","y"))
 else:
  occupied=list(d["sprites"].values())
  x=y=-1
  for yy in range(0,im.height,16):
   for xx in range(0,im.width,16):
    if all(xx+16<=r["x"] or xx>=r["x"]+r["w"] or yy+16<=r["y"] or yy>=r["y"]+r["h"] for r in occupied):
     x,y=xx,yy;break
   if x>=0:break
  if x<0:raise RuntimeError("No free atlas cell")
  d["sprites"][name]={"x":x,"y":y,"w":16,"h":16}
  text=atlas.read_text();needle='  "sprites": {\n'
  entry=f'    "{name}": {{\n      "x": {x},\n      "y": {y},\n      "w": 16,\n      "h": 16\n    }},\n'
  assert needle in text
  atlas.write_text(text.replace(needle,needle+entry,1))
 tile=Image.new("RGBA",(16,16))
 for yy,(l,r) in enumerate(rows):
  if l==r==0:continue
  for xx in range(l,r+1):
   edge=xx==l or xx==r or yy in (1,14)
   shade=palette[0] if edge else palette[1] if xx<8 else palette[2]
   if not edge and (xx,yy) in marks:shade=palette[3]
   tile.putpixel((xx,yy),shade+(255,))
 im.paste(tile,(x,y));print(name,x,y)
im.save(image)
data=json.loads(blocks.read_text());ids={x["id"]:x for x in data["blocks"]}
text=blocks.read_text()
template=ids[1282]
for idx,display,key,ru,palette in new:
 name="oc_"+key
 entry={**template,"id":idx,"name":display,"texture":{"atlas":"blocks_main","top":name,"side":name,"bottom":name}}
 if idx in ids:
  assert ids[idx]==entry,(idx,ids[idx]);continue
 assert idx not in data["reserved_block_ids"]
 i=text.rfind("\n  ]");assert i>0
 text=text[:i]+",\n"+"\n".join("    "+line for line in json.dumps(entry,indent=2,ensure_ascii=False).splitlines())+text[i:]
# Only replace cow's exact registry object, not other eggs using the horse sprite.
import re
pattern=r'(    \{\n      "id": 492,.*?\n    \})'
m=re.search(pattern,text,flags=re.S);assert m
cow_entry=m.group(1);assert 'Cow Spawn Egg' in cow_entry
text=text[:m.start()]+cow_entry.replace('"egg_horse"','"oc_cow_spawn_egg"')+text[m.end():]
blocks.write_text(text)
json.loads(text)
for lang in ("en","ru"):
 p=ROOT/"assets/lang"/f"{lang}.json";text=p.read_text();parsed=json.loads(text)
 missing=[]
 for idx,display,key,ru,palette in new+[cow]:
  k="item."+key
  if k not in parsed:missing.append((k,display if lang=="en" else ru))
 if missing:
  i=text.rfind("}");text=text[:i].rstrip()+",\n"+",\n".join("  "+json.dumps(k,ensure_ascii=False)+": "+json.dumps(v,ensure_ascii=False) for k,v in missing)+"\n"+text[i:]
  p.write_text(text)
  json.loads(text)
