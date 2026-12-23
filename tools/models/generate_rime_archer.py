"""Author an icy palette and forehead chevron on OptiCraft's exact archer rig."""
import io
import json
import struct
from pathlib import Path
from PIL import Image

root=Path(__file__).resolve().parents[2]
mobs=root/'assets/mobs'
d=(mobs/'skeleton_archer.glb').read_bytes()
assert struct.unpack_from('<4sII',d)==(b'glTF',2,len(d))
n,kind=struct.unpack_from('<I4s',d,12);assert kind==b'JSON'
doc=json.loads(d[20:20+n])
bsize,kind=struct.unpack_from('<I4s',d,20+n);assert kind==b'BIN\0'
binary=bytearray(d[28+n:28+n+bsize])
del binary[doc['buffers'][0]['byteLength']:]
assert [i['name'] for i in doc['animations']]==['Idle','Walk','Attack']
assert {'Bow','Bowstring_Pull','Arrow_Prop'} <= {i.get('name') for i in doc['nodes']}
def material_image(i):
 v=doc['bufferViews'][doc['images'][i]['bufferView']]
 lo=v['byteOffset'];hi=lo+v['byteLength']
 return Image.open(io.BytesIO(binary[lo:hi])).convert('RGBA')
base=material_image(0);emission=material_image(1)
assert base.size==emission.size==(1024,512)
new=Image.new('RGBA',base.size);new_e=Image.new('RGBA',base.size,(0,0,0,255))
for y in range(base.height):
 for x in range(base.width):
  r,g,b,a=base.getpixel((x,y));er,eg,eb,_=emission.getpixel((x,y))
  luminance=(2*r+3*g+b)//6
  if max(er,eg,eb)>0:
   col=(172,218,227) if er>200 else (122,170,196)
   new_e.putpixel((x,y),(32,59,77,255) if er>200 else (20,35,50,255))
  elif max(r,g,b)==0:
   col=(0,0,0)
  elif r>=110 and g>=89:
   # Frosted bone: preserve original light/shadow values in the shared UV,
   # with cool slabs washed by blue rather than recoloring uniform highlights.
   grain=((x*7+y*11)%13-6) if (x+y*2)%7==0 else 0
   col=(luminance-16+grain,luminance+14+grain,luminance+32+grain)
  elif b>r*0.69 or (50<=r<=120 and g>r*.60 and b>g*.68):
   # Wind-worn dark blue cloth and desaturated seams.
   col=(luminance//2+8,luminance*3//4+16,luminance+26)
  else:
   col=(luminance//2+12,luminance//2+15,luminance*2//3+22)
  new.putpixel((x,y),tuple(max(0,min(255,c)) for c in col)+(a,))
# Mesh +Z forehead island spans x2…9 / y258…261. Stamp a diagonal knot
# with its highlight, visible on the face in ordinary stock nearest filtering.
for x,y in [(4,258),(5,258),(5,259),(6,260),(7,259),(7,258),(8,258)]:
 new.putpixel((x,y),(59,95,129,255))
for x,y in [(5,260),(6,261),(7,260)]:
 new.putpixel((x,y),(183,211,218,255))
# Cleanly replace the two data views, preserving exact offsets/payload for all
# non-image views (including the held-bow bones and animation samples).
for i,img in enumerate((new,new_e)):
 v=doc['bufferViews'][doc['images'][i]['bufferView']]
 h=io.BytesIO();img.save(h,format='PNG');packed=h.getvalue()
 off=v['byteOffset'];old_size=v['byteLength']
 binary[off:off+old_size]=bytes(old_size)
 binary.extend(bytes((-len(binary))%4))
 v['byteOffset']=len(binary);v['byteLength']=len(packed);binary.extend(packed)
doc['buffers'][0]['byteLength']=len(binary)
j=json.dumps(doc,ensure_ascii=False,separators=(',',':')).encode()
j+=b' '*((-len(j))%4);binary+=bytes((-len(binary))%4)
(mobs/'rime_archer.glb').write_bytes(struct.pack('<4sII',b'glTF',2,28+len(j)+len(binary))+struct.pack('<I4s',len(j),b'JSON')+j+struct.pack('<I4s',len(binary),b'BIN\0')+binary)
