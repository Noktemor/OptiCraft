"""Export original OptiCraft donkey cubes and pixel atlas as glTF 2.0."""
import io,json,random,struct
from pathlib import Path
from PIL import Image
p=[];n=[];uv=[];idx=[]
colors=[(103,110,121),(84,91,103),(52,56,68),(195,178,147),(157,112,109),(25,24,31),(240,224,190),(37,41,49),(149,126,105)]
atlas=Image.new('RGBA',(60,60))
for i,col in enumerate(colors):
 rng=random.Random(i);tx=(i%3)*20;ty=(i//3)*20
 for x in range(20):
  for y in range(20):
   g=rng.choice((-8,-4,-2,0,0,2,4,8))
   atlas.putpixel((tx+x,ty+y),tuple(max(0,min(255,a+g)) for a in col)+(255,))
def box(lo,hi,col):
 for f,d in enumerate(((1,0,0),(-1,0,0),(0,1,0),(0,-1,0),(0,0,1),(0,0,-1))):
  a=f//2;u=2 if a==0 else 0;v=2 if a==1 else 1;i=len(p);tx=(col%3)*20;ty=(col//3)*20
  for k in range(4):
   q=list(lo);q[a]=lo[a] if f%2 else hi[a];q[u]=hi[u] if k&1 else lo[u];q[v]=hi[v] if k&2 else lo[v]
   p.append(q);n.append(d);uv.append(((tx+1.5+14*(k&1))/60,(ty+1.5+14*(k>>1))/60))
  idx.extend(i+k for k in ((0,1,3,0,3,2) if f in (1,3,4) else (0,3,1,0,2,3)))
box((-.26,.72,-.61),(.26,1.19,.50),0)
box((-.224,.76,-.65),(.224,1.12,-.59),1)
box((-.18,.96,.23),(.18,1.43,.61),0)
box((-.136,1.18,.18),(.136,1.41,.29),2)
box((-.207,1.195,.46),(.207,1.495,.85),1)
box((-.184,1.105,.664),(.184,1.299,.965),3)
box((-.16,1.091,.69),(.16,1.112,.939),8)
for sign in (-1,1):
 def rb(a,b,y,Y,z,Z,c):
  x,X=sorted((sign*a,sign*b));box((x,y,z),(X,Y,Z),c)
 rb(.104,.185,1.462,1.775,.49,.615,2)
 rb(.105,.175,1.51,1.738,.614,.632,4)
 rb(.200,.216,1.34,1.404,.737,.791,5)
 rb(.215,.219,1.380,1.404,.765,.791,6)
 rb(.089,.126,1.212,1.24,.962,.971,5)
 for z in (-.48,.33):
  rb(.128,.234,.335,.862,z-.083,z+.089,1)
  rb(.14,.225,.107,.364,z-.066,z+.065,2)
  rb(.119,.241,0,.133,z-.092,z+.105,7)
box((-.049,.56,-.755),(.049,1.08,-.606),2)
box((-.074,.477,-.78),(.074,.63,-.617),7)
data=bytearray();views=[];acc=[]
def blob(b,target=None):
 data.extend(b'\0'*((-len(data))%4));v=dict(buffer=0,byteOffset=len(data),byteLength=len(b))
 if target:v['target']=target
 views.append(v);data.extend(b);return len(views)-1
for vals,d in ((p,3),(n,3),(uv,2)):
 acc.append(dict(bufferView=blob(b''.join(struct.pack('<'+'f'*d,*q) for q in vals),34962),componentType=5126,count=len(vals),type=f'VEC{d}'))
acc[0].update(min=list(map(min,zip(*p))),max=list(map(max,zip(*p))))
acc.append(dict(bufferView=blob(struct.pack('<'+'H'*len(idx),*idx),34963),componentType=5123,count=len(idx),type='SCALAR'))
b=io.BytesIO();atlas.save(b,format='PNG');im=blob(b.getvalue())
doc=dict(asset=dict(version='2.0',generator='OptiCraft original pack donkey'),scene=0,scenes=[dict(nodes=[0])],nodes=[dict(mesh=0,name='Pack Donkey')],meshes=[dict(primitives=[dict(attributes=dict(POSITION=0,NORMAL=1,TEXCOORD_0=2),indices=3,material=0)])],materials=[dict(pbrMetallicRoughness=dict(baseColorTexture=dict(index=0),metallicFactor=0,roughnessFactor=1))],images=[dict(bufferView=im,mimeType='image/png')],textures=[dict(source=0,sampler=0)],samplers=[dict(magFilter=9728,minFilter=9728,wrapS=33071,wrapT=33071)],buffers=[dict(byteLength=len(data))],bufferViews=views,accessors=acc)
j=json.dumps(doc,separators=(',',':')).encode();j+=b' '*((-len(j))%4);data+=b'\0'*((-len(data))%4)
Path('assets/mobs/pack_donkey.glb').write_bytes(struct.pack('<4sII',b'glTF',2,28+len(j)+len(data))+struct.pack('<I4s',len(j),b'JSON')+j+struct.pack('<I4s',len(data),b'BIN\0')+data)
print(len(p),len(idx)//3,acc[0]['min'],acc[0]['max'])
