#!/usr/bin/env python3
"""Original storm mounts and ember raider. Box geometry, storm patina,
weathered slate and ember marks; preserve the project's original rig data."""
from build_fever_fauna import Model,tint
from build_fever_livestock import capture,export
from PIL import Image,ImageDraw
import math,random,sys
class Storm(Model):
    def box(self,center,size,color,kind='coat',joint=0):
        first=len(self.tiles);super().box(center,size,color,'coat',joint)
        self.tiles[first:]=[surface(color,kind,f,8571+first*29+f*13+sum(map(ord,self.name)))for f in range(6)]
    def angle(self,center,size,color,kind,joint,degrees):
        first=len(self.p);self.box(center,size,color,kind,joint);a=math.radians(degrees);c,s=math.cos(a),math.sin(a)
        for i in range(first,len(self.p)):
            x,y,z=self.p[i];dy=y-center[1];dz=z-center[2];self.p[i]=(x,center[1]+c*dy-s*dz,center[2]+s*dy+c*dz)
            x,y,z=self.n[i];self.n[i]=(x,c*y-s*z,s*y+c*z)
def surface(color,kind,face,seed):
    r=random.Random(seed);b=tint(color,10 if face==2 else -12 if face==3 else 0);im=Image.new('RGBA',(16,16),b+(255,));d=ImageDraw.Draw(im)
    for _ in range(20):
        x,y=r.randrange(15),r.randrange(15);d.rectangle((x,y,min(15,x+r.choice([0,1,2])),min(15,y+r.choice([0,1,2]))),fill=tint(b,r.choice([-15,-9,-5,5,9,14])))
    if kind in ('storm_coat','storm_leg'):
        if face in (0,1,4,5):
            d.polygon([(0,11),(4,10),(9,11),(12,10),(15,12),(15,15),(0,15)],fill=tint(b,-20))
            if kind=='storm_coat' and face in (0,1):
                d.line((2,7,5,7,7,9),fill=(120,82,65),width=1)
                d.line((10,9,12,9,13,11),fill=(128,86,64),width=1)
                d.point((6,8),fill=(169,121,88))
            elif kind=='storm_leg':
                d.rectangle((0,12,15,15),fill=(43,41,52));d.line((0,12,15,12),fill=(88,85,85))
    elif kind=='storm_head':
        if face==2:
            d.line((7,1,8,5,7,10,8,14),fill=(100,142,145),width=2)
        if face in (0,1):
            d.rectangle((3,4,7,5),fill=tint(b,-26));d.rectangle((4,6,7,8),fill=(30,34,46));d.rectangle((5,7,6,7),fill=(192,177,225));d.rectangle((12,10,15,15),fill=(47,54,68))
        if face==4:
            d.rectangle((0,0,15,15),fill=(52,61,70))
            for x in (4,10):d.rectangle((x,6,x+2,8),fill=(28,28,36))
    elif kind=='mane':
        d.line((1,0,1,15),fill=tint(b,-12),width=2);d.line((8,0,8,15),fill=tint(b,12));d.line((12,1,12,15),fill=tint(b,-14),width=2)
    elif kind in ('armor','ember_armor'):
        d.line((0,0,15,0),fill=tint(b,16));d.line((0,14,15,14),fill=tint(b,-23),width=2)
        for x,y in [(1,2),(13,2),(2,12),(12,12)]:d.point((x,y),fill=(156,122,83))
        if face==4:
            d.rectangle((1,2,14,13),outline=tint(b,-24),width=1)
            if kind=='ember_armor':d.line((3,2,6,5,6,9,11,10,12,13),fill=(145,66,38),width=1)
    elif kind in ('mask','ember_mask') and face==4:
        d.rectangle((1,4,14,10),fill=(33,29,40))
        for x in (3,10):
            d.rectangle((x,7,x+3,8),fill=(158,143,198) if kind=='mask' else (181,108,52))
            d.point((x+1,7),fill=(211,197,236) if kind=='mask' else (224,161,78))
        d.line((5,12,11,12),fill=tint(b,-23))
    elif kind=='cloth':
        if face in (0,1,4,5):d.line((0,14,15,14),fill=tint(b,-21),width=2);d.line((2,4,2,12),fill=tint(b,-13))
    return im
def omen(rider=False):
    m=Storm('storm_rider' if rider else 'storm_omen')
    m.joints=['Root','Head','Fore.L','Fore.R','Hind.L','Hind.R','Tail']+(['Rider.Torso','Rider.Mask','Rider.Arm.L','Rider.Arm.R']if rider else [])
    skin=(54,77,82);deep=(37,47,62);pale=(84,112,115);copper=(142,97,69)
    m.box((0,.975,-.115),(.740,.526,1.207),skin,'storm_coat')
    m.box((0,.955,.382),(.673,.52,.235),deep,'storm_coat')
    m.angle((0,1.373,.424),(.305,.733,.300),skin,'storm_coat',1,34)
    m.angle((0,1.577,.764),(.339,.269,.524),skin,'storm_head',1,31)
    m.angle((0,1.416,.252),(.177,.710,.145),deep,'mane',1,34)
    for side in (-1,1):
        m.angle((side*.114,1.821,.565),(.086,.205,.089),deep,'mane',1,-16)
    m.angle((0,.78,-.852),(.204,.78,.182),deep,'mane',6,22)
    for j,x,z in [(2,-.26,.4),(3,.26,.4),(4,-.26,-.54),(5,.26,-.54)]:
        m.box((x,.584,z),(.184,.603,.211),skin,'storm_coat',j)
        m.box((x,.164,z),(.170,.328,.193),deep,'storm_leg',j)
    if rider:
        armor=(70,73,95);cloth=(45,49,68);mask=(115,117,151);trim=(148,139,175)
        m.box((0,1.254,-.24),(.590,.12,.465),cloth,'cloth',0)
        m.box((0,1.324,-.24),(.509,.075,.366),copper,'armor',0)
        m.box((0,1.834,-.177),(.453,.493,.343),armor,'armor',7)
        m.box((0,1.849,.006),(.321,.248,.042),deep,'armor',7)
        m.box((0,2.064,-.167),(.419,.134,.36),trim,'cloth',7)
        m.box((0,2.318,-.121),(.447,.458,.385),cloth,'armor',8)
        m.box((0,2.32,.083),(.342,.310,.053),mask,'mask',8)
        m.box((0,2.553,-.119),(.395,.048,.384),armor,'armor',8)
        for side,j in [(-1,9),(1,10)]:
            m.box((side*.339,1.997,-.177),(.224,.195,.243),armor,'armor',j)
            m.box((side*.342,1.782,-.157),(.162,.411,.223),cloth,'cloth',j)
            m.box((side*.342,1.531,-.124),(.147,.113,.201),trim,'armor',j)
            m.box((side*.252,1.299,-.182),(.242,.223,.302),armor,'armor',7)
            m.box((side*.416,.994,-.159),(.167,.407,.195),cloth,'cloth',7)
            m.box((side*.416,.833,-.079),(.167,.136,.252),deep,'armor',7)
    return m
def ember():
    m=Storm('ember_scrapper');m.joints=['Body','Head','Left_Arm','Right_Arm','Left_Leg','Right_Leg']
    skin=(86,85,62);burn=(62,52,43);armor=(103,76,52);cloth=(76,62,53);ash=(115,99,72)
    m.box((0,1.043,0),(.486,.687,.351),cloth,'cloth',0)
    m.box((0,1.184,.186),(.435,.331,.078),armor,'ember_armor',0)
    m.box((0,.757,.18),(.45,.109,.076),burn,'armor',0)
    m.box((0,1.612,.018),(.482,.537,.423),skin,'ember_mask',1)
    m.box((0,1.86,-.005),(.505,.079,.449),burn,'armor',1)
    m.box((0,1.49,.247),(.33,.176,.077),ash,'ember_armor',1)
    for side,j,k in [(-1,2,4),(1,3,5)]:
        m.box((side*.344,1.311,.008),(.221,.164,.347),armor,'ember_armor',j)
        m.box((side*.347,1.023,.002),(.19,.432,.31),cloth,'cloth',j)
        m.box((side*.347,.737,.017),(.183,.159,.305),skin,'ember_armor',j)
        m.box((side*.12,.366,0),(.223,.732,.318),burn,'cloth',k)
        m.box((side*.12,.068,.046),(.232,.136,.379),armor,'ember_armor',k)
    m.box((-.153,1.095,.232),(.074,.174,.057),ash,'armor',0)
    return m
if __name__=='__main__':
    for m in (omen(False),omen(True),ember()):
        if '--capture' in sys.argv:capture(m.name)
        export(m.name,[(m,m.name+' weathered original atlas')])
