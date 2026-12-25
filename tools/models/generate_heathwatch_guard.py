#!/usr/bin/env python3
"""Original woodland guard; articulated voxel limbs, freely designed axe and pixel atlas."""
import io,json,math,random,struct
from pathlib import Path
from PIL import Image
ROOT=Path(__file__).resolve().parents[2]
def build():
    colors=[(46,48,41),(75,78,60),(111,110,76),(44,37,31),(138,98,53),(214,173,102),(126,124,111),(175,179,170)]
    atlas=Image.new('RGBA',(64,32))
    for i,color in enumerate(colors):
        rng=random.Random(2981+i)
        for y in range(16):
            for x in range(16):
                n=rng.choice((-5,-3,0,2,4));atlas.putpixel((i%4*16+x,i//4*16+y),tuple(max(0,min(255,v+n)) for v in color)+(255,))
    positions=[];normals=[];uvs=[];skin=[];indices=[]
    joints=['Root','Torso','Mask','Arm.L','Arm.R','Leg.L','Leg.R'];parents=[None,0,1,1,1,0,0];pivot=[(0,0,0),(0,.72,0),(0,1.37,0),(-.28,1.37,0),(.28,1.37,0),(-.13,.73,0),(.13,.73,0)]
    def box(lo,hi,col,j=0):
        for f,d in enumerate(((1,0,0),(-1,0,0),(0,1,0),(0,-1,0),(0,0,1),(0,0,-1))):
            a=f//2;u=2 if a==0 else 0;v=2 if a==1 else 1;start=len(positions)
            for k in range(4):
                p=list(lo);p[a]=lo[a] if f%2 else hi[a];p[u]=hi[u] if k&1 else lo[u];p[v]=hi[v] if k&2 else lo[v]
                positions.append(tuple(p));normals.append(d);skin.append((j,0,0,0))
                uvs.append(((col%4*16+1.5+12*(k&1))/64,(col//4*16+1.5+12*(k>>1))/32))
            indices.extend(start+k for k in ((0,1,3,0,3,2) if f in (1,3,4) else (0,3,1,0,2,3)))
    # A charcoal hood around a bronze face guard, short olive coat,
    # dark boots and leather belt. The tool is rigidly skinned to the
    # right arm so the actual melee tell swings it, not the torso alone.
    box((-.234,.76,-.155),(.234,1.39,.155),1,1)
    box((-.24,.75,-.166),(.24,.85,.166),3,1)
    box((-.055,.765,.167),(.055,.84,.182),5,1)
    box((-.235,1.23,-.17),(.235,1.40,.17),0,1)
    box((-.203,1.39,-.18),(.203,1.72,.19),0,2)
    box((-.21,1.64,-.18),(.21,1.76,.19),2,2)
    box((-.16,1.435,.19),(.16,1.64,.205),4,2)
    box((-.14,1.52,.206),(-.06,1.59,.215),3,2)
    box((.06,1.52,.206),(.14,1.59,.215),3,2)
    box((-.12,1.545,.216),(-.08,1.572,.222),5,2)
    box((.08,1.545,.216),(.12,1.572,.222),5,2)
    box((-.025,1.43,.207),(.025,1.53,.22),6,2)
    for side in (-1,1):
        def limb(a,b,y,Y,z,Z,c,j):
            x,X=sorted((side*a,side*b));box((x,y,z),(X,Y,Z),c,j)
        arm=3 if side<0 else 4
        leg=5 if side<0 else 6
        limb(.235,.393,1.24,1.44,-.17,.17,2,arm)
        limb(.25,.385,.94,1.25,-.12,.13,0,arm)
        limb(.245,.39,.79,.96,-.13,.14,4,arm)
        limb(.025,.226,.15,.77,-.13,.13,0,leg)
        limb(.018,.233,0,.20,-.15,.20,3,leg)
    # Original hatchet silhouette, accurately held in the right fist.
    box((.296,.64,.09),(.345,1.40,.14),3,4)
    box((.285,1.15,.07),(.356,1.35,.17),4,4)
    box((.283,1.22,.15),(.357,1.47,.32),6,4)
    box((.276,1.16,.28),(.364,1.53,.355),7,4)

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
    nodes=[dict(name='Forest Guard',mesh=0,skin=0)]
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
    clip('Idle',[0,1,2],[(1,2,[-1,1,-1]),(2,1,[-2,2,-2])])
    clip('Walk',[0,.2,.4,.6,.8],[(3,0,[24,0,-24,0,24]),(4,0,[-12,0,12,0,-12]),(5,0,[-33,0,33,0,-33]),(6,0,[33,0,-33,0,33])])
    clip('Attack',[0,.18,.35,.52,.68],[(4,0,[0,47,-88,-20,0]),(1,0,[0,-5,10,3,0]),(3,0,[0,-10,20,8,0])])
    png=io.BytesIO();atlas.save(png,format='PNG');img=blob(png.getvalue())
    doc=dict(asset=dict(version='2.0',generator='OptiCraft original Forest Guard'),scene=0,scenes=[dict(nodes=[0,1])],nodes=nodes,
     meshes=[dict(primitives=[dict(attributes=dict(POSITION=P,NORMAL=N,TEXCOORD_0=UV,JOINTS_0=J,WEIGHTS_0=WT),indices=IX,material=0)])],
     skins=[dict(joints=list(range(1,len(joints)+1)),skeleton=1,inverseBindMatrices=ib)],animations=animations,
     materials=[dict(name='Forest Guard pixel atlas',pbrMetallicRoughness=dict(baseColorTexture=dict(index=0),metallicFactor=0,roughnessFactor=1))],
     images=[dict(bufferView=img,mimeType='image/png')],textures=[dict(source=0,sampler=0)],samplers=[dict(magFilter=9728,minFilter=9728,wrapS=33071,wrapT=33071)],
     buffers=[dict(byteLength=len(data))],bufferViews=views,accessors=accessors)
    j=json.dumps(doc,separators=(',',':')).encode();j+=b' '*((-len(j))%4);data+=b'\0'*((-len(data))%4)
    (ROOT/'assets/mobs'/'heathwatch_guard.glb').write_bytes(struct.pack('<4sII',b'glTF',2,28+len(j)+len(data))+struct.pack('<I4s',len(j),b'JSON')+j+struct.pack('<I4s',len(data),b'BIN\0')+data)
    print(f'{len(positions)} vertices, {len(indices)//3} triangles, bounds',accessors[0]['min'],accessors[0]['max'])

if __name__=='__main__':
    build()
