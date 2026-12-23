#!/usr/bin/env python3
"""Original storm omen and masked rider, rigid-skinned OptiCraft voxel models."""
import io,json,math,random,struct
from pathlib import Path
from PIL import Image
ROOT=Path(__file__).resolve().parents[2]

def build(rider):
    colors=[(51,77,82),(34,48,59),(86,120,120),(25,32,43),
            (47,62,73),(162,103,72),(204,155,108),(34,28,42),
            (70,76,100),(172,166,208),(96,104,138),(227,210,250)]
    atlas=Image.new('RGBA',(64,48))
    for i,color in enumerate(colors):
        rng=random.Random(0x510146+i)
        tx=i%4*16;ty=i//4*16
        for y in range(16):
            for x in range(16):
                grain=rng.choice((-6,-3,0,0,1,3,6))
                if i in (0,1,2,4,8):
                    grain+=((x*17+(y//3)*13)%10)-5
                atlas.putpixel((tx+x,ty+y),tuple(max(0,min(255,v+grain)) for v in color)+(255,))
    positions=[];normals=[];uvs=[];skin=[];indices=[]
    joints=['Root','Head','Fore.L','Fore.R','Hind.L','Hind.R','Tail']
    parents=[None,0,0,0,0,0,0]
    pivot=[(0,0,0),(0,1.29,.39),(-.26,.80,.40),(.26,.80,.40),(-.26,.76,-.54),(.26,.76,-.54),(0,1.06,-.75)]
    if rider:
        joints+=['Rider.Torso','Rider.Mask','Rider.Arm.L','Rider.Arm.R']
        parents += [0,7,7,7]
        pivot += [(0,1.26,-.24),(0,2.25,-.18),(-.345,1.98,-.18),(.345,1.98,-.18)]
    def box(lo,hi,col,j=0,frost=None):
        for f,d in enumerate(((1,0,0),(-1,0,0),(0,1,0),(0,-1,0),(0,0,1),(0,0,-1))):
            color=frost if frost is not None and f==2 else col
            a=f//2;u=2 if a==0 else 0;v=2 if a==1 else 1;start=len(positions)
            for k in range(4):
                p=list(lo);p[a]=lo[a] if f%2 else hi[a];p[u]=hi[u] if k&1 else lo[u];p[v]=hi[v] if k&2 else lo[v]
                positions.append(tuple(p));normals.append(d);skin.append((j,0,0,0))
                uvs.append(((color%4*16+1.5+12*(k&1))/64,(color//4*16+1.5+12*(k>>1))/48))
            indices.extend(start+k for k in ((0,1,3,0,3,2) if f in (1,3,4) else (0,3,1,0,2,3)))

    # Narrow high equine body with broken teal shoulders, pointed ears and long muzzle.
    box((-.37,.72,-.72),(.37,1.24,.49),0,frost=2)
    box((-.365,.73,-.77),(.365,1.11,-.63),1)
    box((-.34,.73,.34),(.34,1.30,.59),4,frost=2)
    box((-.212,1.14,.35),(.212,1.70,.69),0,1)
    box((-.192,1.51,.49),(.192,1.81,.84),2,1,frost=4)
    box((-.147,1.35,.66),(.147,1.62,1.02),4,1)
    box((-.134,1.34,.83),(.134,1.50,1.065),3,1)
    box((-.085,1.38,.31),(.085,1.76,.49),3,1)
    box((-.067,1.48,.36),(.067,1.82,.52),8,1)
    box((-.085,.71,-1.00),(.085,1.15,-.71),3,6)
    box((-.070,.53,-1.08),(.070,.80,-.91),8,6)
    for s in (-1,1):
        def flank(a,b,y,Y,z,Z,c,j=0,frost=None):
            x,X=sorted((s*a,s*b));box((x,y,z),(X,Y,Z),c,j,frost=frost)
        flank(.10,.165,1.76,1.935,.50,.62,1,1)
        flank(.113,.155,1.82,1.928,.60,.629,8,1)
        flank(.188,.196,1.66,1.702,.722,.789,7,1)
        flank(.195,.201,1.67,1.696,.742,.779,11,1)
        flank(.370,.380,.94,1.005,-.28,.19,5)
        flank(.378,.388,1.003,1.059,-.46,-.18,6)
        flank(.363,.375,.895,.955,.09,.26,2)
        for j,z in ((2+(s>0),.40),(4+(s>0),-.54)):
            flank(.183,.343,.34,.894,z-.098,z+.098,1 if z>0 else 0,j)
            flank(.202,.322,.078,.362,z-.073,z+.070,4,j)
            flank(.174,.346,0,.137,z-.089,z+.128,3,j)
            flank(.205,.319,.173,.214,z+.071,z+.076,5,j)
    if rider:
        # Thin ghost with closed lilac mask, high scarf and open silhouette.
        box((-.295,1.194,-.475),(.295,1.314,.001),7)
        box((-.256,1.29,-.389),(.256,1.365,-.019),5)
        box((-.142,1.322,-.299),(.142,1.643,-.062),3,7)
        box((-.231,1.631,-.337),(.231,2.010,-.006),8,7,frost=10)
        box((-.148,1.664,-.004),(.148,1.936,.028),4,7)
        box((-.10,1.74,.029),(.10,1.78,.037),5,7)
        box((-.207,1.975,-.317),(.207,2.082,.015),9,7)
        box((-.180,2.079,-.298),(.180,2.155,-.027),7,7)
        box((-.222,2.091,-.317),(.222,2.553,.073),3,8)
        box((-.178,2.135,.074),(.178,2.491,.121),10,8)
        box((-.141,2.173,.122),(.141,2.393,.138),1,8)
        box((-.177,2.475,-.295),(.177,2.577,.079),8,8)
        box((-.153,2.100,.075),(.153,2.193,.122),8,8)
        for side in (-1,1):
            j=9+(side>0)
            a,b=sorted((side*.037,side*.130))
            box((a,2.35,.140),(b,2.387,.148),11,8)
            a,b=sorted((side*.265,side*.427))
            box((a,1.698,-.288),(b,2.055,-.064),8,j)
            a,b=sorted((side*.277,side*.412))
            box((a,1.480,-.223),(b,1.722,-.052),4,j)
            box((a,1.453,-.210),(b,1.526,-.061),9,j)
            a,b=sorted((side*.112,side*.402))
            box((a,1.178,-.306),(b,1.403,-.053),8,7)
            a,b=sorted((side*.352,side*.501))
            box((a,.874,-.255),(b,1.274,-.082),3,7)
            box((a,.815,-.198),(b,.947,.040),7,7)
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
    nodes=[dict(name='Storm Rider' if rider else 'Storm Omen',mesh=0,skin=0)]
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
    clip('Idle',[0,.5,1.,1.5,2.],[(1,1,[0,2,0,-2,0]),(6,2,[0,-6,0,5,0])]
         + ([(8,1,[0,3,0,-3,0])] if rider else []))
    clip('Walk',[0,.16,.32,.48,.64],[(j,0,[a,0,-a,0,a]) for j,a in ((2,20),(3,-20),(4,-17),(5,17))]
         +[(1,0,[0,2,0,-2,0]),(6,2,[7,0,-7,0,7])]
         + ([(7,0,[1,0,-1,0,1])] if rider else []))
    if rider:
        clip('Attack',[0,.16,.35,.53,.68],
             [(1,0,[0,-6,7,3,0]),(7,1,[0,-9,7,5,0]),
              (8,1,[0,6,2,-3,0]),(9,0,[0,-19,-29,-10,0]),
              (10,0,[0,45,-72,-25,0])])
    png=io.BytesIO();atlas.save(png,format='PNG');img=blob(png.getvalue())
    doc=dict(asset=dict(version='2.0',generator='OptiCraft original storm mounts'),scene=0,scenes=[dict(nodes=[0,1])],nodes=nodes,
     meshes=[dict(primitives=[dict(attributes=dict(POSITION=P,NORMAL=N,TEXCOORD_0=UV,JOINTS_0=J,WEIGHTS_0=WT),indices=IX,material=0)])],
     skins=[dict(joints=list(range(1,len(joints)+1)),skeleton=1,inverseBindMatrices=ib)],animations=animations,
     materials=[dict(name='Twilight slate, copper seams and lilac mask',pbrMetallicRoughness=dict(baseColorTexture=dict(index=0),metallicFactor=0,roughnessFactor=1))],
     images=[dict(bufferView=img,mimeType='image/png')],textures=[dict(source=0,sampler=0)],samplers=[dict(magFilter=9728,minFilter=9728,wrapS=33071,wrapT=33071)],
     buffers=[dict(byteLength=len(data))],bufferViews=views,accessors=accessors)
    j=json.dumps(doc,separators=(',',':')).encode();j+=b' '*((-len(j))%4);data+=b'\0'*((-len(data))%4)
    (ROOT/'assets/mobs'/('storm_rider.glb' if rider else 'storm_omen.glb')).write_bytes(struct.pack('<4sII',b'glTF',2,28+len(j)+len(data))+struct.pack('<I4s',len(j),b'JSON')+j+struct.pack('<I4s',len(data),b'BIN\0')+data)
    print(f'{len(positions)} vertices, {len(indices)//3} triangles, bounds',accessors[0]['min'],accessors[0]['max'])

if __name__=='__main__':
    build(False)
    build(True)
