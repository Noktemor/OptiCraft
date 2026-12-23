#!/usr/bin/env python3
"""Original OptiCraft Snow Aurochs: two pixel-textured, rigid-skinned glTF models."""
import io,json,math,random,struct
from pathlib import Path
from PIL import Image
ROOT=Path(__file__).resolve().parents[2]

def build(calf):
    colors=[(107,90,78),(82,71,67),(145,133,116),(60,52,50),
            (72,62,58),(164,149,123),(203,191,153),(39,33,33),
            (128,102,80),(181,163,138),(98,86,77),(186,145,80)]
    if calf:
        colors[0],colors[1],colors[2],colors[4],colors[8]=(143,112,88),(112,85,73),(178,151,114),(93,73,64),(161,125,93)
    atlas=Image.new('RGBA',(64,48))
    for i,color in enumerate(colors):
        rng=random.Random(0x14a3+i);tx=i%4*16;ty=i//4*16
        for y in range(16):
            for x in range(16):
                grain=rng.choice((-7,-4,0,0,2,5,8))
                if i in (0,1,2,8,10): grain+=((x*19+(y//3)*17)%11)-5
                if i==2 and (x+y*y)%8==0: grain+=22
                atlas.putpixel((tx+x,ty+y),tuple(max(0,min(255,v+grain)) for v in color)+(255,))
    positions=[];normals=[];uvs=[];skin=[];indices=[]
    joints=['Root','Head','Fore.L','Fore.R','Hind.L','Hind.R','Tail']
    parents=[None,0,0,0,0,0,0]
    scale=(.62,.60,.57) if calf else (1,1,1)
    pivot=[(0,0,0),(0,1.07,.46),(-.32,.61,.45),(.32,.61,.45),(-.30,.57,-.53),(.30,.57,-.53),(0,1.00,-.83)]
    pivot=[tuple(a*b for a,b in zip(p,scale)) for p in pivot]
    def box(lo,hi,col,j=0,head_growth=None,frost=None):
        if calf and j==1 and head_growth is not False:
            anchor=(0,1.06,.54)
            lo,hi=(tuple(a+(b-a)*c for a,b,c in zip(anchor,q,(1.15,1.10,1.06))) for q in (lo,hi))
        lo,hi=(tuple(x*s for x,s in zip(q,scale)) for q in (lo,hi))
        for f,d in enumerate(((1,0,0),(-1,0,0),(0,1,0),(0,-1,0),(0,0,1),(0,0,-1))):
            color=frost if frost is not None and f==2 else col
            a=f//2;u=2 if a==0 else 0;v=2 if a==1 else 1;start=len(positions)
            for k in range(4):
                p=list(lo);p[a]=lo[a] if f%2 else hi[a];p[u]=hi[u] if k&1 else lo[u];p[v]=hi[v] if k&2 else lo[v]
                positions.append(tuple(p));normals.append(d);skin.append((j,0,0,0))
                uvs.append(((color%4*16+1.5+12*(k&1))/64,(color//4*16+1.5+12*(k>>1))/48))
            indices.extend(start+k for k in ((0,1,3,0,3,2) if f in (1,3,4) else (0,3,1,0,2,3)))

    # Chest-heavy profile, a low rump, then broad withers. Subtle frost on upward fur.
    box((-.403,.542,-.836),(.403,1.113,.505),0,frost=2)
    box((-.346,.576,-.899),(.346,1.047,-.57),8,frost=0)
    box((-.476,.506,.007),(.476,1.266,.626),1,frost=2)
    box((-.410,1.236,-.03),(.410,1.362,.476),2)
    box((-.358,.502,.429),(.357,1.127,.672),1)
    box((-.275,.421,.350),(.277,.660,.635),3)
    box((-.228,.371,.426),(.184,.531,.584),10)
    box((-.329,.480,-.590),(.329,.671,.079),4)
    for s in (-1,1):
        def flank(a,b,y,Y,z,Z,c,j=0,frost=None):
            x,X=sorted((s*a,s*b));box((x,y,z),(X,Y,Z),c,j,frost=frost)
        flank(.392,.453,.653,.908,-.315,.170,10)
        flank(.411,.466,.814,.943,-.065,.126,0)
        flank(.429,.481,.501,.666,.182,.412,3)
        flank(.452,.489,.622,.773,.31,.481,8)
        flank(.395,.421,1.017,1.059,-.563,-.385,2)
        if s<0:flank(.472,.501,.902,1.027,.199,.310,2)
        else:flank(.473,.502,.969,1.084,.291,.434,2)

        for j,z,cx in ((2+(s>0),.45,.32),(4+(s>0),-.53,.30)):
            flank(cx-.128,cx+.116,.273,.688,z-.121,z+.109,1 if z>0 else 0,j)
            flank(cx-.090,cx+.077,.095,.332,z-.082,z+.076,4,j)
            flank(cx-.104,cx+.102,0,.138,z-.090,z+.108,7,j)
            flank(cx-.096,cx+.095,.035,.070,z+.108,z+.112,3,j)
        # Side-facing eyes, outward ears and short squared horn tips (adult only).
        flank(.238,.374,1.004,1.098,.608,.753,1,1)
        flank(.319,.368,1.044,1.083,.747,.756,8,1)
        flank(.243,.259,.985,1.045,.794,.873,7,1)
        flank(.257,.262,1.007,1.030,.832,.862,11,1)
        flank(.072,.167,.831,.867,1.055,1.065,7,1)
        if not calf:
            flank(.222,.376,1.073,1.159,.723,.825,5,1)
            flank(.364,.440,1.092,1.188,.744,.831,6,1)
            flank(.432,.466,1.143,1.227,.766,.824,6,1)
        else:
            flank(.190,.221,1.109,1.144,.748,.808,8,1)
    box((-.256,.881,.676),(.255,1.160,.935),1,1,frost=2)
    box((-.202,1.071,.849),(.196,1.179,.965),2,1)
    box((-.208,.781,.860),(.208,.943,1.057),5,1)
    box((-.165,.759,.879),(.165,.819,1.041),3,1)
    box((-.042,.625,-.927),(.042,1.045,-.853),10,6)
    box((-.075,.519,-.976),(.075,.686,-.858),3,6)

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
    nodes=[dict(name='Aurochs Calf' if calf else 'Snow Aurochs',mesh=0,skin=0)]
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
    clip('Idle',[0,.5,1.,1.5,2.],[(1,1,[0,1,0,-1,0]),(6,2,[0,-9,0,8,0])])
    clip('Walk',[0,.16,.32,.48,.64],[(j,0,[a,0,-a,0,a]) for j,a in ((2,22),(3,-22),(4,-21),(5,21))]+[(1,0,[0,2,0,-2,0]),(6,2,[7,0,-7,0,7])])
    clip('Attack',[0,.14,.30,.46,.64],[(1,0,[0,19,37,23,0]),(6,2,[0,-8,-13,-9,0])])
    png=io.BytesIO();atlas.save(png,format='PNG');img=blob(png.getvalue())
    doc=dict(asset=dict(version='2.0',generator='OptiCraft original Snow Aurochs'),scene=0,scenes=[dict(nodes=[0,1])],nodes=nodes,
     meshes=[dict(primitives=[dict(attributes=dict(POSITION=P,NORMAL=N,TEXCOORD_0=UV,JOINTS_0=J,WEIGHTS_0=WT),indices=IX,material=0)])],
     skins=[dict(joints=list(range(1,len(joints)+1)),skeleton=1,inverseBindMatrices=ib)],animations=animations,
     materials=[dict(name='Frost on winter coat',pbrMetallicRoughness=dict(baseColorTexture=dict(index=0),metallicFactor=0,roughnessFactor=1))],
     images=[dict(bufferView=img,mimeType='image/png')],textures=[dict(source=0,sampler=0)],samplers=[dict(magFilter=9728,minFilter=9728,wrapS=33071,wrapT=33071)],
     buffers=[dict(byteLength=len(data))],bufferViews=views,accessors=accessors)
    j=json.dumps(doc,separators=(',',':')).encode();j+=b' '*((-len(j))%4);data+=b'\0'*((-len(data))%4)
    (ROOT/'assets/mobs'/('snow_aurochs_calf.glb' if calf else 'snow_aurochs.glb')).write_bytes(struct.pack('<4sII',b'glTF',2,28+len(j)+len(data))+struct.pack('<I4s',len(j),b'JSON')+j+struct.pack('<I4s',len(data),b'BIN\0')+data)
    print(f'{len(positions)} vertices, {len(indices)//3} triangles, bounds',accessors[0]['min'],accessors[0]['max'])

if __name__=='__main__':
    build(False)
    build(True)
