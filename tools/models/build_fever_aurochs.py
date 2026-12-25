#!/usr/bin/env python3
"""Snow aurochs: original winter coat and heavy chest, compact voxel anatomy.
Retains existing adult/calf rigs, inverse bind matrices and animation samples."""
from build_fever_livestock import ROOT,RIGS,capture,export
from build_fever_fauna import Model,tint
from PIL import Image,ImageDraw
import random,math,sys
class Aurochs(Model):
    def __init__(self,name,calf):
        super().__init__(name);self.calf=calf;self.joints=['Root','Head','Fore.L','Fore.R','Hind.L','Hind.R','Tail']
    def box(self,center,size,color,kind='coat',joint=0):
        if self.calf:
            if joint==1:
                anchor=(0,1.06,.54);center=tuple(a+(v-a)*f for a,v,f in zip(anchor,center,(1.15,1.10,1.06)));size=tuple(v*f for v,f in zip(size,(1.15,1.10,1.06)))
            scale=(.62,.60,.57);center=tuple(v*f for v,f in zip(center,scale));size=tuple(v*f for v,f in zip(size,scale))
        offset=len(self.tiles);super().box(center,size,color,'coat',joint)
        self.tiles[offset:]=[surface(self.calf,color,kind,f,2953+offset*31+f*13)for f in range(6)]
def surface(calf,color,kind,face,seed):
    r=random.Random(seed);b=tint(color,11 if face==2 else -11 if face==3 else 0);im=Image.new('RGBA',(16,16),b+(255,));d=ImageDraw.Draw(im)
    for _ in range(22):
        x,y=r.randrange(15),r.randrange(15);d.rectangle((x,y,min(15,x+r.choice([0,1,1,2])),min(15,y+r.choice([0,1,2]))),fill=tint(b,r.choice([-13,-8,-5,4,8,12,17])))
    if kind in ('frost','mane','head'):
        # Frost gathers along the upper surface; downward-facing fur is dark.
        snow=(151,139,119) if calf else (129,128,119)
        if face==2:
            for _ in range(9):
                x,y=r.randrange(14),r.randrange(14);d.rectangle((x,y,min(15,x+1+r.randrange(3)),min(15,y+1+r.randrange(2))),fill=tint(snow,r.choice([-12,-5,2,8])))
        elif face in (0,1,4,5):
            for _ in range(8):
                x,y=r.randrange(14),r.randrange(4)
                d.rectangle((x,y,min(15,x+1+r.randrange(2)),min(5,y+r.randrange(2))),fill=tint(snow,-9))
    if kind=='mane':
        if face in (0,1,4,5):
            for xx in (1,5,9,13):
                yy=r.randrange(6,10)
                d.line((xx,yy,xx-1,min(14,yy+3),xx,15),fill=tint(b,-12),width=1)
                d.point((xx+1,min(15,yy+2)),fill=tint(b,11))
    elif kind=='head':
        if face in (0,1):
            d.rectangle((9,4,13,6),fill=(62,52,49));d.rectangle((10,6,13,9),fill=(34,32,35));d.rectangle((11,6,12,8),fill=(124,105,72));d.point((11,6),fill=(183,162,117))
        if face==4:d.polygon([(3,1),(12,1),(12,5),(9,7),(9,11),(6,10),(5,6)],fill=(142,131,113))
    elif kind=='muzzle':
        if face==4:
            for x in (4,10):d.rectangle((x-1,5,x+1,8),fill=(49,42,41));d.point((x,4),fill=tint(b,24))
            d.line((2,12,13,12),fill=tint(b,-29),width=2)
    elif kind=='horn':
        for y in (5,10):d.line((0,y,15,y),fill=tint(b,-18),width=2)
    elif kind=='hoof':
        if face in (0,1,4,5):d.rectangle((0,11,15,15),fill=(51,45,43));d.line((7,10,7,15),fill=(34,30,31))
    return im
def build(calf):
    name='snow_aurochs_calf' if calf else 'snow_aurochs';m=Aurochs(name,calf)
    coat=(117,87,65) if calf else (86,76,67);dark=(91,66,55) if calf else (59,53,51);frost=(139,123,101) if calf else (116,113,105);nose=(150,128,104);horn=(191,177,143);hoof=(66,57,53)
    # Compact, deep-body silhouette with the shoulder hump distinct from rump.
    m.box((0,.838,-.195),(.797,.556,1.30),coat,'frost',0)
    m.box((0,.813,-.707),(.684,.46,.386),coat,'frost',0)
    m.box((0,.899,.276),(.947,.76,.622),dark,'mane',0)
    m.box((0,1.288,.214),(.791,.148,.50),frost,'frost',0)
    m.box((0,.632,.5),(.692,.42,.22),dark,'mane',0)
    m.box((0,.483,.491),(.47,.22,.17),dark,'mane',0)
    # Short strong legs with each hoof attached to its own original joint.
    for x,z,j in [(-.32,.45,2),(.32,.45,3),(-.30,-.53,4),(.30,-.53,5)]:
        m.box((x,.474,z),(.242,.432,.229),dark if j<4 else coat,'mane' if j<4 else 'coat',j)
        m.box((x,.127,z),(.18,.254,.183),hoof,'hoof',j)
    m.box((0,1.019,.806),(.505,.279,.267),dark,'head',1)
    m.box((0,1.125,.887),(.419,.108,.181),frost,'frost',1)
    m.box((0,.861,.9665),(.405,.173,.197),nose,'muzzle',1)
    m.box((0,.787,.946),(.326,.056,.17),dark,'coat',1)
    for side in (-1,1):
        m.box((side*.4785,.887,.22),(.046,.135,.18),dark,'mane',0)
        m.box((side*.307,1.052,.680),(.153,.107,.133),dark,'coat',1)
        if not calf:
            # Swept short, thick horn: two clean cuboids, not a curved mesh.
            m.box((side*.307,1.120,.747),(.171,.094,.102),horn,'horn',1)
            m.box((side*.415,1.151,.747),(.111,.11,.089),horn,'horn',1)
            m.box((side*.464,1.202,.747),(.063,.09,.083),(165,153,128),'horn',1)
        else:m.box((side*.203,1.126,.778),(.067,.063,.07),frost,'coat',1)
    m.box((0,.838,-.899),(.088,.41,.078),dark,'mane',6)
    m.box((0,.607,-.924),(.135,.168,.104),dark,'mane',6)
    return m
if __name__=='__main__':
    for calf in (False,True):
        m=build(calf)
        if '--capture' in sys.argv:capture(m.name)
        export(m.name,[(m,'Frozen winter coat')])
