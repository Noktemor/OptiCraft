"""Draw the Mine Spinner atlas while retaining the OptiCraft spider model and rig."""
import io,json,struct
from pathlib import Path
from PIL import Image
mobs=Path(__file__).resolve().parents[2]/'assets/mobs'
d=(mobs/'spider.glb').read_bytes()
assert struct.unpack_from('<4sII',d)==(b'glTF',2,len(d))
n,kind=struct.unpack_from('<I4s',d,12);assert kind==b'JSON'
g=json.loads(d[20:20+n]);length,kind=struct.unpack_from('<I4s',d,n+20);assert kind==b'BIN\0'
data=bytearray(d[n+28:n+28+length]);del data[g['buffers'][0]['byteLength']:]
assert [a['name'] for a in g['animations']]==['Idle','Walk','Attack']
assert len(g['skins'][0]['joints'])==19 and g['nodes'][2]['name']=='Abdomen'
uv_a=g['accessors'][2];uv_v=g['bufferViews'][uv_a['bufferView']]
jo_a=g['accessors'][3];jo_v=g['bufferViews'][jo_a['bufferView']]
uv0=uv_a.get('byteOffset',0)+uv_v.get('byteOffset',0)
jo0=jo_a.get('byteOffset',0)+jo_v.get('byteOffset',0)
assert uv_a['count']==jo_a['count'] and jo_a['componentType']==5123
count=0
for i in range(uv_a['count']):
    k=struct.unpack_from('<H',data,jo0+i*8)[0]
    u,v=struct.unpack_from('<ff',data,uv0+i*8)
    if k==2 and 0.125<=v<0.25:
        # The abdomen's original purple design shares color indices with the
        # face. Repoint just that design to its own pale mineral ramp.
        struct.pack_into('<ff',data,uv0+i*8,u,v+0.75)
        count+=1
assert count==84
charcoal=[(29,34,39),(38,47,54),(49,60,66),(57,74,80),(71,85,91),(82,101,106),(94,112,113),(109,123,119)]
rust=[(67,51,44),(93,57,43),(120,72,48),(145,82,48),(162,91,52),(183,105,57),(208,130,70),(189,104,54)]
features=[(204,131,72),(229,151,74),(248,190,122),(85,76,63),(111,99,78),(131,117,95),(151,137,109),(179,161,127)]
dust=[(100,104,88),(114,116,96),(127,130,107),(145,146,116),(162,164,129),(186,183,148),(198,194,157),(220,213,166)]
atlas=Image.new('RGBA',(64,64));em=Image.new('RGBA',(64,64),(0,0,0,255))
for y in range(64):
 for x in range(64):
  tx,ty=x//8,y//8;px,py=x%8,y%8
  if ty==0: c=charcoal[tx]
  elif ty==1:c=rust[tx]
  elif ty==2:
   c=features[tx]
   if tx<3:em.putpixel((x,y),[(24,10,4,255),(49,22,7,255),(72,35,12,255)][tx])
  elif ty==7:
   c=dust[tx]
  else:
   k=1+(ty==5)*2-(ty==6)
   c=charcoal[k]
   if ty==4 and py>=5 or ty==5 and py<=2:c=charcoal[min(k+2,7)]
   if ty in (4,5) and px in (2,5):c=tuple(v+5 for v in c)
  g0=((px*11+py*5+tx*13+ty*71)%11)-5
  if ty==7 and (px+2*py+tx)%11==0:g0+=9
  atlas.putpixel((x,y),tuple(max(0,min(255,v+g0)) for v in c)+(255,))
# Images are the final views; rebuild only their buffer slices.
a,v=[g['bufferViews'][h['bufferView']] for h in g['images']]
assert a['byteOffset']<v['byteOffset'] and v['byteOffset']+v['byteLength']==len(data)
assert max(i.get('byteOffset',0)+i['byteLength'] for i in g['bufferViews'][:-2])<=a['byteOffset']
del data[a['byteOffset']:]
for view,img in [(a,atlas),(v,em)]:
 data.extend(bytes((-len(data))%4))
 out=io.BytesIO();img.save(out,format='PNG');p=out.getvalue()
 view['byteOffset']=len(data);view['byteLength']=len(p);data.extend(p)
g['buffers'][0]['byteLength']=len(data)
j=json.dumps(g,ensure_ascii=False,separators=(',',':')).encode();j+=b' '*((-len(j))%4);data+=bytes((-len(data))%4)
(mobs/'mine_spinner.glb').write_bytes(struct.pack('<4sII',b'glTF',2,28+len(j)+len(data))+struct.pack('<I4s',len(j),b'JSON')+j+struct.pack('<I4s',len(data),b'BIN\0')+data)
print('Retained stock mesh and rig; new texture and remapped abdomen UV vertices:',count)
