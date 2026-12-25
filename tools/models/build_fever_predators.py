#!/usr/bin/env python3
"""Ashen wolf and dappled ocelot, original pixel-art cuboid forms with
exact old rig/animation data and old -Z model facing convention."""
from build_fever_fauna import Model,tint
from build_fever_livestock import capture,export
from PIL import Image,ImageDraw
import math,random,sys
class Predator(Model):
    def __init__(self,name):
        super().__init__(name);self.joints=['root','spine','head','front_left','front_right','back_left','back_right','tail']
    def box(self,center,size,color,kind='coat',joint=0):
        offset=len(self.tiles);super().box(center,size,color,'coat',joint)
        self.tiles[offset:]=[surface(self.name,color,kind,f,899+offset*27+f*19)for f in range(6)]
    def angle(self,center,size,color,kind,joint,degrees):
        first=len(self.p);self.box(center,size,color,kind,joint);r=math.radians(degrees);c,s=math.cos(r),math.sin(r)
        for i in range(first,len(self.p)):
            x,y,z=self.p[i];dy=y-center[1];dz=z-center[2];self.p[i]=(x,center[1]+c*dy-s*dz,center[2]+s*dy+c*dz)
            x,y,z=self.n[i];self.n[i]=(x,c*y-s*z,s*y+c*z)
    def old_facing(self):
        self.p=[(-x,y,-z)for x,y,z in self.p];self.n=[(-x,y,-z)for x,y,z in self.n]
def surface(name,color,kind,face,seed):
    wolf=name=='ashen_wolf';r=random.Random(seed);b=tint(color,9 if face==2 else -11 if face==3 else 0)
    im=Image.new('RGBA',(16,16),b+(255,));d=ImageDraw.Draw(im)
    for _ in range(19):
        x,y=r.randrange(15),r.randrange(15);d.rectangle((x,y,min(15,x+r.choice([0,1,2])),min(15,y+r.choice([0,1,2]))),fill=tint(b,r.choice([-13,-8,-4,5,9,14])))
    if kind in ('coat','flank'):
        if wolf:
            if face==2:
                d.polygon([(4,0),(12,0),(11,3),(13,6),(10,10),(12,15),(4,15),(6,10),(3,5)],fill=(70,72,76))
            if face in (0,1):d.polygon([(0,11),(4,9),(8,11),(11,9),(15,12),(15,15),(0,15)],fill=(159,153,137))
        else:
            # irregular rosettes, never strong tiger stripes
            for x,y in [(2,2),(8,3),(13,6),(4,9),(10,11),(1,14),(14,14)]:
                xx=x+r.choice([-1,0,1]);yy=y+r.choice([-1,0,1]);xx=max(0,min(13,xx));yy=max(0,min(13,yy))
                d.rectangle((xx,yy,xx+1,yy+2),fill=(81,62,45))
                if (xx+yy)%3==0:d.point((xx+1,yy+1),fill=(147,114,72))
            if face in (0,1):d.line((0,15,15,15),fill=(182,164,128),width=2)
    elif kind=='head':
        if wolf:
            if face==4:d.polygon([(0,8),(4,6),(8,9),(11,6),(15,8),(15,15),(0,15)],fill=(171,162,146))
            if face in (0,1):d.polygon([(0,10),(5,8),(10,8),(15,10),(15,15),(0,15)],fill=(149,144,133))
        else:
            if face==4:d.polygon([(0,9),(3,7),(7,9),(12,7),(15,9),(15,15),(0,15)],fill=(183,166,128))
            for x,y in [(1,2),(5,1),(11,1),(13,10),(2,12)]:d.rectangle((x,y,min(15,x+1),min(15,y+2)),fill=(92,68,50))
        if face==4:
            for x in (3,10):
                d.rectangle((x,5,x+2,7),fill=(42,35,36));d.point((x+1,6),fill=(169,159,116) if wolf else (137,174,121))

    elif kind=='muzzle':
        if face==4:d.rectangle((5,4,10,7),fill=(51,43,43));d.line((7,8,7,11),fill=(84,67,62));d.line((3,12,11,12),fill=(84,67,62))
    elif kind=='ear' and face==4:
        d.rectangle((3,3,12,12),fill=(117,91,86) if wolf else (155,113,91));d.rectangle((5,4,10,10),fill=(154,124,107))
    elif kind=='tail' and not wolf:
        for y in (5,11):d.rectangle((0,y,15,y+2),fill=(75,55,43))
    elif kind=='leg':
        if face in (0,1,4,5):
            if not wolf:
                for x,y in [(2,2),(10,5),(4,9)]:d.rectangle((x,y,x+2,y+1),fill=(79,62,48))
            d.rectangle((0,12,15,15),fill=tint(b,-18))
    return im
def build(name):
    m=Predator(name);wolf=name=='ashen_wolf'
    if wolf:
        coat=(109,110,103);dark=(67,69,73);pale=(166,158,139)
        m.box((0,.682,-.057),(.49,.344,.924),coat,'coat',1)
        m.box((0,.732,.255),(.527,.378,.306),coat,'coat',1)
        m.box((0,.595,.365),(.38,.22,.19),pale,'flank',1)
        m.box((0,.839,.477),(.398,.303,.337),coat,'head',2)
        m.box((0,.754,.704),(.269,.151,.21),pale,'muzzle',2)
        m.box((0,.694,.697),(.229,.052,.181),dark,'coat',2)
        for side in (-1,1):
            m.box((side*.137,1.041,.428),(.107,.191,.114),dark,'ear',2)
        for j,x,z in [(3,.195,.31),(4,-.195,.31),(5,.192,-.31),(6,-.192,-.31)]:
            m.box((x,.278,z),(.150,.556,.169),coat,'leg',j)
            m.box((x,.047,z+.029),(.180,.094,.221),pale if j in (3,5) else dark,'leg',j)
        m.angle((0,.54,-.647),(.16,.44,.16),coat,'tail',7,27)
        m.angle((0,.388,-.866),(.174,.243,.174),dark,'tail',7,43)
    else:
        coat=(153,122,75);dark=(91,66,47);pale=(188,169,126)
        m.box((0,.511,-.031),(.327,.283,.823),coat,'coat',1)
        m.box((0,.441,.022),(.253,.103,.703),pale,'flank',1)
        m.box((0,.679,.458),(.287,.257,.276),coat,'head',2)
        m.box((0,.614,.606),(.184,.094,.073),pale,'muzzle',2)
        for side in (-1,1):m.box((side*.104,.823,.418),(.078,.134,.094),dark,'ear',2)
        for j,x,z in [(3,.141,.30),(4,-.141,.30),(5,.141,-.31),(6,-.141,-.31)]:
            m.box((x,.224,z),(.101,.448,.117),coat,'leg',j)
            m.box((x,.036,z+.023),(.119,.072,.149),pale,'leg',j)
        m.angle((0,.663,-.607),(.073,.292,.075),coat,'tail',7,-64)
        m.angle((0,.733,-.846),(.069,.352,.071),coat,'tail',7,-73)
    m.old_facing();return m
if __name__=='__main__':
    for n in ('ashen_wolf','dappled_ocelot'):
        if '--capture' in sys.argv:capture(n)
        m=build(n);export(n,[(m,n+' original pixel coat')])
