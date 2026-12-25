#!/usr/bin/env python3
"""OptiCraft art direction: sun-bleached colors, cool shadows, uncanny familiar life.

Original low-poly cuboids and hand-directed pixel markings. Native glTF UVs,
nearest filtering and simple articulated rigs; no texture copies or external assets.
"""
from pathlib import Path
from PIL import Image,ImageDraw
import io,json,math,random,struct
ROOT=Path(__file__).resolve().parents[2]
PALE=(176,177,162);VOID=(31,35,48);MIST=(124,155,151)
def tint(rgb,delta):return tuple(max(0,min(255,v+delta))for v in rgb)
def tile(base,kind,face,seed):
    # Deliberately large texture masses, then just a few clustered pixels.
    r=random.Random(seed);im=Image.new('RGBA',(16,16),base+(255,));d=ImageDraw.Draw(im)
    top=face==2;bottom=face==3
    b=tint(base,7 if top else -10 if bottom else 0)
    d.rectangle((0,0,15,15),fill=b)
    for _ in range(21):
        x,y=r.randrange(15),r.randrange(15);w,h=r.choice([1,2,3]),r.choice([1,2])
        delta=r.choice([-8,-5,-3,4,7,10]);d.rectangle((x,y,min(15,x+w-1),min(15,y+h-1)),fill=tint(b,delta))
    if kind in ('cat_coat','dog_coat','rabbit_coat'):
        # Uneven, worn-looking blocks of pigment; light roofs, dark lower edge.
        for _ in range(5):
            x,y=r.randrange(14),r.randrange(13);w,h=r.randrange(2,6),r.randrange(2,5)
            d.rectangle((x,y,min(15,x+w),min(15,y+h)),fill=tint(b,r.choice([-14,13,18])))
        d.line((0,15,15,15),fill=tint(b,-18))
    if kind=='cat_face':
        if face==4:
            d.polygon([(1,8),(3,6),(5,7),(8,9),(11,7),(14,9),(14,14),(9,16),(2,15)],fill=(130,144,137))
            for x in (3,10):
                d.rectangle((x,5,x+3,8),fill=VOID);d.rectangle((x+1,6,x+2,7),fill=(138,197,174));d.point((x+2,6),fill=(223,225,183))
            d.rectangle((7,10,9,11),fill=(154,109,104));d.line((8,12,8,13),fill=VOID)
            d.line((3,12,5,12),fill=(206,188,161));d.line((11,13,13,13),fill=(206,188,161))
        elif face in (0,1):
            d.polygon([(10,8),(15,7),(15,15),(10,13),(7,11)],fill=(121,140,136));d.line((10,5,14,6),fill=(50,65,73),width=2)
    elif kind=='dog_face':
        if face==4:
            d.polygon([(0,9),(3,7),(5,6),(8,9),(11,6),(13,7),(15,9),(15,15),(0,15)],fill=(171,164,137))
            for x in (3,10):
                d.rectangle((x,5,x+3,8),fill=(43,36,37));d.point((x+1,6),fill=(218,182,112));d.rectangle((x,3,x+3,4),fill=(152,116,92))
            d.rectangle((6,11,9,13),fill=VOID)
        elif face in (0,1):
            d.rectangle((9,3,13,4),fill=(148,111,87));d.polygon([(8,8),(12,9),(15,10),(15,15),(9,14)],fill=(146,142,119))
    elif kind=='rabbit_face':
        if face==4:
            d.polygon([(0,7),(4,6),(8,9),(12,6),(15,7),(15,15),(0,15)],fill=(202,190,165))
            for x in (2,10):
                d.rectangle((x,5,x+3,9),fill=(53,42,49));d.point((x+1,6),fill=(214,182,143))
            d.rectangle((7,10,8,11),fill=(153,94,105));d.line((7,13,9,13),fill=(104,82,79))
        elif face in (0,1):
            d.rectangle((10,11,15,15),fill=(201,185,160));d.line((9,6,14,8),fill=(145,137,130),width=2)
    elif kind=='chicken_face':
        if face in (0,1):
            d.rectangle((9,4,13,8),fill=(55,43,54));d.rectangle((10,5,12,7),fill=(170,134,86));d.point((11,6),fill=VOID)
            d.rectangle((12,10,15,12),fill=(149,78,76))
        elif face==4:
            d.line((3,5,12,5),fill=(169,152,146));d.rectangle((6,9,9,12),fill=(149,78,76))
    elif kind=='inner_ear' and face==4:
        d.rectangle((4,2,11,12),fill=(149,101,105));d.rectangle((5,3,10,10),fill=(177,131,120));d.line((7,4,7,11),fill=(105,78,92))
    elif kind=='feather':
        for y in (5,9,13):
            d.line((1,y,5,y+1,11,y+1,15,y-1),fill=tint(b,-24),width=2)
            d.line((2,y-1,6,y,11,y),fill=tint(b,11))
    elif kind=='beak' and face in (0,1,4):
        d.line((1,9,14,9),fill=tint(b,-32),width=2)
        d.point((11,4),fill=tint(b,-45))
    elif kind in ('scale','water_hide','shell','canopy','gill','tentacle'):
        # Wet, weighty surfaces: uneven bands rather than clean plastic.
        lo=tint(b,-22);hi=tint(b,13)
        if kind=='scale':
            for yy in (3,7,11):
                for xx in range((yy//4%2)*2,16,4):
                    d.line((xx,yy,min(xx+2,15),yy+1),fill=lo)
                    d.point((min(xx+1,15),yy),fill=hi)
        elif kind=='shell':
            d.polygon([(2,2),(12,2),(15,7),(13,13),(3,14),(0,8)],outline=lo,width=2)
            d.line((3,3,11,3),fill=hi);d.line((3,4,1,8),fill=hi)
            d.line((5,7,9,9,11,8),fill=tint(b,-11),width=1)
        elif kind=='canopy':
            d.rectangle((0,0,15,2),fill=hi)
            d.line((1,5,5,4,10,5,14,4),fill=tint(b,7))
            for xx in [3,8,12]:
                d.line((xx,7,xx+1,11,xx,14),fill=lo)
            d.rectangle((0,14,15,15),fill=lo)
        elif kind=='gill':
            for yy in (3,7,11):d.line((1,yy,14,yy),fill=lo,width=2);d.line((2,yy-1,13,yy-1),fill=hi)
        elif kind=='tentacle':
            d.rectangle((0,9,15,15),fill=tint(b,-12))
            for yy in (3,8,13):d.rectangle((6,yy,9,min(15,yy+2)),fill=tint(b,24))
        else:
            for _ in range(4):
                xx,yy=r.randrange(13),r.randrange(13)
                d.rectangle((xx,yy,min(15,xx+2),min(15,yy+1)),fill=lo)
            d.line((1,13,14,13),fill=tint(b,-9))
    elif kind in ('bell','bell_face','bell_vein'):
        # Stained translucent-looking membranes. The alpha stays opaque so
        # both current renderers show the same wet, layered volume.
        pale=tint(b,21);deep=tint(b,-25)
        d.rectangle((0,0,15,2),fill=pale)
        d.line((0,5,4,4,9,5,15,4),fill=tint(b,11),width=1)
        for xx in [2,6,10,14]:
            shift=r.choice([-1,0,1])
            d.line((xx,7,xx+shift,10,xx,14),fill=deep,width=1)
            d.point((xx,6),fill=tint(b,28))
        d.rectangle((0,14,15,15),fill=deep)
        if kind=='bell_face' and face==4:
            for xx in (3,10):
                d.rectangle((xx,6,xx+3,9),fill=(49,56,54))
                d.rectangle((xx+1,6,xx+2,8),fill=(169,205,157))
                d.point((xx+1,6),fill=(216,223,174))
        elif kind=='bell_vein':
            d.line((7,2,7,6,5,9,6,13),fill=tint(b,30),width=1)
            d.line((7,6,10,8,11,12),fill=tint(b,14),width=1)
    elif kind=='squid_face':
        # Lateral cephalopod eyes, one per opposing side. No forward face,
        # paired human eyes, eyebrows or mouth markings.
        for yy in (4,12):
            d.line((1,yy,5,yy-1,11,yy,14,yy),fill=tint(b,-14))
        if face in (0,1):
            d.rectangle((4,4,11,11),fill=(42,49,66))
            d.rectangle((5,5,10,10),fill=(165,174,151))
            d.rectangle((5,7,10,8),fill=(32,39,53))
            d.rectangle((7,6,8,9),fill=(32,39,53))
            d.point((6,5),fill=(218,219,190))
    elif kind in ('fish_face','dolphin_face','turtle_face','axolotl_face'):
        if face in (0,1):
            d.polygon([(0,11),(7,9),(15,10),(15,15),(0,15)],fill=tint(b,25))
            xx=10
            if kind!='axolotl_face':
                d.rectangle((xx,4,xx+3,8),fill=(36,40,52))
                d.rectangle((xx+1,5,xx+2,7),fill=(189,199,165));d.point((xx+2,5),fill=(237,228,191))
            d.line((10,11,15,11),fill=tint(b,-25))
        elif face==4:
            if kind=='axolotl_face':
                for xx in (2,10):
                    d.rectangle((xx,5,xx+3,8),fill=(52,40,58));d.point((xx+1,6),fill=(210,185,157))
                d.line((5,12,10,12),fill=(109,71,85))
            else:d.line((3,10,12,10),fill=tint(b,-23))
    elif kind=='fish_mouth':
        if face==4:d.line((3,9,12,9),fill=tint(b,-48),width=2)
        if face in (0,1):d.line((9,10,15,10),fill=tint(b,-36))
    elif kind=='muzzle' and face==4:
        d.rectangle((5,4,10,7),fill=VOID);d.line((7,8,7,12),fill=(87,71,72));d.line((3,12,11,12),fill=(87,71,72))
    return im
class Model:
 def __init__(self,name):
    self.name=name;self.p=[];self.n=[];self.u=[];self.j=[];self.i=[];self.tiles=[];self.joints=['Root'];self.pivots=[(0,0,0)]
 def joint(self,name,p):
    self.joints.append(name);self.pivots.append(p);return len(self.joints)-1
 def box(self,center,size,color,kind='coat',joint=0):
    x,y,z=center;w,h,dep=size;lo=(x-w/2,y-h/2,z-dep/2);hi=(x+w/2,y+h/2,z+dep/2)
    for f,normal in enumerate(((1,0,0),(-1,0,0),(0,1,0),(0,-1,0),(0,0,1),(0,0,-1))):
        a=f//2;u=2 if a==0 else 0;v=2 if a==1 else 1
        tile_n=len(self.tiles);self.tiles.append(tile(color,kind,f,1009+tile_n*131+sum(map(ord,self.name))))
        col,row=tile_n%16,tile_n//16;start=len(self.p)
        for k in range(4):
            pos=list(lo);pos[a]=lo[a] if f%2 else hi[a];pos[u]=hi[u] if k&1 else lo[u];pos[v]=hi[v] if k&2 else lo[v]
            self.p.append(pos);self.n.append(normal);self.j.append((joint,0,0,0))
            self.u.append((col*16+(15 if k&1 else 1),row*16+(1 if k&2 else 15)))
        self.i.extend(start+k for k in ((0,1,3,0,3,2) if f in (1,3,4) else (0,3,1,0,2,3)))
def build(species):
 m=Model(species)
 if species=='cat':
    coat=(62,72,79);dark=(38,43,57);mist=(148,157,145);ear=(85,71,88)
    head=m.joint('Head',(0,.46,.18));tail=m.joint('Tail',(0,.34,-.30))
    m.box((0,.35,-.035),(.27,.27,.52),coat,'cat_coat')
    m.box((0,.422,-.03),(.21,.07,.32),dark,'cat_coat')
    m.box((0,.32,.171),(.23,.20,.098),mist,'cat_coat')
    m.box((0,.515,.235),(.306,.25,.25),coat,'cat_face',head)
    m.box((0,.476,.36),(.193,.09,.064),mist,'muzzle',head)
    for side in (-1,1):
        m.box((side*.105,.677 if side==1 else .665,.188),(.09,.12 if side==1 else .096,.093),dark,'inner_ear',head)
    for x,z,tag in [(-.095,.145,'Front.L'),(.095,.145,'Front.R'),(-.095,-.214,'Back.L'),(.095,-.214,'Back.R')]:
        j=m.joint(tag,(x,.254,z));m.box((x,.148,z),(.083,.212,.094),coat,'cat_coat',j);m.box((x,.035,z+.016),(.10,.07,.125),mist if tag=='Front.L' else dark,'cat_coat',j)
    m.box((0,.343,-.392),(.084,.093,.194),dark,'cat_coat',tail);m.box((0,.415,-.49),(.082,.16,.087),coat,'cat_coat',tail)
 elif species=='dog':
    coat=(111,103,85);dark=(67,73,76);pale=(171,164,137);rust=(135,99,80)
    head=m.joint('Head',(0,.52,.22));tail=m.joint('Tail',(0,.43,-.39))
    m.box((0,.45,-.08),(.42,.34,.64),coat,'dog_coat');m.box((0,.49,.19),(.46,.37,.24),dark,'dog_coat')
    m.box((0,.38,.305),(.23,.22,.075),pale,'dog_coat')
    m.box((0,.612,.365),(.375,.29,.308),coat,'dog_face',head)
    m.box((0,.52,.552),(.267,.155,.20),pale,'muzzle',head)
    for side in (-1,1):
        m.box((side*.201,.633,.325),(.10,.235,.15),dark if side==1 else rust,'dog_coat',head)
        m.box((side*.177,.75,.32),(.13,.08,.14),dark,'dog_coat',head)
    for x,z,tag in [(-.153,.20,'Front.L'),(.153,.20,'Front.R'),(-.153,-.29,'Back.L'),(.153,-.29,'Back.R')]:
        j=m.joint(tag,(x,.32,z));m.box((x,.18,z),(.137,.28,.14),coat,'dog_coat',j);m.box((x,.047,z+.025),(.157,.094,.183),pale if tag!='Back.R' else dark,'dog_coat',j)
    m.box((0,.481,-.465),(.115,.123,.18),dark,'dog_coat',tail);m.box((0,.552,-.55),(.104,.145,.08),coat,'dog_coat',tail)
 elif species=='rabbit':
    coat=(175,169,150);pale=(202,190,165);dark=(101,103,104);rose=(154,114,115)
    head=m.joint('Head',(0,.33,.12));tail=m.joint('Tail',(0,.22,-.26))
    m.box((0,.21,-.058),(.36,.30,.39),coat,'rabbit_coat');m.box((0,.29,.092),(.26,.25,.22),pale,'rabbit_coat')
    m.box((0,.435,.168),(.271,.236,.234),coat,'rabbit_face',head)
    m.box((0,.374,.294),(.15,.065,.045),pale,'muzzle',head)
    for side in (-1,1):
        h=.19 if side==-1 else .142
        m.box((side*.085,.585 if side==-1 else .562,.123),(.080,h,.09),rose,'inner_ear',head)
        m.box((side*.085,.676 if side==-1 else .629,.123),(.072,.025,.083),dark,'rabbit_coat',head)
    for x,z,tag,large in [(-.12,.15,'Front.L',False),(.12,.15,'Front.R',False),(-.117,-.14,'Back.L',True),(.117,-.14,'Back.R',True)]:
        j=m.joint(tag,(x,.16,z));m.box((x,.092,z),(.113,.163,.16 if large else .09),dark if large else coat,'rabbit_coat',j);m.box((x,.032,z+.05),(.116,.064,.172 if large else .12),pale,'rabbit_coat',j)
    m.box((0,.214,-.317),(.143,.141,.133),pale,'rabbit_coat',tail)
 else:
    ivory=(208,200,178);ash=(157,167,160);dark=(83,93,106);wine=(138,72,77);ochre=(185,139,70)
    head=m.joint('Head',(0,.52,.15));tail=m.joint('Tail',(0,.40,-.20))
    m.box((0,.35,-.035),(.40,.38,.47),ivory,'feather');m.box((0,.293,.18),(.30,.32,.106),ash,'feather')
    m.box((0,.615,.18),(.252,.25,.25),ivory,'chicken_face',head)
    m.box((0,.592,.346),(.154,.10,.122),ochre,'beak',head)
    m.box((0,.751,.18),(.111,.077,.176),wine,'coat',head);m.box((0,.775,.204),(.084,.037,.090),wine,'coat',head)
    for side in (-1,1):
        wing=m.joint('Wing.L' if side<0 else 'Wing.R',(side*.17,.41,-.02))
        m.box((side*.212,.375,-.036),(.081,.245,.315),ash,'feather',wing)
        m.box((side*.226,.335,-.10),(.064,.176,.207),dark,'feather',wing)
        leg=m.joint('Front.L' if side<0 else 'Front.R',(side*.093,.22,.03))
        m.box((side*.093,.127,.03),(.074,.186,.083),ochre,'coat',leg);m.box((side*.093,.032,.083),(.143,.064,.18),ochre,'beak',leg)
    m.box((0,.487,-.267),(.238,.175,.208),dark,'feather',tail)
    m.box((0,.56,-.318),(.168,.11,.13),ash,'feather',tail)
 return m
def export(m):
 atlas=Image.new('RGBA',(256,math.ceil(len(m.tiles)/16)*16),(0,0,0,255))
 for i,t in enumerate(m.tiles):atlas.paste(t,(i%16*16,i//16*16))
 uv=[(x/atlas.width,y/atlas.height) for x,y in m.u]
 buf=bytearray();views=[];acc=[]
 def blob(data,target=None):
    buf.extend(b'\0'*((-len(buf))%4));v={'buffer':0,'byteOffset':len(buf),'byteLength':len(data)};buf.extend(data)
    if target:v['target']=target
    views.append(v);return len(views)-1
 def accessor(vals,fmt,component,typ,target=None,bounds=False):
    packed=b''.join(struct.pack('<'+fmt*len(row),*row)for row in vals)
    a={'bufferView':blob(packed,target),'componentType':component,'count':len(vals),'type':typ}
    if bounds:a.update(min=list(map(min,zip(*vals))),max=list(map(max,zip(*vals))))
    acc.append(a);return len(acc)-1
 P=accessor(m.p,'f',5126,'VEC3',34962,True);N=accessor(m.n,'f',5126,'VEC3',34962);UV=accessor(uv,'f',5126,'VEC2',34962)
 J=accessor(m.j,'B',5121,'VEC4',34962);WT=accessor([(1.,0.,0.,0.)]*len(m.p),'f',5126,'VEC4',34962)
 IX=accessor([(i,)for i in m.i],'H',5123,'SCALAR',34963)
 IB=accessor([(1,0,0,0,0,1,0,0,0,0,1,0,-x,-y,-z,1)for x,y,z in m.pivots],'f',5126,'MAT4')
 nodes=[{'name':m.name,'mesh':0,'skin':0}]+[{'name':n,'translation':list(p)}for n,p in zip(m.joints,m.pivots)]
 nodes[1]['children']=list(range(2,len(nodes)))
 clips=[]
 def quat(axis,degrees):
    q=math.radians(degrees)/2;v=[0.,0.,0.,math.cos(q)];v[axis]=math.sin(q);return v
 def clip(name,duration,tracks):
    ts=accessor([(0.,),(duration*.25,),(duration*.5,),(duration*.75,),(duration,)],'f',5126,'SCALAR')
    sam=[];ch=[]
    for joint,axis,angles in tracks:
        if joint not in m.joints:continue
        val=accessor([quat(axis,x)for x in angles],'f',5126,'VEC4');sam.append({'input':ts,'output':val,'interpolation':'LINEAR'})
        ch.append({'sampler':len(sam)-1,'target':{'node':1+m.joints.index(joint),'path':'rotation'}})
    clips.append({'name':name,'samplers':sam,'channels':ch})
 if hasattr(m,'custom_clips'):
    for name,duration,tracks in m.custom_clips:clip(name,duration,tracks)
 else:
  clip('Idle',2.6,[('Head',0,[0,2,0,-2,0]),('Tail',1,[0,5,0,-5,0])])
  for label,dur,gain in [('Walk',.8,19),('Run',.47,29)]:
     clip(label,dur,[('Front.L',0,[0,gain,0,-gain,0]),('Front.R',0,[0,-gain,0,gain,0]),('Back.L',0,[0,-gain,0,gain,0]),('Back.R',0,[0,gain,0,-gain,0]),('Head',0,[0,3,0,3,0]),('Tail',1,[0,6,0,-6,0]),('Wing.L',2,[0,3,0,-3,0]),('Wing.R',2,[0,-3,0,3,0])])
  clip('Attack',.45,[('Head',0,[0,-11,-18,0,0])])
  clip('Sit',1.6,[('Tail',1,[0,7,0,-7,0]),('Head',0,[0,3,0,-3,0])])
 png=io.BytesIO();atlas.save(png,format='PNG');I=blob(png.getvalue())
 doc={'asset':{'version':'2.0','generator':'OptiCraft Fever Fauna original pixel rig'},'scene':0,'scenes':[{'nodes':[0,1]}],
 'nodes':nodes,'meshes':[{'primitives':[{'attributes':{'POSITION':P,'NORMAL':N,'TEXCOORD_0':UV,'JOINTS_0':J,'WEIGHTS_0':WT},'indices':IX,'material':0}]}],
 'skins':[{'joints':list(range(1,len(nodes))),'skeleton':1,'inverseBindMatrices':IB}],'animations':clips,
 'materials':[{'name':m.name+' weathered pixel atlas','pbrMetallicRoughness':{'baseColorTexture':{'index':0},'metallicFactor':0,'roughnessFactor':1}}],
 'images':[{'bufferView':I,'mimeType':'image/png'}],'textures':[{'source':0,'sampler':0}],'samplers':[{'magFilter':9728,'minFilter':9728,'wrapS':33071,'wrapT':33071}],
 'buffers':[{'byteLength':len(buf)}],'bufferViews':views,'accessors':acc}
 js=json.dumps(doc,separators=(',',':')).encode();js+=b' '*((-len(js))%4);buf+=b'\0'*((-len(buf))%4)
 file=ROOT/'assets/mobs'/f'{m.name}.glb';file.write_bytes(struct.pack('<4sII',b'glTF',2,28+len(js)+len(buf))+struct.pack('<I4s',len(js),b'JSON')+js+struct.pack('<I4s',len(buf),b'BIN\0')+buf)
 print(m.name,len(m.p),'vertices',len(m.tiles),'hand-directed tiles',len(m.joints),'joints',[(round(min(v[i]for v in m.p),3),round(max(v[i]for v in m.p),3))for i in range(3)])
if __name__=='__main__':
 for species in ['cat','dog','rabbit','chicken']:export(build(species))
