"""Export original OptiCraft bay mule cubes and pixel atlas as glTF 2.0."""
import io,json,random,struct
from pathlib import Path
from PIL import Image
p=[];n=[];uv=[];idx=[]
colors=[(145,91,57),(119,69,49),(53,35,36),(179,147,113),(159,100,93),(30,22,29),(229,195,143),(44,33,34),(111,79,66)]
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
# Feet at 0, +Z forward. Saddle line and bag anchors match our donkey;
# added length is taken mostly up by the back. A raised shoulder ridge
# leaves the rider and bags on the shared equine attachment coordinates.
box((-.257,.732,-.727),(.257,1.212,.529),0)
box((-.220,.776,-.766),(.220,1.134,-.719),1)
box((-.215,1.165,.102),(.215,1.297,.455),0)
box((-.175,1.019,.306),(.177,1.462,.654),0)
box((-.102,1.264,.239),(.106,1.471,.347),2)
box((-.091,1.390,.336),(.094,1.504,.454),7)
box((-.189,1.241,.492),(.189,1.558,.846),1)
box((-.145,1.187,.718),(.149,1.331,.997),3)
box((-.135,1.161,.729),(.141,1.214,.975),8)
box((-.058,1.369,.837),(.041,1.484,.850),0)
for sign in (-1,1):
 def rb(a,b,y,Y,z,Z,c):
  x,X=sorted((sign*a,sign*b));box((x,y,z),(X,Y,Z),c)
 rb(.099,.170,1.518,1.758 if sign<0 else 1.742,.485,.599,1)
 rb(.103,.161,1.553,1.727 if sign<0 else 1.709,.596,.617,4)
 rb(.107,.159,1.697,1.758 if sign<0 else 1.742,.497,.594,2)
 rb(.183,.202,1.390,1.442,.726,.781,5)
 rb(.201,.205,1.414,1.441,.751,.774,6)
 rb(.073,.112,1.266,1.289,.993,1.005,5)
 for z in (-.551,.382):
  rb(.132,.221,.374,.853,z-.083,z+.087,1)
  rb(.140,.216,.109,.400,z-.072,z+.064,2)
  rb(.115,.239,0,.145,z-.094,z+.117,7)
box((-.050,.550,-.859),(.051,1.116,-.741),2)
box((-.069,.442,-.911),(.069,.688,-.804),7)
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
doc=dict(asset=dict(version='2.0',generator='OptiCraft original pack mule'),scene=0,scenes=[dict(nodes=[0])],nodes=[dict(mesh=0,name='Pack Mule')],meshes=[dict(primitives=[dict(attributes=dict(POSITION=0,NORMAL=1,TEXCOORD_0=2),indices=3,material=0)])],materials=[dict(pbrMetallicRoughness=dict(baseColorTexture=dict(index=0),metallicFactor=0,roughnessFactor=1))],images=[dict(bufferView=im,mimeType='image/png')],textures=[dict(source=0,sampler=0)],samplers=[dict(magFilter=9728,minFilter=9728,wrapS=33071,wrapT=33071)],buffers=[dict(byteLength=len(data))],bufferViews=views,accessors=acc)
j=json.dumps(doc,separators=(',',':')).encode();j+=b' '*((-len(j))%4);data+=b'\0'*((-len(data))%4)
(Path(__file__).resolve().parents[2] / 'assets/mobs/pack_mule.glb').write_bytes(struct.pack('<4sII',b'glTF',2,28+len(j)+len(data))+struct.pack('<I4s',len(j),b'JSON')+j+struct.pack('<I4s',len(data),b'BIN\0')+data)
print(len(p),len(idx)//3,acc[0]['min'],acc[0]['max'])
