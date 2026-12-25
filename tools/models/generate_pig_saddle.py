#!/usr/bin/env python3
"""Generate the original fitted pig saddle mesh and its tiny embedded pixel atlas."""
from io import BytesIO
from pathlib import Path
import json
import random
import struct
from PIL import Image

asset=Path(__file__).resolve().parents[2]/"assets/mobs/pig_saddle.glb"
tex=Image.new("RGBA",(64,32))
rng=random.Random(0x518A)
colors=((55,32,36),(95,50,44),(131,70,49),(161,92,58),
        (190,122,73),(153,110,59),(227,179,92),(85,67,63))
for i,(r,g,b) in enumerate(colors):
    for y in range(16):
        for x in range(16):
            # Fine deterministic grain; borders behave like stitched leather.
            v=rng.choice((-7,-5,-2,0,1,4,6))
            if i in (1,2,3,4) and y in (2,13):
                v+=11 if x%3!=0 else -3
            tex.putpixel((i%4*16+x,i//4*16+y),(r+v,g+v,b+v,255))

positions=[];normals=[];uvs=[];indices=[]
def box(lo,hi,col):
    cols=(col,)*6 if isinstance(col,int) else col
    for f,d in enumerate(((1,0,0),(-1,0,0),(0,1,0),(0,-1,0),(0,0,1),(0,0,-1))):
        a=f//2;u=2 if a==0 else 0;v=2 if a==1 else 1
        start=len(positions);c=cols[f]
        for k in range(4):
            p=list(lo);p[a]=lo[a] if f%2 else hi[a]
            p[u]=hi[u] if k&1 else lo[u];p[v]=hi[v] if k&2 else lo[v]
            p[1]-=.130 # seat underside y=.8715, slightly embedded in the .875 back
            positions.append(p);normals.append(d);uvs.append(((c%4*16+1.5+12*(k&1))/64,(c//4*16+1.5+12*(k>>1))/32))
        indices.extend(start+k for k in ((0,1,3,0,3,2) if f in (1,3,4) else (0,3,1,0,2,3)))

# Coordinates relative to the stock pig's Body joint (not a copy of pig geometry).
box((-.306,.189,-.314),(.306,.224,.261),(0,0,3,0,2,2))
box((-.276,.224,-.278),(.276,.252,.229),(2,2,4,0,3,3))
box((-.243,.253,-.215),(.243,.266,.163),(2,2,2,1,2,2))
box((-.279,.244,-.303),(.279,.325,-.240),(1,1,4,1,2,3))
box((-.264,.238,.181),(.264,.296,.258),(2,2,4,1,3,2))
for sign in (-1,1):
    def side(x,y,z,X,Y,Z,c):
        l,h=sorted((sign*x,sign*X));box((l,y,z),(h,Y,Z),c)
    side(.311,.094,-.287,.345,.222,.232,(2,2,4,0,1,1))
    side(.314,-.135,-.120,.344,.105,-.038,(1,1,2,0,2,2))
    side(.324,-.166,-.138,.352,-.081,-.020,5)
    side(.351,-.144,-.112,.361,-.103,-.047,6)
    side(.361,-.137,-.100,.365,-.111,-.061,7)

data=bytearray();views=[];accessors=[]
def blob(payload,target=None):
    data.extend(b"\x00"*((-len(data))%4))
    view=dict(buffer=0,byteOffset=len(data),byteLength=len(payload))
    if target:view["target"]=target
    views.append(view);data.extend(payload);return len(views)-1
def values(vals,elem,fmt,kind,target,bounds=False):
    bits=b"".join(struct.pack("<"+fmt*len(v),*v) for v in vals)
    a=dict(bufferView=blob(bits,target),componentType=elem,count=len(vals),type=kind)
    if bounds:a.update(min=list(map(min,zip(*vals))),max=list(map(max,zip(*vals))))
    accessors.append(a)
    return len(accessors)-1
p=values(positions,5126,"f","VEC3",34962,True)
n=values(normals,5126,"f","VEC3",34962)
uv=values(uvs,5126,"f","VEC2",34962)
i=values([(i,) for i in indices],5123,"H","SCALAR",34963)
png=BytesIO();tex.save(png,format="PNG");img=blob(png.getvalue())
data.extend(b"\x00"*((-len(data))%4))
doc=dict(asset=dict(version="2.0",generator="OptiCraft original pig saddle"),scene=0,scenes=[dict(nodes=[0])],
    nodes=[dict(name="Tawny pig saddle",mesh=0)],
    meshes=[dict(primitives=[dict(attributes=dict(POSITION=p,NORMAL=n,TEXCOORD_0=uv),indices=i,material=0)])],
    materials=[dict(name="Tawny leather and brass",pbrMetallicRoughness=dict(baseColorTexture=dict(index=0),metallicFactor=0,roughnessFactor=1))],
    images=[dict(bufferView=img,mimeType="image/png")],textures=[dict(source=0,sampler=0)],
    samplers=[dict(magFilter=9728,minFilter=9728,wrapS=33071,wrapT=33071)],buffers=[dict(byteLength=len(data))],
    bufferViews=views,accessors=accessors)
j=json.dumps(doc,separators=(",",":")).encode();j+=b" "*((-len(j))%4)
asset.write_bytes(struct.pack("<4sII",b"glTF",2,28+len(j)+len(data))+struct.pack("<I4s",len(j),b"JSON")+j+struct.pack("<I4s",len(data),b"BIN\0")+data)
print(len(positions),"vertices;",len(indices)//3,"triangles")
