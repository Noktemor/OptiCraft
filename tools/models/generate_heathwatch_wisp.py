#!/usr/bin/env python3
"""Original rune-fired woodland spirit; rigid crystal fins and flying clip."""
import io,json,math,random,struct
from pathlib import Path
from PIL import Image
ROOT=Path(__file__).resolve().parents[2]
def build():
    colors=[(43,32,55),(68,45,86),(108,65,142),(28,24,39),(151,91,196),(235,194,255),(30,22,45),(82,51,117)]
    atlas=Image.new('RGBA',(64,32))
    for i,color in enumerate(colors):
        rng=random.Random(2981+i)
        for y in range(16):
            for x in range(16):
                n=rng.choice((-5,-3,0,2,4));atlas.putpixel((i%4*16+x,i//4*16+y),tuple(max(0,min(255,v+n)) for v in color)+(255,))
    positions=[];normals=[];uvs=[];skin=[];indices=[]
    joints=['Root','Wing.L','Wing.R'];parents=[None,0,0];pivot=[(0,.25,0),(-.17,.25,0),(.17,.25,0)]
    def box(lo,hi,col,j=0):
        for f,d in enumerate(((1,0,0),(-1,0,0),(0,1,0),(0,-1,0),(0,0,1),(0,0,-1))):
            a=f//2;u=2 if a==0 else 0;v=2 if a==1 else 1;start=len(positions)
            for k in range(4):
                p=list(lo);p[a]=lo[a] if f%2 else hi[a];p[u]=hi[u] if k&1 else lo[u];p[v]=hi[v] if k&2 else lo[v]
                positions.append(tuple(p));normals.append(d);skin.append((j,0,0,0))
                uvs.append(((col%4*16+1.5+12*(k&1))/64,(col//4*16+1.5+12*(k>>1))/32))
            indices.extend(start+k for k in ((0,1,3,0,3,2) if f in (1,3,4) else (0,3,1,0,2,3)))
    # Central stepped rune-stone with two separate bright eyes. Flat
    # planes form blocky crystal fins rather than an animal's membrane.
    box((-.13,.065,-.115),(.13,.33,.115),0)
    box((-.18,.19,-.145),(.18,.43,.145),1)
    box((-.125,.43,-.11),(.125,.485,.11),2)
    box((-.075,.485,-.075),(.075,.55,.075),4)
    box((-.135,.23,.145),(.135,.365,.156),3)
    box((-.105,.281,.156),(-.055,.336,.165),5)
    box((.055,.281,.156),(.105,.336,.165),5)
    box((-.025,.20,.156),(.025,.27,.166),4)
    box((-.075,0,-.065),(.075,.065,.065),2)
    for side in (-1,1):
        def fin(a,b,y,Y,z,Z,c,j):
            x,X=sorted((side*a,side*b));box((x,y,z),(X,Y,Z),c,j)
        j=1 if side<0 else 2
        fin(.14,.255,.21,.29,-.07,.04,2,j)
        fin(.24,.34,.18,.335,-.09,.02,7,j)
        fin(.33,.43,.215,.30,-.065,-.005,4,j)
        fin(.22,.32,.12,.19,-.04,.02,1,j)

    data=bytearray();views=[];accessors=[]
    def blob(payload,target=None):
        data.extend(b'\0'*((-len(data))%4));v=dict(buffer=0,byteOffset=len(data),byteLength=len(payload))
        if target:v['target']=target
        views.append(v);data.extend(payload);return len(views)-1
    def accessor(values,element,fmt,kind,target=None,limits=False):
        flat=b''.join(struct.pack('<'+fmt*len(v),*v) for v in values)
        accessors.append(dict(bufferView=blob(flat,target),componentType=element,count=len(values),type=kind))
        if limits:accessors[-1].update(min=list(map(min,zip(*values))),max=list(map(max,zip(*values))))
        return len(accessors)-1
    P=accessor(positions,5126,'f','VEC3',34962,True)
    N=accessor(normals,5126,'f','VEC3',34962)
    UV=accessor(uvs,5126,'f','VEC2',34962)
    J=accessor(skin,5121,'B','VEC4',34962)
    WT=accessor([(1.,0.,0.,0.)]*len(positions),5126,'f','VEC4',34962)
    IX=accessor([(i,) for i in indices],5123,'H','SCALAR',34963)
    ib=accessor([(1,0,0,0,0,1,0,0,0,0,1,0,-x,-y,-z,1) for x,y,z in pivot],5126,'f','MAT4')
    nodes=[dict(name='Rune Wisp',mesh=0,skin=0)]
    for i,name in enumerate(joints):
        parent=pivot[parents[i]] if i else (0,0,0)
        node=dict(name=name,translation=[x-y for x,y in zip(pivot[i],parent)])
        children=[j+1 for j,p in enumerate(parents) if p==i]
        if children:node['children']=children
        nodes.append(node)
    def axis_rot(axis,angle):
        a=math.radians(angle)*.5;v=[0.,0.,0.,math.cos(a)];v[axis]=math.sin(a);return v
    animations=[]
    def clip(name,times,courses):
        sampler=[];chs=[]
        ts=accessor([(t,) for t in times],5126,'f','SCALAR',limits=True)
        for j,axis,angles in courses:
            q=accessor([axis_rot(axis,a) for a in angles],5126,'f','VEC4')
            chs.append(dict(sampler=len(sampler),target=dict(node=j+1,path='rotation')))
            sampler.append(dict(input=ts,output=q,interpolation='LINEAR'))
        animations.append(dict(name=name,samplers=sampler,channels=chs))
    clip('Fly',[0,.10,.20,.30,.40],[(0,0,[0,3,0,-3,0]),(1,2,[-18,0,18,0,-18]),(2,2,[18,0,-18,0,18])])
    clip('Attack',[0,.2,.4],[(0,0,[-12,15,0]),(1,2,[0,-35,0]),(2,2,[0,35,0])])
    png=io.BytesIO();atlas.save(png,format='PNG');img=blob(png.getvalue())
    doc=dict(asset=dict(version='2.0',generator='OptiCraft original Rune Wisp'),scene=0,scenes=[dict(nodes=[0,1])],nodes=nodes,
     meshes=[dict(primitives=[dict(attributes=dict(POSITION=P,NORMAL=N,TEXCOORD_0=UV,JOINTS_0=J,WEIGHTS_0=WT),indices=IX,material=0)])],
     skins=[dict(joints=list(range(1,len(joints)+1)),skeleton=1,inverseBindMatrices=ib)],animations=animations,
     materials=[dict(name='Rune Wisp pixel atlas',pbrMetallicRoughness=dict(baseColorTexture=dict(index=0),metallicFactor=0,roughnessFactor=1))],
     images=[dict(bufferView=img,mimeType='image/png')],textures=[dict(source=0,sampler=0)],samplers=[dict(magFilter=9728,minFilter=9728,wrapS=33071,wrapT=33071)],
     buffers=[dict(byteLength=len(data))],bufferViews=views,accessors=accessors)
    j=json.dumps(doc,separators=(',',':')).encode();j+=b' '*((-len(j))%4);data+=b'\0'*((-len(data))%4)
    (ROOT/'assets/mobs'/'heathwatch_wisp.glb').write_bytes(struct.pack('<4sII',b'glTF',2,28+len(j)+len(data))+struct.pack('<I4s',len(j),b'JSON')+j+struct.pack('<I4s',len(data),b'BIN\0')+data)
    print(f'{len(positions)} vertices, {len(indices)//3} triangles, bounds',accessors[0]['min'],accessors[0]['max'])

if __name__=='__main__':
    build()
