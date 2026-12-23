"""Export the original OptiCraft Duskbound resident, with an embedded pixel atlas."""
import io,json,math,random,struct
from pathlib import Path
from PIL import Image
p=[];n=[];uv=[];idx=[]
colors=[(94,142,145),(61,108,108),(46,63,78),(125,135,136),(53,62,68),(236,164,67),(255,211,107),(50,44,47),(148,137,108)]
atlas=Image.new('RGBA',(60,60))
for i,col in enumerate(colors):
 rng=random.Random(i);tx=(i%3)*20;ty=(i//3)*20
 for x in range(20):
  for y in range(20):
   g=rng.choice((-8,-4,-2,0,0,2,4,8))
   atlas.putpixel((tx+x,ty+y),tuple(max(0,min(255,a+g)) for a in col)+(255,))
def box(lo,hi,col,pitch=0.0,pivot=(0,0,0)):
 c=math.cos(pitch);s=math.sin(pitch)
 def rotate(v,o):
  a,b=v[1]-o[1],v[2]-o[2]
  return (v[0],o[1]+c*a-s*b,o[2]+s*a+c*b)
 for f,d in enumerate(((1,0,0),(-1,0,0),(0,1,0),(0,-1,0),(0,0,1),(0,0,-1))):
  a=f//2;u=2 if a==0 else 0;v=2 if a==1 else 1;i=len(p);tx=(col%3)*20;ty=(col//3)*20
  for k in range(4):
   q=list(lo);q[a]=lo[a] if f%2 else hi[a];q[u]=hi[u] if k&1 else lo[u];q[v]=hi[v] if k&2 else lo[v]
   p.append(rotate(q,pivot));n.append(rotate(d,(0,0,0)));uv.append(((tx+1.5+14*(k&1))/60,(ty+1.5+14*(k>>1))/60))
  idx.extend(i+k for k in ((0,1,3,0,3,2) if f in (1,3,4) else (0,3,1,0,2,3)))

# Salt-stained fisherman tunic, drooping head and one coat sleeve rolled back.
box((-.258,.59,-.172),(.259,1.355,.197),1,.10,(0,.63,0))
box((-.286,.925,-.143),(.282,1.312,-.104),2,.10,(0,.63,0))
box((-.229,.69,.179),(.222,1.26,.219),0,.10,(0,.63,0))
box((-.226,.864,.203),(.226,.922,.238),7,.10,(0,.63,0))
box((-.087,.863,.235),(.063,.929,.259),8,.10,(0,.63,0))
box((-.213,.638,.176),(-.113,.781,.222),2,.10,(0,.63,0))
box((.069,.988,.197),(.163,1.084,.232),1,.10,(0,.63,0))
head=.19; hinge=(0,1.40,.10)
box((-.208,1.285,-.085),(.217,1.855,.289),3,head,hinge)
box((-.229,1.776,-.106),(.235,1.91,.313),2,head,hinge)
box((-.232,1.744,.007),(.239,1.788,.319),0,head,hinge)
box((-.192,1.388,.268),(.194,1.507,.337),4,head,hinge)
box((-.152,1.489,.313),(.158,1.565,.341),3,head,hinge)
box((-.165,1.599,.285),(.167,1.709,.311),4,head,hinge)
box((-.139,1.622,.308),(-.057,1.681,.321),5,head,hinge)
box((.056,1.629,.308),(.14,1.681,.321),5,head,hinge)
box((-.109,1.645,.319),(-.078,1.682,.328),6,head,hinge)
box((.087,1.649,.319),(.118,1.680,.328),6,head,hinge)
box((-.022,1.561,.303),(.044,1.622,.353),3,head,hinge)
for i,x in enumerate((-.36,.36)):
 p0=(x,1.22,.03); theta=-.23 if i else -.16
 box((x-.095,.687,-.092),(x+.095,1.257,.113),0 if i else 1,theta,p0)
 box((x-.083,.545+(i*.045),-.080),(x+.084,.747,.107),3,theta,p0)
 x=(-.135,.141)[i]
 z=(-.078,.034)[i]
 box((x-.096,.104,z-.108),(x+.096,.676,z+.104),2)
 box((x-.111,0,z-.104),(x+.110,.171,z+.157),7)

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
doc=dict(asset=dict(version='2.0',generator='OptiCraft original Duskbound villager'),scene=0,scenes=[dict(nodes=[0])],nodes=[dict(mesh=0,name='Duskbound villager')],meshes=[dict(primitives=[dict(attributes=dict(POSITION=0,NORMAL=1,TEXCOORD_0=2),indices=3,material=0)])],materials=[dict(pbrMetallicRoughness=dict(baseColorTexture=dict(index=0),metallicFactor=0,roughnessFactor=1))],images=[dict(bufferView=im,mimeType='image/png')],textures=[dict(source=0,sampler=0)],samplers=[dict(magFilter=9728,minFilter=9728,wrapS=33071,wrapT=33071)],buffers=[dict(byteLength=len(data))],bufferViews=views,accessors=acc)
j=json.dumps(doc,separators=(',',':')).encode();j+=b' '*((-len(j))%4);data+=b'\0'*((-len(data))%4)
Path('assets/mobs/villager_duskbound.glb').write_bytes(struct.pack('<4sII',b'glTF',2,28+len(j)+len(data))+struct.pack('<I4s',len(j),b'JSON')+j+struct.pack('<I4s',len(data),b'BIN\0')+data)
print(len(p),len(idx)//3,acc[0]['min'],acc[0]['max'])
