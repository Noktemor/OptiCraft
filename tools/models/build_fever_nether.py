#!/usr/bin/env python3
"""Original Nether creatures in the shared pixel-textured cuboid style."""
from build_fever_heathwatch import Enemy
from build_fever_livestock import capture,export
from build_fever_fauna import Model,tint
from PIL import Image,ImageDraw
import random,sys
class Nether(Enemy):
    def __init__(self,name):
        super().__init__('nether_'+name)
        self.joints=['root','spine','head','front_left','front_right','back_left','back_right','tail']
    def box(self,center,size,color,kind='hide',joint=0):
        first=len(self.tiles);Model.box(self,center,size,color,'coat',joint)
        self.tiles[first:]=[surface(color,kind,f,1245+first*17+f*31+sum(map(ord,self.name)))for f in range(6)]
def surface(color,kind,face,seed):
    r=random.Random(seed);b=tint(color,9 if face==2 else -11 if face==3 else 0)
    im=Image.new('RGBA',(16,16),b+(255,));d=ImageDraw.Draw(im)
    for _ in range(20):
        x,y=r.randrange(16),r.randrange(16)
        d.rectangle((x,y,min(15,x+r.choice([0,1,2])),min(15,y+r.choice([0,1,2]))),fill=tint(b,r.choice([-18,-10,-6,5,9,15])))
    if kind in ('basalt','fissure'):
        d.line((0,4,4,4,4,8,9,8,9,13,15,13),fill=tint(b,-26),width=1)
        d.line((0,5,3,5,3,9,8,9),fill=tint(b,15))
        if kind=='fissure':
            d.line((9,0,9,4,12,4,12,9,15,9),fill=(125,56,32),width=2)
            d.line((9,1,9,4,12,4,12,8),fill=(221,108,47))
    elif kind=='ember':
        d.rectangle((0,0,15,2),fill=tint(b,30));d.rectangle((0,13,15,15),fill=tint(b,-36))
        for x,y in [(2,4),(9,6),(5,11)]:d.rectangle((x,y,x+2,y+2),fill=tint(b,28))
    elif kind in ('root','root_face'):
        d.line((0,11,4,8,4,5,7,5,7,2),fill=tint(b,-22),width=2)
        d.line((15,4,12,6,12,10,9,13),fill=tint(b,15),width=2)
    elif kind in ('bone','cloak'):
        d.line((0,14,15,14),fill=tint(b,-23),width=2)
        d.line((2,2,2,11),fill=tint(b,13));d.line((12,4,12,10),fill=tint(b,-14))
        if kind=='bone':d.line((7,0,7,4,9,4),fill=tint(b,-25))
    elif kind=='ghost':
        d.line((2,1,2,8,5,8,5,14),fill=tint(b,22),width=2);d.line((10,3,13,3,13,12),fill=tint(b,-18),width=2)
    if kind in ('boar_face','root_face','frog_face','veil','skull') and face==4:
        dark=(34,29,36) if kind not in ('veil','skull') else (24,29,43)
        eye={'boar_face':(238,165,72),'root_face':(234,115,81),'frog_face':(242,165,66),'veil':(115,222,202),'skull':(177,214,222)}[kind]
        for x in (2,10):
            d.rectangle((x,5,x+3,8),fill=dark)
            d.rectangle((x+1,6,x+3,7),fill=eye)
        if kind=='skull':
            d.rectangle((3,11,12,13),fill=dark)
            for x in (4,7,10):d.rectangle((x,11,x+1,12),fill=(175,165,150))
        if kind=='veil':
            d.rectangle((6,10,9,13),fill=tint(b,-22))
    if kind=='snout' and face==4:
        for x in (3,10):d.rectangle((x,5,x+3,9),fill=tint(b,-35))
    return im
def quadruped(m,skin,dark,x,z,h,width):
    for j,s,k in [(3,1,1),(4,-1,1),(5,1,-1),(6,-1,-1)]:
        m.box((s*x,h*.53,k*z),(width,h*1.06,width+.025),skin,'basalt' if 'bloodroot' not in m.name else 'root',j)
        m.box((s*x,.071,k*z+.035),(width+.035,.142,width+.06),dark,'basalt',j)
def emberback():
    m=Nether('emberback');hide=(99,55,43);rock=(56,43,43);soot=(39,32,37);fire=(194,76,40)
    m.box((0,.747,0),(1.04,.69,1.17),hide,'fissure',1)
    m.box((0,1.085,0),(.86,.175,.96),rock,'basalt',1)
    for x,z in [(-.28,.34),(.29,.16),(-.24,-.18),(.22,-.39)]:
        m.box((x,1.231,z),(.18,.278,.19),fire,'ember',1)
        m.box((x,1.351,z),(.105,.081,.119),(221,137,62),'ember',1)
    m.box((0,.769,.755),(.65,.477,.48),rock,'boar_face',2)
    m.box((0,.57,1.005),(.52,.251,.265),hide,'snout',2)
    for s in (-1,1):m.box((s*.473,.9,.736),(.227,.139,.20),fire,'ember',2)
    quadruped(m,rock,soot,.38,.39,.55,.235)
    m.box((0,.69,-.80),(.233,.246,.60),rock,'basalt',7)
    m.old_facing();return m
def bloodroot():
    m=Nether('bloodroot_fang');skin=(110,47,63);deep=(65,32,48);root=(147,61,73);ivory=(201,174,139)
    m.box((0,.655,0),(.91,.54,1.07),skin,'root',1)
    m.box((0,.77,.369),(.879,.53,.51),root,'root',1)
    m.box((0,.76,.715),(.58,.463,.50),deep,'root_face',2)
    m.box((0,.57,1.039),(.47,.239,.27),skin,'snout',2)
    for s in (-1,1):
        m.box((s*.234,.458,1.13),(.132,.222,.132),ivory,'bone',2)
        m.angle((s*.423,.998,.746),(.139,.39,.118),root,'root',2,-13)
    quadruped(m,skin,deep,.35,.40,.50,.20)
    m.box((0,.645,-.71),(.26,.222,.50),root,'root',7)
    m.old_facing();return m
def phantom():
    m=Nether('azure_phantom');deep=(32,45,67);blue=(46,86,106);mist=(93,154,163);teal=(74,155,155)
    m.box((0,.824,0),(.59,.74,.46),deep,'ghost',1)
    m.box((0,1.234,.06),(.52,.34,.42),blue,'ghost',1)
    m.box((0,1.522,.10),(.48,.475,.42),blue,'veil',2)
    for s,j in [(-1,4),(1,3)]:
        m.box((s*.274,1.48,.04),(.131,.43,.15),mist,'ghost',2)
        m.box((s*.397,1.15,0),(.156,.868,.25),deep,'cloak',j)
        m.box((s*.448,.70,-.015),(.145,.25,.28),mist,'ghost',j)
    m.box((0,.432,-.07),(.358,.61,.34),blue,'ghost',1)
    m.box((0,.21,-.25),(.19,.26,.26),teal,'ghost',7)
    quadruped(m,deep,blue,.22,.21,.43,.12)
    m.old_facing();return m
def wailer():
    m=Nether('echo_wailer');slate=(78,83,99);bone=(191,178,158);dark=(39,40,53);mist=(82,126,157)
    m.box((0,.968,0),(.52,1.02,.46),slate,'cloak',1)
    m.box((0,.57,-.08),(.56,.222,.50),dark,'cloak',1)
    m.box((0,1.582,.07),(.47,.445,.42),bone,'skull',2)
    m.box((0,1.447,.31),(.362,.134,.09),dark,'bone',2)
    for s,j in [(-1,4),(1,3)]:
        m.box((s*.367,1.082,0),(.179,.861,.25),slate,'cloak',j)
        m.box((s*.389,.70,.05),(.13,.20,.18),bone,'bone',j)
    quadruped(m,dark,bone,.18,.12,.55,.15)
    m.box((0,1.19,-.38),(.11,.49,.23),mist,'ghost',7)
    for y in (.87,1.06,1.24):m.box((0,y,.229),(.407,.062,.042),bone,'bone',1)
    m.old_facing();return m
def hopper():
    m=Nether('basalt_hopper');dark=(44,46,52);rock=(75,78,77);fire=(188,71,38);ash=(115,100,88)
    m.box((0,.64,0),(.85,.49,.91),dark,'basalt',1)
    m.box((0,.91,.04),(.73,.31,.73),rock,'fissure',1)
    for x,z in [(-.25,.24),(.26,.12),(-.10,-.26),(.24,-.28)]:
        m.box((x,1.08,z),(.21,.16,.20),fire,'ember',1)
        m.box((x,1.184,z),(.142,.075,.138),(230,148,66),'ember',1)
    m.box((0,.56,.62),(.65,.39,.34),rock,'frog_face',2)
    m.box((0,.46,.84),(.36,.13,.20),dark,'basalt',2)
    quadruped(m,rock,dark,.32,.34,.44,.25)
    m.box((0,.63,-.60),(.28,.26,.37),ash,'basalt',7)
    m.old_facing();return m
if __name__=='__main__':
    for f in (emberback,bloodroot,phantom,wailer,hopper):
        m=f()
        if '--capture' in sys.argv:capture(m.name)
        export(m.name,[(m,m.name+' weathered nether atlas')])
