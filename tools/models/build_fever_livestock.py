#!/usr/bin/env python3
"""Original heavy voxel livestock. Preserve the existing skeletal transforms,
skin matrices and all clip samples; build new geometry and pixel atlases.
Rig seeds are compact extracts of the project's previous model animations."""
from pathlib import Path
import base64,copy,io,json,math,struct,sys,random
from PIL import Image,ImageDraw
from build_fever_fauna import ROOT,Model,tint
RIGS=Path(__file__).parent/'fever_rigs'

def glb_read(path):
    d=path.read_bytes();n=struct.unpack_from('<I',d,12)[0]
    return json.loads(d[20:20+n]),d[28+n:]

def glb_write(path,j,b):
    j['buffers']=[{'byteLength':len(b)}]
    js=json.dumps(j,separators=(',',':')).encode();js+=b' '*((-len(js))%4);b+=b'\0'*((-len(b))%4)
    path.write_bytes(struct.pack('<4sII',b'glTF',2,28+len(js)+len(b))+struct.pack('<I4s',len(js),b'JSON')+js+struct.pack('<I4s',len(b),b'BIN\0')+b)

def capture(name):
    src,b=glb_read(ROOT/'assets/mobs'/f'{name}.glb')
    # Preserve animation/skin accessors exactly, not the previous model or texture.
    old=[];views=[];buf=bytearray();mapped={}
    def acc(i):
        if i in mapped:return mapped[i]
        a=copy.deepcopy(src['accessors'][i]);v=copy.deepcopy(src['bufferViews'][a['bufferView']]);start=v.get('byteOffset',0)
        buf.extend(b'\0'*((-len(buf))%4));v['byteOffset']=len(buf);buf.extend(b[start:start+v['byteLength']])
        a['bufferView']=len(views);views.append(v);mapped[i]=len(old);old.append(a);return mapped[i]
    skins=copy.deepcopy(src['skins'])
    for s in skins:s['inverseBindMatrices']=acc(s['inverseBindMatrices'])
    clips=copy.deepcopy(src['animations'])
    for anim in clips:
        for s in anim['samplers']:
            s['input']=acc(s['input']);s['output']=acc(s['output'])
    data={k:copy.deepcopy(src[k]) for k in ('scene','scenes','nodes')}
    data.update(skins=skins,animations=clips,accessors=old,bufferViews=views,buffer=base64.b64encode(buf).decode())
    (RIGS/(name+'.json')).write_text(json.dumps(data,separators=(',',':'))+'\n')

class Livestock(Model):
    def __init__(self,name):
        super().__init__(name);self.joints=['Root','Body','Head','LegFL','LegFR','LegBL','LegBR']
    def box(self,center,size,color,kind='hide',joint=0):
        offset=len(self.tiles);super().box(center,size,color,'coat',joint)
        self.tiles[offset:]=[art(color,kind,f,1717+sum(map(ord,self.name))+53*(offset+f)) for f in range(6)]

def art(base,kind,face,seed):
    r=random.Random(seed);b=tint(base,9 if face==2 else -12 if face==3 else 0);im=Image.new('RGBA',(16,16),b+(255,));d=ImageDraw.Draw(im)
    for _ in range(23):
        x,y=r.randrange(15),r.randrange(15);w,h=r.choice([1,2,3,4]),r.choice([1,2])
        d.rectangle((x,y,min(15,x+w),min(15,y+h)),fill=tint(b,r.choice([-15,-8,-5,5,10,14])))
    dark=tint(b,-27);pale=tint(b,20)
    if kind in ('hide','pig_hide','cow_hide'):
        for _ in range(4):
            x,y=r.randrange(14),r.randrange(12);d.rectangle((x,y,min(15,x+3),min(15,y+2)),fill=tint(b,r.choice([-17,-10,13,20])))
        if face!=2:d.rectangle((0,14,15,15),fill=dark)
    if kind=='cow_hide':
        # Angular blaze: muted ivory and soot-brown blocks, not generic cow dots.
        cream=(161,159,138)
        if face in (0,1):
            x=3 if face==0 else 10
            d.polygon([(x-3,0),(x+3,0),(x+3,4),(x+6,4),(x+6,9),(x+2,9),(x+2,14),(x-2,14),(x-2,7),(x-3,7)],fill=cream)
            d.rectangle((x,4,x+2,7),fill=(178,175,150))
        elif face==2:d.polygon([(1,0),(7,0),(7,7),(10,7),(10,9),(5,9),(5,15),(1,15)],fill=cream)
    elif kind=='cow_head':
        if face==4:
            d.polygon([(5,0),(11,0),(11,5),(9,8),(10,15),(5,15),(5,8),(3,7)],fill=(169,161,143))
        if face in (0,1):
            d.rectangle((9,5,13,10),fill=(46,40,42));d.rectangle((10,6,12,8),fill=(151,126,90));d.rectangle((11,6,12,9),fill=(35,33,39));d.point((10,6),fill=(221,192,141))
            d.line((8,4,13,4),fill=(83,69,59),width=2)
    elif kind=='pig_head':
        if face in (0,1):
            d.rectangle((9,6,12,8),fill=(59,40,47));d.rectangle((9,5,13,5),fill=(104,70,74));d.point((10,6),fill=(210,167,132))
        if face==4:d.rectangle((1,13,14,15),fill=dark)
    elif kind in ('pig_snout','cow_muzzle'):
        if face==4:
            for x in (4,10):
                d.rectangle((x-1,5,x+1,8),fill=(81,53,53));d.point((x-1,4),fill=pale)
            d.line((2,12,13,12),fill=dark,width=2)
        if face in (0,1):d.line((1,11,15,11),fill=dark,width=2)
    elif kind=='ear':
        if face==4:d.rectangle((2,2,13,12),fill=tint(b,-24));d.rectangle((4,4,11,10),fill=tint(b,16))
    elif kind=='horn':
        for y in (5,11):d.line((0,y,15,y),fill=dark,width=2)
    elif kind=='hoof':
        d.rectangle((0,9,15,15),fill=tint(b,-17));d.line((7,5,7,15),fill=tint(b,-35),width=2)
    return im

def build(name):
    m=Livestock(name)
    if name=='cow':
        hide=(87,73,65);flank=(97,84,71);dark=(60,54,53);bone=(171,159,129);pale=(153,135,122)
        m.box((0,.871,-.156),(.58,.494,.936),hide,'cow_hide',1)
        m.box((0,1.086,-.323),(.51,.116,.56),flank,'cow_hide',1)
        m.box((0,.786,.20),(.50,.35,.224),dark,'hide',1)
        m.box((0,1.054,.438),(.42,.38,.252),hide,'cow_head',2)
        m.box((0,.902,.572),(.352,.145,.104),pale,'cow_muzzle',2)
        for side in (-1,1):
            m.box((side*.252,1.103,.409),(.12,.13,.144),dark,'ear',2)
            m.box((side*.159,1.244,.423),(.076,.112,.088),bone,'horn',2)
            m.box((side*.208,1.269,.423),(.062,.062,.086),bone,'horn',2)
        for j,x,z in [(3,.208,.208),(4,-.208,.208),(5,.208,-.520),(6,-.208,-.52)]:
            m.box((x,.373,z),(.194,.50,.204),hide if j%2 else flank,'cow_hide',j)
            m.box((x,.116,z),(.186,.148,.178),dark,'hide',j);m.box((x,.043,z+.006),(.202,.086,.195),dark,'hoof',j)
        m.box((0,.75,-.595),(.074,.25,.058),dark,'hide',1)
    elif name=='pig':
        skin=(154,109,105);back=(132,91,90);pale=(183,134,122);dark=(97,65,69);mud=(113,85,75)
        # The old saddle rests at y=.875; retain this exact back surface.
        m.box((0,.622,-.013),(.60,.434,.974),skin,'pig_hide',1)
        m.box((0,.838,-.08),(.54,.074,.79),back,'pig_hide',1)
        m.box((0,.612,.407),(.48,.41,.19),skin,'pig_hide',1)
        m.box((0,.747,.63),(.414,.382,.38),skin,'pig_head',2)
        m.box((0,.647,.865),(.319,.192,.145),pale,'pig_snout',2)
        for side in (-1,1):
            m.box((side*.204,.902,.55),(.082,.166,.177),dark,'ear',2)
            m.box((side*.226,.963,.534),(.041,.074,.085),skin,'ear',2)
        for j,x,z in [(3,.1875,.3125),(4,-.1875,.3125),(5,.1875,-.4375),(6,-.1875,-.4375)]:
            m.box((x,.213,z),(.24,.324,.24),skin if j%2 else mud,'pig_hide',j)
            m.box((x,.042,z+.007),(.246,.084,.236),dark,'hoof',j)
        m.box((0,.679,-.531),(.072,.09,.062),dark,'pig_hide',1)
        m.box((.06,.711,-.533),(.12,.066,.058),skin,'pig_hide',1)
    return m

def export(name,parts,output=None):
    meta=json.loads((RIGS/(name+'.json')).read_text());buf=bytearray(base64.b64decode(meta.pop('buffer')));views=meta['bufferViews'];acc=meta['accessors']
    def blob(raw,target=None):
        buf.extend(b'\0'*((-len(buf))%4));v={'buffer':0,'byteOffset':len(buf),'byteLength':len(raw)}
        if target:v['target']=target
        buf.extend(raw);views.append(v);return len(views)-1
    def accessor(vals,fmt,component,typ,target,bounds=False):
        v=blob(b''.join(struct.pack('<'+fmt*len(row),*row)for row in vals),target)
        a=dict(bufferView=v,componentType=component,count=len(vals),type=typ)
        if bounds:a.update(min=list(map(min,zip(*vals))),max=list(map(max,zip(*vals))))
        acc.append(a);return len(acc)-1
    primitives=[];materials=[];images=[];textures=[]
    for idx,(m,mat) in enumerate(parts):
        rows=math.ceil(len(m.tiles)/16);atlas=Image.new('RGBA',(256,rows*16))
        for i,t in enumerate(m.tiles):atlas.paste(t,((i%16)*16,(i//16)*16))
        uv=[(u/256,v/(rows*16))for u,v in m.u]
        attrs={'POSITION':accessor(m.p,'f',5126,'VEC3',34962,True),'NORMAL':accessor(m.n,'f',5126,'VEC3',34962),'TEXCOORD_0':accessor(uv,'f',5126,'VEC2',34962),'JOINTS_0':accessor(m.j,'B',5121,'VEC4',34962),'WEIGHTS_0':accessor([(1.,0.,0.,0.)]*len(m.p),'f',5126,'VEC4',34962)}
        indices=accessor([(i,)for i in m.i],'H',5123,'SCALAR',34963)
        primitives.append(dict(attributes=attrs,indices=indices,material=idx))
        p=io.BytesIO();atlas.save(p,format='PNG');images.append(dict(bufferView=blob(p.getvalue()),mimeType='image/png'));textures.append(dict(source=idx,sampler=0));materials.append(dict(name=mat,pbrMetallicRoughness=dict(baseColorTexture=dict(index=idx),metallicFactor=0,roughnessFactor=1)))
    meta.update(asset={'version':'2.0','generator':'OptiCraft Fever livestock original cuboid mesh with original rig'},meshes=[dict(primitives=primitives)],materials=materials,images=images,textures=textures,samplers=[dict(magFilter=9728,minFilter=9728,wrapS=33071,wrapT=33071)])
    glb_write(output or ROOT/'assets/mobs'/f'{name}.glb',meta,buf)
    print(name,sum(len(m.p)for m,_ in parts),'vertices',len(meta['animations']),'unchanged clips')
if __name__=='__main__':
    for n in ['cow','pig']:
        if '--capture' in sys.argv:capture(n)
        export(n,[(build(n),n+' weathered hide')])
