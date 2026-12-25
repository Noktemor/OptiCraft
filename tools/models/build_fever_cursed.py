#!/usr/bin/env python3
"""Original witch and duskbound resident forms, articulated-looking static
cuboids with painted creases, potion belt and separate seated variants."""
from build_fever_villagers import ROOT,write
from build_fever_fauna import Model,tint
from copy import deepcopy
from PIL import Image,ImageDraw
import random,math

class Cursed(Model):
    def box(self,center,size,color,kind='coat',joint=0):
        first=len(self.tiles);super().box(center,size,color,'coat',joint)
        self.tiles[first:]=[surface(color,kind,face,1013+first*23+face*11+sum(map(ord,self.name)))for face in range(6)]
def surface(color,kind,face,seed):
    r=random.Random(seed);b=tint(color,8 if face==2 else -10 if face==3 else 0);im=Image.new('RGBA',(16,16),b+(255,));d=ImageDraw.Draw(im)
    for _ in range(20):
        x,y=r.randrange(14),r.randrange(14);d.rectangle((x,y,min(15,x+r.choice([0,1,2])),min(15,y+r.choice([0,1,2]))),fill=tint(b,r.choice([-14,-8,-4,4,8,13])))
    if kind in ('cloth','hood','robe'):
        if face in (0,1,4,5):
            d.line((0,15,15,15),fill=tint(b,-22),width=2)
            d.line((1,2,1,13),fill=tint(b,-13))
            d.line((13,3,12,8,13,14),fill=tint(b,-14))
            d.point((7,11),fill=tint(b,13))
        if kind=='robe' and face==4:
            d.line((2,1,2,13),fill=(106,101,94),width=2);d.line((13,1,13,13),fill=(106,101,94),width=2)
            d.rectangle((7,9,8,13),fill=tint(b,-23))
    elif kind in ('witch_face','dusk_face') and face==4:
        # Dark, quiet eye sockets with a tiny warm reflection.
        for x in (3,10):
            d.rectangle((x-1,4,x+3,5),fill=(74,62,63))
            d.rectangle((x,6,x+2,8),fill=(40,36,40))
            d.point((x+1,7),fill=(185,148,84) if kind=='dusk_face' else (126,132,106))
        d.rectangle((6,10,9,11),fill=tint(b,-16));d.line((4,13,11,13),fill=(79,62,64))
        if kind=='dusk_face':
            d.rectangle((1,9,2,12),fill=(76,90,87));d.rectangle((12,10,14,12),fill=(80,93,87))
    elif kind=='vial':
        d.rectangle((0,0,15,2),fill=(85,61,43));d.rectangle((2,3,4,12),fill=tint(b,33));d.rectangle((13,5,15,13),fill=tint(b,-26))
    elif kind=='metal':
        d.rectangle((1,1,14,14),outline=tint(b,-24),width=2)
    return im
def duskbound():
    m=Cursed('villager_duskbound');skin=(112,125,118);cloth=(66,97,96);hood=(54,70,79);apron=(75,91,87);dark=(54,53,55);leather=(94,75,57)
    m.box((0,1.037,0),(.570,.701,.358),cloth,'cloth')
    m.box((0,.88,.183),(.569,.50,.07),apron,'robe')
    m.box((0,.766,.196),(.565,.092,.081),leather,'metal')
    m.box((0,1.621,.004),(.566,.535,.544),skin,'dusk_face')
    m.box((0,1.899,.009),(.595,.085,.576),hood,'hood')
    m.box((0,1.541,.307),(.125,.143,.12),tint(skin,-9),'coat')
    m.box((0,1.361,.006),(.601,.126,.59),hood,'hood')
    for side in (-1,1):
        m.box((side*.342,1.066,.018),(.225,.60,.283),cloth,'cloth')
        m.box((side*.344,.718,.04),(.206,.151,.26),skin)
        m.box((side*.146,.375,0),(.228,.63,.291),dark,'cloth',1)
        m.box((side*.146,.061,.024),(.243,.122,.331),dark,'cloth',1)
    return m
def witch():
    m=Cursed('witch');hood=(47,74,76);robe=(58,85,80);dark=(42,53,58);skin=(154,132,109);trim=(83,101,96);leather=(104,76,57)
    m.box((0,.748,0),(.49,.855,.355),robe,'robe')
    m.box((0,1.133,0),(.513,.288,.383),hood,'hood')
    m.box((0,1.393,0),(.444,.425,.42),skin,'witch_face')
    m.box((0,1.590,-.027),(.518,.158,.474),hood,'hood')
    m.box((0,1.530,-.019),(.555,.073,.50),hood,'hood')
    m.box((-.037,1.725,-.04),(.282,.115,.267),dark,'hood')
    for side in (-1,1):
        m.box((side*.222,1.359,-.049),(.080,.305,.332),hood,'hood')
        m.box((side*.247,1.002,0),(.102,.479,.254),trim,'cloth')
    m.box((.00,1.324,.239),(.115,.149,.119),tint(skin,-13),'coat')
    m.box((0,.866,.190),(.495,.096,.079),leather,'metal')
    m.box((-.182,.824,.241),(.106,.217,.096),(126,91,142),'vial')
    m.box((.144,.816,.233),(.116,.177,.088),(138,110,76),'vial')
    m.box((0,.400,0),(.465,.461,.342),robe,'robe',1)
    m.box((0,.083,0),(.479,.166,.36),dark,'cloth',1)
    return m
def seat(m,hip,lower,angle):
    s=deepcopy(m);r=math.radians(angle);c,k=math.cos(r),math.sin(r)
    for i,(x,y,z) in enumerate(s.p):
        if s.j[i][0]==1:y,z=hip+c*(y-hip)-k*z,k*(y-hip)+c*z
        s.p[i]=(x,y-lower,z)
        if s.j[i][0]==1:
            x,y,z=s.n[i];s.n[i]=(x,c*y-k*z,k*y+c*z)
    return s
def write_duskbound():
    d=duskbound();write(d,ROOT/'assets/mobs/villager_duskbound.glb');write(seat(d,.676,.44,-78),ROOT/'assets/mobs/villager_duskbound_seated.glb')
def write_witch():
    w=witch();write(w,ROOT/'assets/mobs/witch.glb')
    # The draped lower skirt becomes a compact seated skirt. Upper garments
    # retain their faces/texture and exactly the original .35 height reduction.
    s=deepcopy(w)
    for i,(x,y,z) in enumerate(s.p):
        if s.j[i][0]==1:s.p[i]=(x,.04+y*(.37/.631),z*1.95+.19)
        else:s.p[i]=(x,max(.04,y-.35),z)
    write(s,ROOT/'assets/mobs/witch_boat.glb')
if __name__=='__main__':
    write_duskbound();write_witch()
