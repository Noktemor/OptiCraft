#!/usr/bin/env python3
"""Forest enemies and rift beast: original voxel silhouettes, weathered
cloth, patinated masks and crystal pixels. Preserve authored old animation."""
from build_fever_fauna import Model,tint
from build_fever_livestock import capture,export
from PIL import Image,ImageDraw
import random,sys,math
class Enemy(Model):
    def box(self,center,size,color,kind='coat',joint=0):
        offset=len(self.tiles);super().box(center,size,color,'coat',joint)
        self.tiles[offset:]=[surface(color,kind,f,5417+offset*29+f*17+sum(map(ord,self.name)))for f in range(6)]
    def angle(self,center,size,color,kind,joint,degrees):
        first=len(self.p);self.box(center,size,color,kind,joint);r=math.radians(degrees);c,s=math.cos(r),math.sin(r)
        for i in range(first,len(self.p)):
            x,y,z=self.p[i];dy=y-center[1];dz=z-center[2];self.p[i]=(x,center[1]+c*dy-s*dz,center[2]+s*dy+c*dz)
            x,y,z=self.n[i];self.n[i]=(x,c*y-s*z,s*y+c*z)
    def old_facing(self):self.p=[(-x,y,-z)for x,y,z in self.p];self.n=[(-x,y,-z)for x,y,z in self.n]
def surface(color,kind,face,seed):
    r=random.Random(seed);b=tint(color,8 if face==2 else -12 if face==3 else 0);im=Image.new('RGBA',(16,16),b+(255,));d=ImageDraw.Draw(im)
    for _ in range(20):
        x,y=r.randrange(14),r.randrange(14);d.rectangle((x,y,min(15,x+r.choice([0,1,2])),min(15,y+r.choice([0,1,2]))),fill=tint(b,r.choice([-13,-8,-4,4,8,13])))
    if kind in ('cloth','hood','robe'):
        if face in (0,1,4,5):
            d.line((1,1,1,14),fill=tint(b,-16));d.line((0,14,15,14),fill=tint(b,-20),width=2)
            for x,y in [(3,10),(9,12),(13,8)]:d.rectangle((x,y,min(15,x+2),min(15,y+2)),fill=tint(b,-14))
        if kind=='robe' and face==4:
            d.line((2,1,2,12),fill=(119,107,68));d.line((13,2,13,12),fill=(119,107,68))
            d.rectangle((6,4,9,6),outline=(153,129,78))
            d.line((7,8,8,11,7,13),fill=(139,118,73))
    elif kind in ('armor','mask'):
        d.line((0,0,15,0),fill=tint(b,17));d.line((0,15,15,15),fill=tint(b,-22),width=2)
        if face==4:
            d.rectangle((1,1,14,14),outline=tint(b,-21),width=1)
            for x,y in [(2,2),(12,2),(2,12),(12,12)]:d.point((x,y),fill=(175,149,96))
            if kind=='mask':
                d.rectangle((2,5,13,9),fill=(34,30,34))
                for x in (3,10):d.rectangle((x,6,x+2,8),fill=(195,166,95));d.point((x+1,6),fill=(224,198,132))
                d.line((7,10,8,13),fill=tint(b,-28),width=2)
    elif kind=='crystal':
        d.rectangle((0,0,15,2),fill=tint(b,27));d.line((3,2,3,13),fill=tint(b,22),width=3)
        d.line((10,1,12,8,11,13),fill=tint(b,-21))
        if face==2:d.polygon([(2,2),(12,2),(15,8),(11,12),(4,14),(1,7)],fill=tint(b,22))
    elif kind=='rift_hide':
        if face in (0,1,4,5):
            d.line((0,12,15,12),fill=tint(b,-17),width=2)
            d.line((2,3,5,2,11,4,14,3),fill=tint(b,13))
    elif kind=='rift_face' and face==4:
        xs=(3,10)
        for x in xs:
            d.rectangle((x,5,x+3,7),fill=(34,33,48))
            d.rectangle((x+1,6,x+2,6),fill=(131,200,178))
    elif kind in ('wisp','wisp_face'):
        d.rectangle((0,0,15,2),fill=tint(b,22));d.rectangle((0,13,15,15),fill=tint(b,-22))
        for xx,yy in [(1,5),(9,3),(12,10),(5,12)]:
            d.rectangle((xx,yy,min(15,xx+2),yy+1),fill=tint(b,23))
        if kind=='wisp_face' and face==4:
            d.rectangle((1,4,14,11),fill=(43,37,60))
            for x in (4,10):
                d.rectangle((x,7,x+2,8),fill=(151,132,185));d.point((x+1,7),fill=(208,190,226))
    return im
def harrow():
    m=Enemy('dusk_harrow');m.joints=['root','spine','head','front_left','front_right','back_left','back_right','tail']
    skin=(65,57,85);deep=(40,37,58);rim=(93,86,111);teal=(86,170,153)
    m.box((0,.767,-.066),(.826,.383,1.04),skin,'rift_hide',1)
    m.box((0,.835,.264),(.883,.52,.392),deep,'rift_hide',1)
    m.box((0,1.083,.439),(.444,.35,.385),skin,'rift_face',2)
    m.box((0,.963,.616),(.33,.19,.149),deep,'rift_hide',2)
    m.box((0,.887,.602),(.284,.075,.122),rim,'rift_hide',2)
    for side in (-1,1):
        m.box((side*.166,1.302,.394),(.113,.214,.124),deep,'rift_hide',2)
        m.box((side*.166,1.42,.394),(.10,.12,.108),teal,'crystal',2)
    m.box((0,1.069,-.034),(.185,.139,.742),deep,'rift_hide',1)
    for i,z in enumerate((.17,-.13,-.43)):
        m.box((-.013,1.158,z),(.114,.17-i*.023,.12),teal if i==0 else rim,'crystal',1)
    for j,x,z in [(3,.306,.31),(4,-.306,.31),(5,.306,-.31),(6,-.306,-.31)]:
        m.box((x,.343,z),(.265,.686,.246),skin,'rift_hide',j)
        m.box((x,.069,z+.035),(.304,.138,.278),deep,'rift_hide',j)
    m.angle((0,.586,-.755),(.193,.409,.161),deep,'rift_hide',7,-53)
    m.angle((0,.713,-.947),(.155,.163,.145),teal,'crystal',7,-25)
    m.old_facing();return m
def weaver():
    m=Enemy('heathwatch_weaver');m.joints=['Root','Torso','Mask','Sleeve.L','Sleeve.R','Foot.L','Foot.R']
    cloth=(84,57,72);hood=(64,85,65);dark=(56,42,53);mask=(135,104,60);trim=(128,109,68)
    m.box((0,.644,-.02),(.431,.757,.349),cloth,'robe',1)
    m.box((0,.498,0),(.457,.466,.364),dark,'robe',1)
    m.box((0,1.072,0),(.486,.176,.387),hood,'cloth',1)
    m.box((0,1.377,.013),(.455,.537,.411),hood,'hood',2)
    m.box((0,1.642,-.027),(.376,.068,.363),hood,'hood',2)
    m.box((0,1.361,.225),(.347,.383,.075),mask,'mask',2)
    for s,j,k in [(-1,3,5),(1,4,6)]:
        m.box((s*.275,.971,-.009),(.18,.437,.311),hood,'cloth',j)
        m.box((s*.277,.76,.02),(.168,.248,.264),cloth,'robe',j)
        m.box((s*.277,.655,.034),(.157,.075,.202),trim,'armor',j)
        m.box((s*.11,.245,-.004),(.219,.49,.239),dark,'cloth',k)
        m.box((s*.11,.048,.028),(.222,.096,.284),dark,'armor',k)
    return m
def guard():
    m=Enemy('heathwatch_guard');m.joints=['Root','Torso','Mask','Arm.L','Arm.R','Leg.L','Leg.R']
    cloth=(59,69,57);hood=(82,90,67);dark=(47,47,45);mask=(125,99,66);steel=(133,134,121);trim=(136,109,64)
    m.box((0,.983,0),(.52,.572,.348),cloth,'cloth',1)
    m.box((0,1.138,.186),(.47,.247,.075),hood,'armor',1)
    m.box((0,.794,.177),(.507,.112,.083),dark,'armor',1)
    m.box((0,1.518,.024),(.458,.473,.411),hood,'hood',2)
    m.box((0,1.741,.011),(.489,.038,.429),hood,'armor',2)
    m.box((0,1.487,.233),(.393,.314,.075),mask,'mask',2)
    for s,j,k in [(-1,3,5),(1,4,6)]:
        m.box((s*.296,1.315,.0),(.194,.196,.346),hood,'armor',j)
        m.box((s*.29,1.06,0),(.17,.405,.258),cloth,'cloth',j)
        m.box((s*.29,.837,.026),(.169,.14,.254),trim,'armor',j)
        m.box((s*.13,.369,0),(.242,.734,.275),dark,'cloth',k)
        m.box((s*.13,.05,.022),(.249,.1,.307),dark,'armor',k)
    # Original little held blade silhouette; bound to its hand rather than chest.
    m.box((.305,.971,.282),(.071,.145,.07),trim,'armor',4)
    m.box((.305,1.177,.282),(.084,.286,.047),steel,'armor',4)
    return m
def wisp():
    m=Enemy('heathwatch_wisp');m.joints=['Root','Wing.L','Wing.R']
    b=(94,65,135);deep=(63,43,90);light=(141,119,183)
    m.box((0,.274,0),(.36,.373,.285),deep,'wisp_face',0)
    m.box((0,.458,-.008),(.294,.184,.245),b,'wisp',0)
    m.box((0,.087,-.005),(.241,.174,.231),deep,'wisp',0)
    for s,j in [(-1,1),(1,2)]:
        m.box((s*.254,.275,0),(.161,.143,.173),b,'wisp',j)
        m.box((s*.378,.297,.007),(.104,.11,.104),light,'wisp',j)
    return m
if __name__=='__main__':
    for f in (harrow,weaver,guard,wisp):
        m=f()
        if '--capture' in sys.argv:capture(m.name)
        export(m.name,[(m,m.name+' weathered texture')])
