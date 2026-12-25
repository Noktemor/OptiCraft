import json,sys
from pathlib import Path
from PIL import Image
r=Path(sys.argv[1]);d=json.loads((r/'assets/blocks.json').read_text());b=[x for x in d['blocks'] if x['id']==1282]
assert len(b)==1 and b[0]['name']=='Bat Spawn Egg' and b[0]['item'] and not b[0]['solid']
a=json.loads((r/'assets/atlases/blocks_main.atlas.json').read_text())['sprites']
s=a['oc_bat_spawn_egg'];assert (s['w'],s['h'])==(16,16)
for k,t in a.items():
    if k=='oc_bat_spawn_egg':continue
    assert s['x']+16<=t['x'] or s['x']>=t['x']+t['w'] or s['y']+16<=t['y'] or s['y']>=t['y']+t['h'],k
im=Image.open(r/'assets/texture/texture_atlas.png').convert('RGBA')
tile=im.crop((s['x'],s['y'],s['x']+16,s['y']+16))
assert len(set(tile.getdata()))>=5 and tile.getpixel((0,0))[3]==0
for lang in ('en','ru'):
    assert 'item.bat_spawn_egg' in json.loads((r/f'assets/lang/{lang}.json').read_text())
print("PASS unique item ID, non-overlapping original atlas sprite, translated name")
