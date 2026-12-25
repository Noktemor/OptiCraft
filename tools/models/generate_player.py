#!/usr/bin/env python3
"""OptiCraft's original default explorer: six textured cuboids, seven rigid joints.
The front inventory sprite is generated from the same actual face textures."""
import io,json,math,random,struct
from pathlib import Path
from PIL import Image
ROOT=Path(__file__).resolve().parents[2]
S=1.8/32
palette={
'H':'#382b2a','h':'#543a30','j':'#715044','D':'#282022',
's':'#bb845f','S':'#d6a77d','t':'#a66c50','T':'#e0b28c',
'e':'#e7e1cb','E':'#477e76','p':'#243f40','m':'#754b40',
'c':'#3b5753','C':'#4c6b61','v':'#56796a','V':'#2d423e','q':'#263633',
'b':'#493a33','B':'#77553d','l':'#9b764e','L':'#c8a375',
'n':'#353846','N':'#444b56','o':'#555c64','O':'#282c36',
'k':'#322d2c','K':'#4d3d35','r':'#645041','R':'#79604d',
'a':'#a45e45','A':'#bf8260','i':'#d0b88a','I':'#8e744f',
'.':'#00000000'}
def art(rows):
    assert all(len(row)==len(rows[0]) for row in rows), rows
    im=Image.new('RGBA',(len(rows[0]),len(rows)))
    from PIL import ImageColor
    im.putdata([ImageColor.getcolor(palette[c],'RGBA') for row in rows for c in row])
    return im
def varied(w,h,base,seed):
    rng=random.Random(seed)
    return art([''.join(rng.choice(base) for x in range(w)) for y in range(h)])
head_front=art([
'HHhhHHHH','HhHHhjhH','HhssShhH','hSSTSSsh',
'seESSeEs','sSSssSSs','ssSssSSs','tstmmstt'])
head_side1=art(['HhhHHHhh','HhHhHhhH','HHhHhHsS','HhHHhhsS','HhhHhSss','hHhHssss','HhHhstss','hHHhtttt'])
head_side2=art(['hHHHhhHH','hHhhHHhH','SshHhHhH','SshhHHhH','ssShHhhH','ssssHhhH','sstshHhH','tttthHHh'])
head_back=art(['HHhhhHHH','HhHHhHhH','HHhhHhHH','HhhhHHhH','HhHhhHHH','HHhHhHhH','HhhHHhhH','hHHhHhhH'])
head_top=art(['HHhHhHHh','HhHhhHhH','HHhHhHhH','HhHHhHHh','HHhHhjhH','HhHHhhHH','HHhHHhHH','HhHhhHHH'])
torso_front=art([
'VCCaaCCV','cCvAavCc','cCVaaVCc','cCvviVCc','cCvlIVCc','cCvlIVCc',
'cVclIVCc','CVCcCVCC','cCcccvCc','VVcccvVV','bbBBIBbb','bbBBiBbb'])
torso_back=art(['VCCccCCV','cCVvvVCc','cClvvICc','cClcvICc','cClcvICc','cClCvICc','cClcvICc','cClcvICc','cClcvICc','VVlcvIVV','bbBBBBbb','bbBBBBbb'])
arm_l=art(['VCCV','cCvC','cCvC','cCCV','ccCV','VccV','cvcV','VVVV','bbBb','SSss','sSSs','tSst'])
arm_r=art(['VCCV','CvCc','CVcC','VCCc','VCcc','VvcC','VccC','VVVV','bBbb','ssSS','sSSs','tsSt'])
leg_l=art(['NnNN','nNNo','nNNn','nNOn','oNnn','nNOO','nNnn','OONn','bBBb','KrrK','Krrk','kkkk'])
leg_r=art(['NNnN','oNNn','nNNn','nONn','nnNo','OONn','nnNn','nNOO','bBBb','KrrK','krRK','kkkk'])
def flank(rows):
    return art(rows)
def armside(seed):
    return art(['VCCV','cCCc','cCvc','cCcc','ccCV','CccV','cCVc','VVVV','bbbb','ssSs','sSss','ttst'])
def legside(seed):
    return art(['nNnN','nNoN','nNNn','NNnn','nOnn','nNnN','nNNn','OOnO','bBBb','KrrK','KKrk','kkkk'])
# face order +X,-X,+Y,-Y,+Z,-Z. Image row zero is the top edge.
parts=[
('Head',(-4,24,-4),(4,32,4),[head_side2,head_side1,head_top,varied(8,8,'ssttS',1),head_front,head_back],2),
('Torso',(-4,12,-2),(4,24,2),[flank(['CVVc','CvVc','Cccc','CVcc','CVcc','Cccc','CVcc','Cccc','CVcc','VVVV','bBBb','bbbb']),flank(['cVVC','cVvC','cccC','ccVC','ccVC','cccC','ccVC','cccC','ccVC','VVVV','bBBb','bbbb']),varied(8,4,'cCCV',2),varied(8,4,'bBbb',3),torso_front,torso_back],1),
('Arm.L',(-8,12,-2),(-4,24,2),[armside(4),armside(5),varied(4,4,'VCcc',6),varied(4,4,'stS',7),arm_l,armside(8)],3),
('Arm.R',(4,12,-2),(8,24,2),[armside(9),armside(10),varied(4,4,'VCcc',11),varied(4,4,'stS',12),arm_r,armside(13)],4),
('Leg.L',(-4,0,-2),(0,12,2),[legside(14),legside(15),varied(4,4,'nNn',16),varied(4,4,'kkK',17),leg_l,legside(18)],5),
('Leg.R',(0,0,-2),(4,12,2),[legside(19),legside(20),varied(4,4,'nNn',21),varied(4,4,'kkK',22),leg_r,legside(23)],6),
]
joints=['Root','Torso','Head','Arm.L','Arm.R','Leg.L','Leg.R']
parents=[None,0,1,1,1,0,0]
pivot=[(0,0,0),(0,12*S,0),(0,24*S,0),(-6*S,23*S,0),(6*S,23*S,0),(-2*S,12*S,0),(2*S,12*S,0)]
atlas=Image.new('RGBA',(128,128));positions=[];normals=[];uvs=[];skin=[];indices=[]
# Pack each unique face into its own padded tile, all texels actual UV pixels.
for part_idx,(name,lo,hi,faces,joint) in enumerate(parts):
    for f,d in enumerate(((1,0,0),(-1,0,0),(0,1,0),(0,-1,0),(0,0,1),(0,0,-1))):
        tex=faces[f];w,h=tex.size
        tile=part_idx*6+f;x=(tile%8)*16+2;y=(tile//8)*16+2
        atlas.paste(tex,(x,y))
        # Extend edges by a pixel for nearest sampling and mip safety.
        atlas.paste(tex.crop((0,0,w,1)),(x,y-1));atlas.paste(tex.crop((0,h-1,w,h)),(x,y+h))
        atlas.paste(tex.crop((0,0,1,h)),(x-1,y));atlas.paste(tex.crop((w-1,0,w,h)),(x+w,y))
        a=f//2;u=2 if a==0 else 0;v=2 if a==1 else 1;start=len(positions)
        for k in range(4):
            p=list(lo);p[a]=lo[a] if f%2 else hi[a];p[u]=hi[u] if k&1 else lo[u];p[v]=hi[v] if k&2 else lo[v]
            positions.append(tuple(c*S for c in p));normals.append(d);skin.append((joint,0,0,0))
            # Front faces are +Z, UVs are top-left; back/side left-right
            # orientation follows the outward-facing direction.
            right=k&1
            if f in (0,5):right=1-right
            top=(k>>1) if a!=1 else 1-(k>>1)
            uvs.append(((x+right*w)/128,(y+(1-top)*h)/128))
        indices.extend(start+k for k in ((0,1,3,0,3,2) if f in (1,3,4) else (0,3,1,0,2,3)))

def export():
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
    N=accessor(normals,5126,'f','VEC3',34962);UV=accessor(uvs,5126,'f','VEC2',34962)
    J=accessor(skin,5121,'B','VEC4',34962);WT=accessor([(1.,0.,0.,0.)]*len(positions),5126,'f','VEC4',34962)
    IX=accessor([(i,) for i in indices],5123,'H','SCALAR',34963)
    ib=accessor([(1,0,0,0,0,1,0,0,0,0,1,0,-x,-y,-z,1) for x,y,z in pivot],5126,'f','MAT4')
    nodes=[dict(name='Explorer',mesh=0,skin=0)]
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
        if name=='Walk':
            q=accessor([(0,y,0) for y in (-.10,0,-.10,0,-.10)],5126,'f','VEC3')
            chs.append(dict(sampler=len(sampler),target=dict(node=1,path='translation')))
            sampler.append(dict(input=ts,output=q,interpolation='LINEAR'))
        animations.append(dict(name=name,samplers=sampler,channels=chs))
    clip('Idle',[0,1,2],[(3,2,[-2,-4,-2]),(4,2,[2,4,2]),(2,1,[-1,1,-1])])
    clip('Walk',[0,.2,.4,.6,.8],[(3,0,[27,0,-27,0,27]),(4,0,[-27,0,27,0,-27]),(5,0,[-33,0,33,0,-33]),(6,0,[33,0,-33,0,33])])
    png=io.BytesIO();atlas.save(png,format='PNG');img=blob(png.getvalue())
    doc=dict(asset=dict(version='2.0',generator='OptiCraft Explorer model'),scene=0,scenes=[dict(nodes=[0,1])],nodes=nodes,
      meshes=[dict(primitives=[dict(attributes=dict(POSITION=P,NORMAL=N,TEXCOORD_0=UV,JOINTS_0=J,WEIGHTS_0=WT),indices=IX,material=0)])],
      skins=[dict(joints=list(range(1,len(joints)+1)),skeleton=1,inverseBindMatrices=ib)],animations=animations,
      materials=[dict(name='Explorer pixel skin',pbrMetallicRoughness=dict(baseColorTexture=dict(index=0),metallicFactor=0,roughnessFactor=1))],
      images=[dict(bufferView=img,mimeType='image/png')],textures=[dict(source=0,sampler=0)],samplers=[dict(magFilter=9728,minFilter=9728,wrapS=33071,wrapT=33071)],
      buffers=[dict(byteLength=len(data))],bufferViews=views,accessors=accessors)
    j=json.dumps(doc,separators=(',',':')).encode();j+=b' '*((-len(j))%4);data+=b'\0'*((-len(data))%4)
    (ROOT/'assets/mobs'/'player.glb').write_bytes(struct.pack('<4sII',b'glTF',2,28+len(j)+len(data))+struct.pack('<I4s',len(j),b'JSON')+j+struct.pack('<I4s',len(data),b'BIN\0')+data)
    # Keep the exact 16x32 footprint and eight-pixel cosmetic head overlay.
    sprite=Image.new('RGBA',(16,32))
    for (_,lo,hi,faces,_) in parts:sprite.paste(faces[4],(lo[0]+8,32-hi[1]))
    p=ROOT/'assets/texture/ui_atlas.png'
    ui=Image.open(p).convert('RGBA');ui.paste(sprite,(248,0));ui.save(p)
    print(len(positions),'vertices',len(indices)//3,'triangles',len(joints),'joints,',accessors[0]['max'])
if __name__=='__main__':export()
