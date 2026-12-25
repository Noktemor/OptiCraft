#!/usr/bin/env python3
"""OptiCraft equines: hand-directed original pixel atlas, rigid rectangular
cuboids, 7 joints, no bevels. Authored against user-provided equine art."""
from build_fever_fauna import Model,export,tint
from PIL import Image,ImageDraw
import random,math

class Equine(Model):
    def box(self,center,size,color,kind='coat',joint=0):
        offset=len(self.tiles);super().box(center,size,color,'coat',joint)
        self.tiles[offset:]=[surface(self.name,color,kind,face,1349+offset*29+face*13)for face in range(6)]
    def angled(self,center,size,color,kind,joint,degrees):
        start=len(self.p);self.box(center,size,color,kind,joint)
        a=math.radians(degrees);c,s=math.cos(a),math.sin(a)
        for i in range(start,len(self.p)):
            x,y,z=self.p[i];dy=y-center[1];dz=z-center[2]
            self.p[i]=(x,center[1]+dy*c-dz*s,center[2]+dy*s+dz*c)
            x,y,z=self.n[i];self.n[i]=(x,y*c-z*s,y*s+z*c)
    def splay(self,center,size,color,kind,joint,degrees):
        start=len(self.p);self.box(center,size,color,kind,joint)
        a=math.radians(degrees);c,s=math.cos(a),math.sin(a)
        for i in range(start,len(self.p)):
            x,y,z=self.p[i];dx=x-center[0];dy=y-center[1]
            self.p[i]=(center[0]+dx*c-dy*s,center[1]+dx*s+dy*c,z)
            x,y,z=self.n[i];self.n[i]=(x*c-y*s,x*s+y*c,z)

def surface(name,color,kind,face,seed):
    r=random.Random(seed);b=tint(color,12 if face==2 else -12 if face==3 else 0)
    im=Image.new('RGBA',(16,16),b+(255,));d=ImageDraw.Draw(im)
    # Painted pixel masses, not uniform colour or stripe noise.
    for _ in range(22 if kind!="upper_leg" else 14):
        x,y=r.randrange(14),r.randrange(14)
        d.rectangle((x,y,min(15,x+r.choice([0,1,1,1,2])),min(15,y+r.choice([0,1,1,2]))),fill=tint(b,r.choice([-12,-8,-5,4,7,10,13])))
    horse=name=='horse';donkey=name=='pack_donkey'
    if kind in ('coat','body'):
        if face in (0,1,4,5):
            d.polygon([(0,12),(3,11),(6,12),(8,13),(11,11),(15,13),(15,15),(0,15)],fill=tint(b,-17))
            if kind=='body' and donkey and face in (0,1):
                d.rectangle((0,13,15,15),fill=(126,106,94));d.rectangle((4,13,7,13),fill=(136,116,104))
    elif kind=='upper_leg':
        if face in (0,1,4,5):d.line((0,15,15,15),fill=tint(b,-11))
    elif kind=='head':
        if face==2:
            if horse:
                d.polygon([(6,0),(9,0),(9,3),(10,6),(8,10),(9,13),(9,15),(5,15),(5,12),(6,8),(5,4)],fill=(190,176,157))
                d.line((7,1,7,12),fill=(213,197,179),width=1)
            if donkey:d.rectangle((0,11,15,15),fill=(167,145,129))
            elif not horse:d.rectangle((0,11,15,15),fill=(142,99,71))
        if face in (0,1):
            # Eye lies near the poll of the head, not at the snout.
            d.rectangle((3,4,6,5),fill=tint(b,-27))
            d.rectangle((3,6,5,8),fill=(35,29,28))
            d.rectangle((5,6,6,7),fill=(195,178,156))
            if horse:muzzle=(55,41,35)
            elif donkey:muzzle=(167,145,129)
            else:muzzle=(125,91,67)
            d.polygon([(11,1),(15,0),(15,15),(10,15),(11,11),(12,6)],fill=muzzle)
            d.rectangle((12,10,14,11),fill=tint(muzzle,-34))
        if face==4:
            muzzle=(55,41,35) if horse else (167,145,129) if donkey else (125,91,67)
            d.rectangle((0,0,15,15),fill=muzzle)
            for x in (4,10):
                d.rectangle((x,6,x+2,8),fill=(37,30,28));d.point((x,5),fill=tint(muzzle,18))
            d.line((2,12,13,12),fill=tint(muzzle,-27),width=2)
            if horse:d.rectangle((5,0,10,2),fill=(189,170,152))
    elif kind=='leg':
        if face in (0,1,4,5):
            if horse:
                d.rectangle((0,3,15,11),fill=(166,153,141))
                d.rectangle((1,4,4,7),fill=(180,165,151))
                d.rectangle((10,9,14,11),fill=(146,132,123))
            elif donkey:
                d.rectangle((0,7,15,13),fill=(78,65,60))
                d.rectangle((2,5,6,6),fill=(98,81,75))
            else:
                d.rectangle((0,5,15,13),fill=(54,37,31))
                d.rectangle((1,7,6,9),fill=(70,46,36))
            hoof=(53,40,34) if horse else (51,43,39)
            d.rectangle((0,12,15,15),fill=hoof)
            d.line((0,12,15,12),fill=tint(hoof,15))
        elif face==3:d.rectangle((0,0,15,15),fill=(49,40,37))
    elif kind=='ear' and face==4:
        d.rectangle((2,1,13,14),fill=tint(b,-24))
        d.rectangle((4,2,11,12),fill=(135,93,70) if not donkey else (151,124,111))
        d.line((5,3,5,11),fill=tint(b,12))
    elif kind=='mane':
        for x in (2,8,13):
            d.rectangle((x,1,min(15,x+2),8),fill=tint(b,-8));d.rectangle((max(0,x-1),9,min(15,x+1),15),fill=tint(b,-9))
        d.rectangle((4,2,5,7),fill=tint(b,7))
    return im

def build(name):
    m=Equine(name);horse=name=='horse';donkey=name=='pack_donkey'
    if horse:coat=(101,52,28);mane=(34,27,25);shade=(82,44,26);height=1.868;w=.548;bodylen=1.17;bodycenter=(0,.951,-.08);neckcenter=(0,1.294,.397);necksize=(.276,.714,.323);neckangle=34;headcenter=(0,1.467,.745);headsize=(.282,.258,.480);headangle=32;earcenter=(1.735,.561);earh=.212;earw=.079;tailz=-.739;tailh=.752;front=.39;rear=-.505;legwidth=.195;legtop=.972;backtop=.846;legx=.183
    elif donkey:coat=(101,80,72);mane=(43,34,31);shade=(84,68,60);height=1.775;w=.510;bodylen=1.08;bodycenter=(0,.865,-.064);neckcenter=(0,1.159,.393);necksize=(.253,.613,.284);neckangle=31;headcenter=(0,1.270,.701);headsize=(.268,.240,.462);headangle=30;earcenter=(1.578,.527);earh=.375;earw=.075;tailz=-.695;tailh=.705;front=.346;rear=-.469;legwidth=.172;legtop=.817;backtop=.780;legx=.169
    else:coat=(73,46,34);mane=(34,26,24);shade=(62,41,30);height=1.758;w=.514;bodylen=1.13;bodycenter=(0,.893,-.075);neckcenter=(0,1.191,.401);necksize=(.265,.651,.297);neckangle=33;headcenter=(0,1.337,.718);headsize=(.279,.249,.480);headangle=31;earcenter=(1.587,.55);earh=.319;earw=.078;tailz=-.733;tailh=.713;front=.365;rear=-.495;legwidth=.182;legtop=.866;backtop=.807;legx=.173
    bodyh=.532 if horse else .472 if donkey else .495
    m.box(bodycenter,(w,bodyh,bodylen),coat,'body')
    # A single long rectangular neck. The mane is a continuous slab and a few
    # small rectangular ridges along its rear, as on the supplied art.
    neck=m.joint('Head',(0,bodycenter[1]+.115,.255));tail=m.joint('Tail',(0,bodycenter[1]+.205,bodycenter[2]-bodylen/2+.04))
    m.angled(neckcenter,necksize,coat,'coat',neck,neckangle)
    m.angled((0,neckcenter[1]+.053,neckcenter[2]-.185),(.162,necksize[1]*1.05,.151),mane,'mane',neck,neckangle)
    # Fine block steps along the mane; do not voxelize into many tiny cubes.
    theta=math.radians(neckangle)
    for i in range(4):
        along=-necksize[1]*.33+i*necksize[1]*.20
        yy=neckcenter[1]+.06+along*math.cos(theta)
        zz=neckcenter[2]-.255+along*math.sin(theta)
        m.angled((0,yy,zz),(.168,.099,.102),mane,'mane',neck,neckangle)
    # The reference has one uninterrupted long rectangular skull, with the
    # nose and blaze drawn into the face, not two pig-like facial blocks.
    m.angled(headcenter,headsize,coat,'head',neck,headangle)
    for side in (-1,1):
        m.angled((side*.102,earcenter[0],earcenter[1]),(earw,earh,.091),shade,'ear',neck,-14 if horse else -23)
    # Long black tail slants away from the barrel. Two adjacent strands keep
    # a single readable shape from side/back, never a detached block.
    tail_y=bodycenter[1]+.15-tailh*.40
    m.angled((0,tail_y,tailz),(.234 if horse else .198,tailh,.244),mane,'mane',tail,20 if horse else 17)
    # Two large cuboids per leg, with the reference's broader thigh/shoulder
    # and narrower lower leg. Painted stripes and hoof, no extra stacked rings.
    for side,z,tag in [(-1,front,'Front.L'),(1,front,'Front.R'),(-1,rear,'Back.L'),(1,rear,'Back.R')]:
        top=legtop if tag.startswith('Front') else backtop
        x=side*legx;j=m.joint(tag,(x,bodycenter[1]-.16,z))
        knee=.389 if horse else .349
        wide=legwidth+.019
        m.box((x,(top+knee)/2,z+(.019 if tag.startswith('Front') else -.009)),(wide,top-knee,.226 if horse else .215),coat,'upper_leg',j)
        m.box((x,knee*.5,z-.008),(legwidth+.002,knee,.203 if horse else .185),coat,'leg',j)
    def tracks(g):return [(n,0,[0,g if sign else -g,0,-g if sign else g,0])for n,sign in [('Front.L',True),('Front.R',False),('Back.L',False),('Back.R',True)]]
    m.custom_clips=[('Idle',2.4,[('Head',0,[0,2,0,-2,0]),('Tail',1,[0,8,0,-8,0])]),('Walk',.73,tracks(24)+[('Head',0,[0,3,0,-3,0]),('Tail',1,[0,9,0,-9,0])]),('Eat',2.6,[('Head',0,[0,33,42,33,0]),('Tail',1,[0,5,0,-5,0])]),('Sleep',2.8,[('Head',0,[17,18,20,18,17])]),('Happy',1.0,[('Head',0,[0,-12,-6,-12,0]),('Tail',1,[0,24,0,-24,0])])]
    return m
if __name__=='__main__':
    for n in ('horse','pack_donkey','pack_mule'):export(build(n))
