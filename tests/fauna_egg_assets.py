import json,hashlib
from pathlib import Path
from PIL import Image
r=Path(__file__).resolve().parents[1]/"assets"
d=json.load(open(r/"atlases/blocks_main.atlas.json"))["sprites"]
im=Image.open(r/"texture/texture_atlas.png").convert("RGBA")
data=json.load(open(r/"blocks.json"))["blocks"]
ids={x["id"]:x for x in data}
names=["wolf","ocelot","rabbit","squid","cow"];hashes=set()
for idx,name in zip([1347,1348,1349,1350,492],names):
 key="oc_"+name+"_spawn_egg";s=d[key]
 assert s["w"]==s["h"]==16
 t=im.crop((s["x"],s["y"],s["x"]+16,s["y"]+16));px=list(t.get_flattened_data())
 assert 60<sum(a>0 for r,g,b,a in px)<220
 assert len(set(px))>=5
 hashes.add(hashlib.sha256(t.tobytes()).hexdigest())
 assert all(ids[idx]["texture"][side]==key for side in ("top","bottom","side"))
 assert ids[idx]["item"] is True
 for k,other in d.items():
  if k==key:continue
  assert s["x"]+16<=other["x"] or s["x"]>=other["x"]+other["w"] or s["y"]+16<=other["y"] or s["y"]>=other["y"]+other["h"],(key,k)
assert len(hashes)==5
print("PASS five distinct original 16x16 egg sprites, disjoint atlas cells, exact registry links")
