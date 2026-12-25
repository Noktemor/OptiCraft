#!/usr/bin/env python3
"""Nine original voxel townsfolk in worn profession-specific clothing.
Standing and seated forms are generated from the same cuboids and atlas."""
from build_fever_fauna import ROOT,Model,tint
from build_fever_livestock import glb_write
from PIL import Image,ImageDraw
from copy import deepcopy
import io,math,random,struct
PROF={
 'unemployed':((112,97,76),(82,75,64),(140,130,111),'plain'),
 'farmer':((109,112,70),(103,74,48),(150,120,71),'straw'),
 'archer':((75,104,82),(81,62,51),(130,116,80),'hood'),
 'librarian':((104,76,111),(79,57,78),(155,132,102),'book'),
 'hunter':((111,78,60),(78,59,49),(149,101,68),'hood'),
 'cook':((143,141,131),(164,155,138),(172,159,140),'cap'),
 'smith':((80,91,99),(76,59,51),(142,124,89),'apron'),
 'surveyor':((99,105,95),(77,68,55),(171,133,77),'hat'),
 'cleric':((69,83,117),(57,68,95),(171,140,92),'cleric')
}
class Resident(Model):
    def box(self,center,size,color,kind='cloth',joint=0):
        first=len(self.tiles);super().box(center,size,color,'coat',joint)
        self.tiles[first:]=[surface(self.name.removeprefix('villager_'),color,kind,face,6703+first*43+face*19+sum(map(ord,self.name)))for face in range(6)]
def surface(prof,color,kind,face,seed):
    r=random.Random(seed);b=tint(color,8 if face==2 else -11 if face==3 else 0)
    im=Image.new('RGBA',(16,16),b+(255,));d=ImageDraw.Draw(im)
    for _ in range(20):
        x,y=r.randrange(15),r.randrange(15);d.rectangle((x,y,min(15,x+r.choice([0,1,2])),min(15,y+r.choice([0,1,2]))),fill=tint(b,r.choice([-13,-7,-4,5,9,13])))
    if kind=='skin':
        hair=(117,105,94) if prof in ('librarian','cleric') else (62,48,40) if prof in ('smith','hunter') else (84,64,49)
        if face==2:d.rectangle((0,0,15,15),fill=hair)
        if face==5:d.rectangle((0,0,15,8),fill=hair)
        if face in (0,1):d.rectangle((0,0,15,3),fill=hair);d.rectangle((0,4,4,9),fill=hair)
        if face==4:
            d.polygon([(0,0),(15,0),(15,3),(11,3),(11,2),(6,2),(6,3),(2,3),(2,4),(0,4)],fill=hair)
            for x in (3,10):
                d.rectangle((x,5,x+2,6),fill=(89,70,59))
                d.rectangle((x,7,x+2,8),fill=(50,43,41));d.point((x,7),fill=(160,161,137))
            d.rectangle((6,11,9,12),fill=(142,99,79))
            d.line((5,14,10,14),fill=(102,71,61),width=1)
            d.point((2,11),fill=(176,130,106));d.point((13,12),fill=(145,104,85))
            if prof in ('smith','hunter','farmer'):
                beard=(91,62,50) if prof!='farmer' else (112,88,65)
                d.polygon([(0,12),(3,11),(4,13),(6,14),(10,13),(13,11),(15,12),(15,15),(0,15)],fill=beard)
                d.line((6,13,10,13),fill=(68,50,44))
            if prof=='librarian':
                for x in (2,9):d.rectangle((x,6,x+4,10),outline=(85,72,58),width=1)
                d.line((7,7,9,7),fill=(85,72,58),width=1)
            if prof=='surveyor':
                d.rectangle((9,6,13,10),outline=(113,96,69),width=1)
            if prof=='cook':d.line((4,11,6,12,9,12,11,11),fill=(91,69,53),width=2)
            if prof=='archer':d.line((13,10,12,12),fill=(141,99,84))
    elif kind in ('cloth','apron','hood','cap','straw','cloak','boot'):
        if face in (0,1,4,5):
            d.line((0,15,15,15),fill=tint(b,-21),width=2)
            d.line((1,2,1,12),fill=tint(b,-15),width=1)
            for x,y in [(4,10),(9,12),(13,8)]:
                d.rectangle((x,y,min(15,x+2),min(15,y+2)),fill=tint(b,-14))
        if kind=='straw':
            for y in range(2,16,4):d.line((1,y,14,y),fill=tint(b,-13))
        elif kind=='apron' and face==4:
            d.line((2,2,2,14,13,14,13,2),fill=tint(b,-20),width=1)
            d.rectangle((9,8,12,11),outline=tint(b,14),width=1)
            d.line((3,14,12,14),fill=tint(b,13))
            if prof in ('hunter','archer','surveyor'):
                d.line((2,1,13,14),fill=(65,52,45),width=3);d.line((3,2,13,12),fill=(126,100,76))
            if prof=='smith':
                for x,y in [(2,2),(12,2),(2,12),(12,12)]:d.rectangle((x,y,x+1,y+1),fill=(139,125,99))
                d.rectangle((5,5,7,8),fill=(96,79,62))
            if prof=='cleric':
                d.rectangle((6,0,9,15),fill=(151,124,83));d.rectangle((7,4,8,10),fill=(186,154,103))
            if prof=='cook':
                d.rectangle((4,8,7,11),fill=(155,136,113));d.point((8,12),fill=(133,108,87))
        elif kind=='cloak' and face==5:d.line((7,2,7,14),fill=tint(b,-23),width=2)
        elif kind=='boot':
            d.rectangle((0,12,15,15),fill=tint(b,-23))
            d.line((1,10,14,10),fill=tint(b,12))
    elif kind=='fur':
        for xx in (1,5,9,13):
            d.line((xx,1,xx-1,6,xx,12,xx-1,15),fill=tint(b,-17),width=2)
            d.point((xx+1,8),fill=tint(b,17))
    elif kind=='book_cover' and face==4:
        d.rectangle((1,1,14,14),outline=(143,108,68),width=1)
        d.line((7,3,7,12),fill=(161,123,73),width=2)
    elif kind=='pages':
        for yy in (2,5,8,11,14):d.line((0,yy,15,yy),fill=tint(b,-19))
    elif kind=='leather':
        d.rectangle((1,1,14,14),outline=tint(b,-26),width=1)
        for x,y in [(2,2),(13,2),(2,12),(13,12)]:d.point((x,y),fill=(176,145,94))
    elif kind=='belt':
        if face==4:
            d.rectangle((0,3,15,12),fill=tint(b,-24))
            d.rectangle((6,4,10,11),outline=(172,137,83),width=2)
    elif kind=='badge' and face==4:
        d.rectangle((1,1,14,14),outline=tint(b,-25),width=2);d.rectangle((5,5,10,10),fill=tint(b,22))
    return im

def model(prof):
    cloth,apron,trim,style=PROF[prof];m=Resident('villager_'+prof);skin={'farmer':(151,111,85),'hunter':(154,111,93),'smith':(160,116,90),'librarian':(172,134,111),'cook':(175,132,109),'archer':(164,123,99),'surveyor':(157,119,96),'cleric':(164,126,109)}.get(prof,(166,124,99));dark=(75,61,51);boot=(66,53,48)
    m.box((0,1.105,0),(.584,.728,.362),cloth,'cloth')
    m.box((0,.939,.185),(.577,.575,.083),apron,'apron')
    m.box((0,1.381,.181),(.166,.128,.074),trim,'cloth')
    m.box((0,.774,.196),(.586,.105,.103),dark,'belt')
    headw={'smith':.604,'farmer':.586,'librarian':.537,'cleric':.541,'hunter':.558,'cook':.567}.get(prof,.573)
    headh=.490 if prof in ('librarian','cook','cleric') else .606
    heady=1.700 if headh==.49 else 1.745
    m.box((0,heady,0),(headw,headh,.556),skin,'skin')
    m.box((0,heady-.083,.307),(.137,.153,.129),tint(skin,-13),'cloth')
    # Elbows and hands are separate rectangular volumes, preserving the
    # familiar silhouette and original overall resident dimensions.
    for side in (-1,1):
        m.box((side*.405,1.132,0),(.225,.609,.285),cloth,'cloth')
        m.box((side*.405,.752,.012),(.202,.175,.264),skin,'skin_hand')
        m.box((side*.148,.398,0),(.251,.648,.282),apron,'cloth',1)
        m.box((side*.148,.062,.025),(.258,.124,.32),boot,'boot',1)
    if prof=='unemployed':
        # Ragged hood down over one shoulder and patched traveling satchel.
        m.box((0,1.403,-.045),(.643,.115,.405),(128,104,78),'cloth')
        m.box((-.298,1.30,-.026),(.246,.18,.323),(99,87,73),'cloth')
        m.box((.313,.833,.229),(.179,.224,.128),(107,81,59),'leather')
    elif style=='straw':
        m.box((0,1.956,.00),(.760,.075,.697),trim,'straw')
        m.box((0,2.041,0),(.532,.159,.510),trim,'straw')
        m.box((0,2.00,0),(.542,.045,.52),(100,72,44),'leather')
        m.box((.298,.864,.196),(.153,.194,.118),(123,99,56),'leather')
    elif prof=='archer':
        m.box((0,1.982,-.014),(.62,.108,.59),cloth,'hood')
        m.box((0,2.061,-.075),(.451,.081,.43),cloth,'hood')
        m.box((0,2.111,-.122),(.267,.047,.26),cloth,'hood')
        for side in (-1,1):m.box((side*.29,1.75,-.036),(.071,.424,.381),cloth,'hood')
        m.box((0,1.685,-.184),(.558,.439,.115),cloth,'cloak')
        m.box((-.39,1.366,-.016),(.283,.183,.314),(79,63,49),'leather')
        m.box((.315,1.09,-.253),(.172,.541,.162),(106,77,52),'leather')
        for x in (.28,.35):m.box((x,1.403,-.255),(.032,.205,.032),(143,119,80),'cloth')
    elif prof=='hunter':
        m.box((0,1.995,-.014),(.629,.111,.60),(98,82,65),'fur')
        for side in (-1,1):m.box((side*.292,1.795,-.039),(.092,.335,.363),(113,94,73),'fur')
        m.box((0,1.646,-.185),(.559,.405,.113),dark,'cloak')
        # Fur-lined shoulders and wood/leather equipment instead of identical sleeves.
        m.box((0,1.395,-.017),(.894,.147,.367),(134,112,87),'fur')
        m.box((.34,.853,.216),(.203,.233,.137),(105,76,49),'leather')
    elif style=='cap':
        m.box((0,1.979,0),(.579,.085,.567),trim,'cap')
        m.box((0,2.065,0),(.493,.122,.473),(181,172,151),'cap')
        m.box((0,2.115,0),(.544,.041,.522),(183,174,153),'cap')
        m.box((0,1.962,0),(.588,.035,.574),(128,114,98),'cloth')
        m.box((.278,.895,.259),(.048,.307,.045),(131,100,65),'cloth')
        m.box((.278,.748,.260),(.10,.096,.048),(151,123,83),'cloth')
    elif style=='book':
        m.box((0,1.973,0),(.646,.083,.620),dark,'cap')
        m.box((0,2.045,0),(.486,.128,.456),cloth,'cap')
        m.box((0,2.113,0),(.535,.038,.493),trim,'cap')
        m.box((-.195,1.114,.235),(.12,.152,.052),trim,'badge')
        m.box((-.307,.789,.235),(.181,.249,.094),(85,53,47),'book_cover')
        m.box((-.307,.789,.281),(.143,.212,.018),(185,167,132),'pages')
        m.box((0,.714,-.04),(.572,.339,.362),apron,'cloak')
    elif style=='hat':
        m.box((0,1.975,0),(.693,.083,.650),trim,'cap')
        m.box((0,2.033,0),(.513,.085,.48),apron,'cap')
        m.box((-.197,1.17,.233),(.103,.114,.046),trim,'badge')
        m.box((.29,.847,.213),(.190,.26,.140),(112,82,54),'leather')
        m.box((.288,1.004,.249),(.189,.068,.071),(174,149,100),'pages')
    elif style=='cleric':
        m.box((0,1.955,-.012),(.589,.086,.558),cloth,'hood')
        m.box((0,2.021,-.033),(.464,.104,.435),cloth,'hood')
        m.box((0,2.098,-.055),(.275,.075,.283),cloth,'hood')
        m.box((0,1.98,.293),(.075,.075,.032),trim,'badge')
        for side in (-1,1):m.box((side*.292,1.763,-.043),(.068,.399,.407),cloth,'hood')
        m.box((0,1.21,.235),(.135,.173,.048),trim,'badge')
        m.box((0,.668,-.029),(.597,.382,.371),apron,'cloak')
        m.box((0,1.33,-.18),(.591,.4,.11),cloth,'cloak')
    elif style=='apron':
        m.box((0,1.977,-.016),(.6,.095,.574),(75,68,61),'hood')
        m.box((0,1.89,.292),(.376,.058,.053),(119,100,77),'leather')
        for side in (-1,1):
            m.box((side*.101,1.888,.322),(.102,.084,.040),(73,78,77),'badge')
            m.box((side*.407,.768,.014),(.224,.218,.289),(80,61,49),'leather')
        m.box((-.147,1.19,.228),(.10,.124,.040),trim,'badge')
        m.box((.405,1.345,-.012),(.264,.203,.324),(113,100,70),'leather')
    # Occupied old meshes face -Z. Keep world renderer/boat orientation.
    m.p=[(-x,y,-z)for x,y,z in m.p];m.n=[(-x,y,-z)for x,y,z in m.n]
    return m

def seated(m):
    s=deepcopy(m);a=math.radians(78);c,k=math.cos(a),math.sin(a)
    for i,(x,y,z) in enumerate(s.p):
        if s.j[i][0]==1:y,z=.72+c*(y-.72)-k*z,k*(y-.72)+c*z
        s.p[i]=(x,y-.49,z)
        if s.j[i][0]==1:
            x,y,z=s.n[i];s.n[i]=(x,c*y-k*z,k*y+c*z)
    return s

def write(m,path):
    rows=math.ceil(len(m.tiles)/16);atlas=Image.new('RGBA',(256,rows*16))
    for i,t in enumerate(m.tiles):atlas.paste(t,((i%16)*16,(i//16)*16))
    buf=bytearray();views=[];acc=[]
    def blob(raw,target=None):
        buf.extend(b'\0'*((-len(buf))%4));v={'buffer':0,'byteOffset':len(buf),'byteLength':len(raw)}
        if target:v['target']=target
        buf.extend(raw);views.append(v);return len(views)-1
    def a(vals,fmt,component,typ,target,bounds=False):
        i=blob(b''.join(struct.pack('<'+fmt*len(row),*row)for row in vals),target)
        v=dict(bufferView=i,componentType=component,count=len(vals),type=typ)
        if bounds:v.update(min=list(map(min,zip(*vals))),max=list(map(max,zip(*vals))))
        acc.append(v);return len(acc)-1
    p=a(m.p,'f',5126,'VEC3',34962,True);n=a(m.n,'f',5126,'VEC3',34962);uv=a([(u/256,v/(rows*16))for u,v in m.u],'f',5126,'VEC2',34962);ix=a([(i,)for i in m.i],'H',5123,'SCALAR',34963)
    png=io.BytesIO();atlas.save(png,format='PNG');img=blob(png.getvalue())
    doc={'asset':{'version':'2.0','generator':'OptiCraft original village voxel clothing'},'scene':0,'scenes':[{'nodes':[0]}],'nodes':[{'mesh':0,'name':path.stem}],'meshes':[{'primitives':[{'attributes':{'POSITION':p,'NORMAL':n,'TEXCOORD_0':uv},'indices':ix,'material':0}]}],'materials':[{'name':'Weathered town clothing and skin','pbrMetallicRoughness':{'baseColorTexture':{'index':0},'metallicFactor':0,'roughnessFactor':1}}],'images':[{'bufferView':img,'mimeType':'image/png'}],'textures':[{'source':0,'sampler':0}],'samplers':[{'magFilter':9728,'minFilter':9728,'wrapS':33071,'wrapT':33071}],'bufferViews':views,'accessors':acc}
    glb_write(path,doc,buf)
if __name__=='__main__':
    for p in PROF:
        m=model(p);path=ROOT/'assets/mobs'/f'{m.name}.glb';write(m,path);write(seated(m),path.with_stem(path.stem+'_seated'));print(p,len(m.p),'standing and seated vertices')
