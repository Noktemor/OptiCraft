#!/usr/bin/env python3
"""Weathered guardians: riveted iron and snow with separate removable mask.
Rectangular pixel-art geometry only. Snow variants retain the old rig."""
from build_fever_fauna import Model,export as export_new,tint
from build_fever_livestock import capture,export as export_old
from PIL import Image,ImageDraw
import random,sys
class Guardian(Model):
    def box(self,center,size,color,kind='coat',joint=0):
        first=len(self.tiles);super().box(center,size,color,'coat',joint)
        self.tiles[first:]=[surface(color,kind,f,2729+first*31+f*19+sum(map(ord,self.name)))for f in range(6)]
    def old_facing(self):
        self.p=[(-x,y,-z)for x,y,z in self.p];self.n=[(-x,y,-z)for x,y,z in self.n]
def surface(color,kind,face,seed):
    r=random.Random(seed);b=tint(color,10 if face==2 else -13 if face==3 else 0);im=Image.new('RGBA',(16,16),b+(255,));d=ImageDraw.Draw(im)
    for _ in range(21):
        x,y=r.randrange(14),r.randrange(14);d.rectangle((x,y,min(15,x+r.choice([0,1,2])),min(15,y+r.choice([0,1,2]))),fill=tint(b,r.choice([-12,-7,-4,4,7,12])))
    if kind in ('metal','plate','iron_face'):
        # Oxide and old scratches are localized to corners/joins, not noise.
        d.line((0,0,15,0),fill=tint(b,19),width=1);d.line((0,15,15,15),fill=tint(b,-24),width=2)
        for x,y in [(0,12),(12,1),(13,12)]:
            if r.random()<.75:d.rectangle((x,y,min(15,x+2),min(15,y+2)),fill=(115,71,47))
        if kind=='metal' and face in (0,1,4,5):
            d.line((2,3,2,12),fill=tint(b,-15));d.line((3,4,3,9),fill=tint(b,14))
        if kind=='plate' and face==4:
            d.rectangle((1,1,14,14),outline=tint(b,-34),width=1)
            for x,y in [(2,2),(12,2),(2,12),(12,12)]:
                d.rectangle((x,y,x+1,y+1),fill=(52,49,48));d.point((x,y),fill=(175,156,120))
            d.line((7,3,7,12),fill=tint(b,-18),width=1)
            d.line((9,4,11,5,10,7),fill=(107,67,48),width=1)
        if kind=='iron_face' and face==4:
            # Inset eye slits, not a Minecraft villager-shaped long nose.
            for x in (2,10):
                d.rectangle((x,6,x+4,8),fill=(40,40,42))
                d.rectangle((x+1,7,x+3,7),fill=(153,155,103))
                d.point((x+1,7),fill=(207,208,153))
            d.rectangle((7,8,8,11),fill=tint(b,-27));d.line((4,13,11,13),fill=(54,51,51))
    elif kind=='moss':
        d.polygon([(0,1),(5,1),(5,5),(8,5),(8,9),(12,9),(12,15),(6,15),(6,11),(2,11),(2,6),(0,6)],fill=(89,105,73))
        d.rectangle((3,4,6,6),fill=(123,131,87));d.rectangle((7,10,9,12),fill=(74,85,62))
    elif kind=='snow':
        if face in (0,1,4,5):
            d.polygon([(0,12),(4,10),(9,12),(13,11),(15,13),(15,15),(0,15)],fill=tint(b,-14))
            d.rectangle((2,11,5,12),fill=tint(b,-18))
    elif kind=='scarf':
        d.line((1,3,14,3),fill=tint(b,18));d.line((0,13,15,13),fill=tint(b,-18),width=2)
        for x in (3,7,11):d.rectangle((x,5,x+1,10),fill=tint(b,-9))
    elif kind=='pumpkin':
        for x in (2,6,10,14):
            d.line((x,0,x-1,7,x,15),fill=tint(b,-30),width=2);d.line((x+1,1,x+1,14),fill=tint(b,14))
        if face==4:
            for x in (2,10):
                d.polygon([(x,4),(x+4,5),(x+3,8),(x,8)],fill=(51,36,31))
                d.point((x+2,7),fill=(197,125,65))
            d.polygon([(3,11),(6,10),(6,12),(9,12),(9,10),(13,11),(11,14),(4,14)],fill=(53,36,30))
    elif kind=='snow_face' and face==4:
        for x in (3,10):
            d.rectangle((x,5,x+2,7),fill=(58,64,67));d.point((x,5),fill=(169,176,172))
        d.rectangle((7,9,8,11),fill=(143,99,66));d.line((5,13,10,13),fill=(100,113,112))
    return im
def iron():
    m=Guardian('iron_golem');steel=(107,111,106);dark=(65,71,72);rim=(135,130,115);old=(94,94,85)
    body=m.joint('Body',(0,1.48,0));head=m.joint('Head',(0,2.18,0))
    m.box((0,1.485,0),(.995,1.025,.603),steel,'metal',body)
    m.box((0,1.760,.318),(.794,.478,.092),old,'plate',body)
    m.box((0,1.205,.316),(.655,.297,.074),dark,'plate',body)
    m.box((0,2.029,0),(.654,.115,.482),dark,'metal',body)
    m.box((0,2.361,.012),(.651,.684,.627),steel,'iron_face',head)
    m.box((0,2.705,.015),(.704,.07,.66),rim,'metal',head)
    m.box((0,2.169,.354),(.405,.117,.066),old,'metal',head)
    for side in (-1,1):
        a=m.joint('Front.L' if side<0 else 'Front.R',(side*.711,1.835,0))
        m.box((side*.714,1.847,0),(.452,.312,.523),rim,'metal',a)
        m.box((side*.735,1.322,0),(.329,.772,.398),steel,'metal',a)
        m.box((side*.735,.707,.02),(.411,.442,.476),old,'plate',a)
        m.box((side*.735,.499,.026),(.389,.114,.456),dark,'metal',a)
        l=m.joint('Back.L' if side<0 else 'Back.R',(side*.291,.932,0))
        m.box((side*.286,.564,0),(.390,.735,.455),steel,'metal',l)
        m.box((side*.286,.11,.052),(.432,.22,.536),old,'metal',l)
    m.box((-.314,1.38,.36),(.151,.537,.030),(99,112,83),'moss',body)
    m.box((.342,2.416,.084),(.018,.26,.22),(106,119,83),'moss',head)
    m.custom_clips=[('Idle',2.8,[('Head',1,[0,2,0,-2,0])]),('Walk',.88,[('Front.L',0,[0,15,0,-15,0]),('Front.R',0,[0,-15,0,15,0]),('Back.L',0,[0,-20,0,20,0]),('Back.R',0,[0,20,0,-20,0])]),('Attack',.72,[('Front.L',0,[0,-58,-108,-54,0]),('Front.R',0,[0,-58,-108,-54,0]),('Head',0,[0,3,-8,0,0])])]
    return m
def iron_flower():
    # Same articulated body, with a short-lived separate prop bound to the
    # right fist; the raised pose turns the stem upright.
    m=iron();m.name='iron_golem_flower';j=m.joints.index('Front.R')
    m.box((.735,.70,.43),(.055,.055,.38),(69,103,60),'coat',j)
    m.box((.81,.70,.43),(.17,.038,.075),(87,117,70),'coat',j)
    m.box((.657,.70,.50),(.137,.038,.064),(76,102,54),'coat',j)
    for dx,dy in ((.075,0),(-.075,0),(0,.075),(0,-.075)):
        m.box((.735+dx,.70+dy,.625),(.13,.13,.085),(153,53,61),'coat',j)
    m.box((.735,.70,.666),(.085,.085,.055),(84,32,43),'coat',j)
    m.custom_clips.append(('Offer',4.0,[('Front.R',0,[0,-78,-85,-78,0]),('Head',0,[0,8,10,8,0])]))
    return m
def snow(unmasked):
    m=Guardian('snow_guardian_unmasked' if unmasked else 'snow_guardian');m.joints=['root','spine','head','front_left','front_right','back_left','back_right','tail'];snow=(181,187,180);shadow=(137,153,156);scarf=(68,105,110);twig=(110,82,59)
    m.box((0,.616,0),(.638,.651,.478),snow,'snow',1)
    m.box((0,.987,0),(.573,.436,.442),snow,'snow',1)
    m.box((0,1.238,0),(.608,.14,.474),scarf,'scarf',1)
    m.box((.16,1.05,.237),(.143,.347,.072),scarf,'scarf',1)
    for side,j,k in [(-1,4,6),(1,3,5)]:
        m.box((side*.342,1.008,0),(.148,.339,.167),snow,'snow',j)
        m.box((side*.354,.83,.014),(.123,.141,.173),shadow,'snow',j)
        m.box((side*.158,.183,0),(.265,.366,.427),snow,'snow',k)
        m.box((side*.158,.061,.025),(.283,.122,.448),shadow,'snow',k)
    for y in (.75,.91,1.065):m.box((0,y,.228),(.075,.068,.029),(67,80,80),'metal',1)
    if unmasked:
        m.box((0,1.484,.006),(.475,.508,.457),snow,'snow_face',2)
    else:
        m.box((0,1.532,.006),(.496,.530,.477),(159,102,48),'pumpkin',2)
        m.box((0,1.832,.002),(.079,.121,.093),twig,'coat',2)
    m.old_facing();return m
if __name__=='__main__':
    export_new(iron_flower())
    if '--flower-only' in sys.argv:sys.exit(0)
    export_new(iron())
    for u in (False,True):
        m=snow(u)
        if '--capture' in sys.argv:capture(m.name)
        export_old(m.name,[(m,m.name+' weathered atlas')])
