"""Build an original desert skin on OptiCraft's unchanged zombie rig."""
import hashlib
import io
import json
import random
import struct
from pathlib import Path
from PIL import Image, ImageDraw

root = Path(__file__).resolve().parents[2]
source = root / 'assets/mobs/zombie.glb'
dest = root / 'assets/mobs/dune_worn.glb'
data = source.read_bytes()
tag, version, length = struct.unpack_from('<4sII', data)
assert (tag, version, length) == (b'glTF', 2, len(data))
n, kind = struct.unpack_from('<I4s', data, 12)
assert kind == b'JSON'
doc = json.loads(data[20:20+n])
bin_len, kind = struct.unpack_from('<I4s', data, 20+n)
assert kind == b'BIN\0'
binary = data[28+n:28+n+bin_len]
# The original rig owns all vertex, skin and animation buffers. Only replace
# the final image view. Its drawing uses the UV island regions, not a hue
# transform or sampled pixels of the prior map.
assert len(doc['images']) == 1 and len(doc['buffers']) == 1
image_index = doc['images'][0]['bufferView']
image_view = doc['bufferViews'][image_index]
offset = image_view['byteOffset']
assert image_index == len(doc['bufferViews'])-1
assert offset+image_view['byteLength'] == doc['buffers'][0]['byteLength']
assert Image.open(io.BytesIO(binary[offset:offset+image_view['byteLength']])).size == (64,64)
assert [a['name'] for a in doc['animations']] == ['Idle', 'Walk']
im=Image.new('RGBA',(64,64),(75,55,48,255))
def coat(rect, palette, seed):
    x0,y0,x1,y1=rect
    rng=random.Random(seed)
    for y in range(y0,y1):
        for x in range(x0,x1):
            base=palette[(x//4+2*(x//9)+seed)%len(palette)]
            # Broken, coarse warp lines with occasional abrasion at the ridge.
            g=rng.choice((-7,-4,-2,0,0,3,6))
            if (x+seed)%4==0:g-=4
            if y%5==1 and (x+seed)%7>1:g+=7
            im.putpixel((x,y),tuple(max(0,min(255,c+g)) for c in base)+(255,))
skin=((177,138,92),(162,121,81),(190,147,97),(156,117,80))
wraps=((117,75,55),(112,69,53),(128,85,62),(96,64,53))
pants=((105,84,67),(94,75,62),(113,91,72),(99,79,67))
dark=((78,55,46),(67,48,42),(87,62,48))
coat((16,0,32,16),pants,114);coat((32,0,48,16),skin,47)
coat((32,8,48,16),wraps,17);coat((36,8,43,13),skin,3)
coat((0,32,16,48),pants,49);coat((16,32,40,48),wraps,76)
coat((19,43,27,48),dark,31);coat((40,32,56,48),skin,92)
coat((40,42,56,48),wraps,63);coat((46,41,52,45),skin,5)
coat((0,48,32,56),skin,26);coat((8,56,24,64),skin,30)
d=ImageDraw.Draw(im)
# Worn wrappings over the upper brow, trailing along either side. The two
# tiny ember-brown gleams live in dark sockets rather than broad glow.
d.line([(0,49),(8,49),(12,48),(19,49),(24,48),(31,48)],fill='#836049')
d.line([(0,50),(5,50),(7,49),(9,49),(12,48),(15,49),(18,49)],fill='#b78a60')
d.line([(0,54),(8,54),(12,53),(17,54),(29,54),(31,53)],fill='#78523d')
d.line([(0,55),(8,55),(11,54),(16,55),(24,55),(30,55)],fill='#a17452')
for x in (9,13):
    d.rectangle((x,51,x+1,52),fill='#382b29')
    d.point((x+1,51),fill='#bc8747')
d.point((12,52),fill='#c19863')
d.line([(18,51),(19,52),(19,53)],fill='#754f3f')
d.line([(33,8),(38,7),(43,8),(47,7)],fill='#966747')
d.line([(41,43),(45,42),(49,44),(54,43)],fill='#94694f')
d.line([(17,35),(21,34),(27,36),(34,34),(39,35)],fill='#a96e50')
d.line([(18,42),(25,41),(29,42),(37,40)],fill='#8f6446')
d.line([(3,34),(6,35),(6,40),(8,41)],fill='#775b44')
d.line([(20,6),(21,8),(24,9),(24,12)],fill='#816248')
png=io.BytesIO();im.save(png,format='PNG');packed=png.getvalue()
image_view['byteLength']=len(packed)
doc['buffers'][0]['byteLength']=offset+len(packed)
j=json.dumps(doc,ensure_ascii=False,separators=(',',':')).encode();j+=b' '*((-len(j))%4)
b=binary[:offset]+packed;b+=b'\0'*((-len(b))%4)
out=struct.pack('<4sII',b'glTF',2,28+len(j)+len(b))+struct.pack('<I4s',len(j),b'JSON')+j+struct.pack('<I4s',len(b),b'BIN\0')+b
dest.write_bytes(out)
print('Dune Worn; original 64x64 image; retained identical original rig bytes:',offset,'SHA256',hashlib.sha256(out).hexdigest())
