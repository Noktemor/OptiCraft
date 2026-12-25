#!/usr/bin/env python3
"""Original sheep body and removable fleece. All 16 dye skins share geometry,
the original skeleton, animations and exactly the same non-fleece materials."""
from build_fever_livestock import *
from PIL import Image,ImageDraw
PALETTE=[(203,198,178),(198,119,67),(163,86,166),(112,144,204),(197,177,72),(117,164,66),(204,143,157),(84,83,86),(149,147,139),(62,122,133),(125,82,164),(70,84,166),(119,89,60),(87,113,49),(160,62,62),(49,44,47)]
class Sheep(Livestock):
    def box(self,center,size,color,kind='skin',joint=0):
        offset=len(self.tiles)
        super().box(center,size,color,'hide',joint)
        self.tiles[offset:]=[sheep_art(color,kind,f,3271+73*(offset+f)) for f in range(6)]

def sheep_art(rgb,kind,face,seed):
    im=art(rgb,'hide',face,seed);d=ImageDraw.Draw(im);r=random.Random(seed)
    b=tint(rgb,8 if face==2 else -10 if face==3 else 0)
    if kind=='wool':
        # Small knotted locks with bold pixel grouping, not fine random grain.
        for yy in (2,7,12):
            for xx in range(-2 if yy==7 else 0,16,5):
                x=max(0,min(15,xx+r.choice([0,1])));y=max(0,min(14,yy+r.choice([-1,0,1])))
                d.rectangle((x,y,min(15,x+3),min(15,y+3)),fill=tint(b,r.choice([-17,-12,-7,8,11,17])))
                d.line((x,y,min(15,x+2),y),fill=tint(b,24))
                d.line((min(15,x+3),y+1,min(15,x+3),min(15,y+3)),fill=tint(b,-28))
        if face in (0,1,4,5):d.line((0,15,15,15),fill=tint(b,-25),width=2)
    elif kind=='face':
        if face in (0,1):
            d.rectangle((9,4,13,9),fill=(48,42,44));d.rectangle((10,5,12,8),fill=(178,164,125))
            d.rectangle((10,6,12,7),fill=(39,36,42));d.point((10,5),fill=(224,209,173))
        if face==4:d.rectangle((5,2,10,10),fill=tint(b,12))
    elif kind=='nose' and face==4:
        d.rectangle((4,6,6,7),fill=(76,53,57));d.rectangle((9,6,11,7),fill=(76,53,57))
        d.line((7,8,7,11),fill=(91,68,63));d.line((3,12,12,12),fill=(91,68,63))
    elif kind=='ear' and face==4:
        d.rectangle((2,3,13,11),fill=(116,81,83));d.rectangle((5,5,11,9),fill=(156,111,104))
    elif kind=='hoof':
        d.rectangle((0,10,15,15),fill=tint(b,-22));d.line((7,4,7,15),fill=tint(b,-35),width=2)
    return im

def body():
    m=Sheep('sheep');skin=(123,107,92);face=(106,94,84);nose=(164,141,125);hoof=(72,64,62)
    m.box((0,.737,-.107),(.39,.29,.79),skin,'skin',1)
    m.box((0,.869,.284),(.215,.315,.178),skin,'skin',2)
    m.box((0,.932,.424),(.28,.288,.258),face,'face',2)
    m.box((0,.846,.551),(.218,.106,.064),nose,'nose',2)
    for side in (-1,1):m.box((side*.184,.968,.325),(.112,.095,.135),face,'ear',2)
    for j,x,z in [(3,.148,.138),(4,-.148,.138),(5,.148,-.454),(6,-.148,-.454)]:
        m.box((x,.313,z),(.165,.555,.176),skin,'skin',j);m.box((x,.050,z+.008),(.19,.10,.19),hoof,'hoof',j)
    return m
def wool(rgb):
    m=Sheep('sheep-wool');shadow=tint(rgb,-13)
    m.box((0,.733,-.108),(.566,.423,.917),rgb,'wool',1)
    m.box((0,.898,-.13),(.494,.151,.731),rgb,'wool',1)
    m.box((0,.734,-.49),(.45,.36,.184),shadow,'wool',1)
    m.box((0,.747,.265),(.52,.389,.206),rgb,'wool',1)
    m.box((0,1.053,.389),(.304,.094,.246),rgb,'wool',2)
    m.box((0,1.012,.271),(.297,.12,.195),shadow,'wool',2)
    for j,x,z in [(3,.148,.138),(4,-.148,.138),(5,.148,-.454),(6,-.148,-.454)]:
        m.box((x,.478,z),(.246,.363,.246),shadow,'wool',j)
    return m
if __name__=='__main__':
    if '--capture' in sys.argv:capture('sheep')
    folder=ROOT/'assets/mobs/sheep_fleece';folder.mkdir(exist_ok=True)
    for i,color in enumerate(PALETTE):
        p=ROOT/'assets/mobs/sheep.glb' if i==0 else folder/f'{i}.glb'
        export('sheep',[(body(),'Sheep'),(wool(color),'Sheep_Fur')],p)
