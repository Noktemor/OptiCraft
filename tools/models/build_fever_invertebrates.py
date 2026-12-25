#!/usr/bin/env python3
"""Original voxel invertebrates and gel creature, restrained dark natural
materials. Shells and legs are rectangular blocks; no beveled surfaces."""
from build_fever_fauna import Model,export as animate,tint
from build_fever_livestock import capture,export as preserve
from build_fever_villagers import write
from PIL import Image,ImageDraw
import random,math,sys
class Creature(Model):
    def box(self,center,size,color,kind='coat',joint=0):
        first=len(self.tiles);super().box(center,size,color,'coat',joint)
        self.tiles[first:]=[surface(color,kind,f,11713+first*31+f*19+sum(map(ord,self.name)))for f in range(6)]
    def splay(self,center,size,color,kind,joint,degrees):
        first=len(self.p);self.box(center,size,color,kind,joint);a=math.radians(degrees);c,s=math.cos(a),math.sin(a)
        for i in range(first,len(self.p)):
            x,y,z=self.p[i];dx=x-center[0];dy=y-center[1];self.p[i]=(center[0]+c*dx-s*dy,center[1]+s*dx+c*dy,z)
            x,y,z=self.n[i];self.n[i]=(c*x-s*y,s*x+c*y,z)
def surface(color,kind,face,seed):
    r=random.Random(seed);b=tint(color,9 if face==2 else -11 if face==3 else 0);im=Image.new('RGBA',(16,16),b+(255,));d=ImageDraw.Draw(im)
    for _ in range(22):
        x,y=r.randrange(15),r.randrange(15);d.rectangle((x,y,min(15,x+r.choice([0,1,2])),min(15,y+r.choice([0,1,2]))),fill=tint(b,r.choice([-13,-8,-4,4,8,13])))
    if kind in ('gel','gel_face'):
        d.rectangle((0,0,15,2),fill=tint(b,19));d.rectangle((0,13,15,15),fill=tint(b,-23))
        for x,y in [(2,5),(12,4),(3,10),(11,11)]:
            d.rectangle((x,y,x+1,y+2),fill=tint(b,20))
        d.polygon([(5,5),(10,5),(12,9),(8,12),(4,10)],fill=tint(b,-20))
        if kind=='gel_face' and face==4:
            for x in (4,10):
                d.rectangle((x,6,x+2,8),fill=(34,65,65));d.point((x+1,7),fill=(138,196,170))
    elif kind in ('cap','gills'):
        if kind=='cap':
            d.rectangle((0,0,15,2),fill=tint(b,11))
            for x,y in [(3,3),(10,2),(7,8),(12,12),(2,11)]:
                d.rectangle((x,y,x+1,y+1),fill=(177,149,97))
            if face!=2:d.rectangle((0,13,15,15),fill=tint(b,-29))
        else:
            for x in (2,6,10,14):d.line((x,0,x,15),fill=tint(b,-22),width=2)
    elif kind=='chitin':
        d.rectangle((0,0,15,2),fill=tint(b,11));d.rectangle((0,13,15,15),fill=tint(b,-23))
        d.line((1,3,1,12),fill=tint(b,13));d.line((14,4,14,11),fill=tint(b,-14))
    elif kind=='scarab':
        d.polygon([(0,0),(8,0),(8,4),(13,4),(13,10),(15,10),(15,15),(0,15)],fill=tint(b,-11))
        d.line((1,1,14,1),fill=tint(b,21));d.line((1,14,14,14),fill=tint(b,-24))
        if face==2:d.line((6,1,7,5,7,11,8,14),fill=(108,114,143),width=2)
    elif kind=='ore':
        d.polygon([(1,0),(6,0),(4,4),(8,4),(8,8),(13,8),(15,13),(11,15),(8,12),(4,12),(4,7),(0,7)],fill=tint(b,-16))
        d.line((1,3,4,4,6,6,8,6,11,9,14,9),fill=(157,123,68))
        d.point((6,5),fill=(213,174,103));d.point((12,8),fill=(192,151,86))
    elif kind=='eyes' and face==4:
        for x in (3,10):
            d.rectangle((x,5,x+3,8),fill=(40,32,34));d.rectangle((x+1,6,x+2,7),fill=(194,147,77))
    elif kind=='amber':
        d.rectangle((2,2,13,4),fill=tint(b,26));d.rectangle((0,13,15,15),fill=tint(b,-22))
        d.line((3,5,3,11),fill=tint(b,14))
    return im
def slime():
    m=Creature('slime');deep=(61,126,115);gel=(94,159,139);pale=(117,177,151)
    m.box((0,.213,0),(.642,.426,.510),deep,'gel_face')
    m.box((0,.491,-.006),(.505,.278,.458),gel,'gel')
    m.box((0,.664,-.006),(.362,.092,.334),pale,'gel')
    m.box((-.255,.151,.195),(.116,.215,.115),gel,'gel')
    m.box((.253,.181,-.198),(.124,.249,.111),gel,'gel')
    return m
def six_legs(m,centers,outer,upper_y,lower_y,upper_color,lower_color,root):
    tracks=[]
    for i,z in enumerate(centers):
        for side in (-1,1):
            j=m.joint(('L' if side<0 else 'R')+str(i),(side*root,upper_y,z))
            m.splay((side*(root+outer*.36),upper_y-.045,z),(outer*.91,.144,.17),upper_color,'chitin',j,-side*12)
            m.splay((side*(root+outer*.79),lower_y*math.cos(math.radians(19))+.0735*math.sin(math.radians(19)),z),(.147,lower_y*2,.16),lower_color,'chitin',j,side*19)
            tracks.append((m.joints[j],0,[0,10 if (i+(side>0))%2 else -10,0,-10 if (i+(side>0))%2 else 10,0]))
    return tracks
def crawler():
    m=Creature('spore_crawler');cap=(130,68,40);rim=(98,48,35);stem=(127,103,76);gill=(87,67,57);foot=(78,53,45)
    m.box((0,.553,-.004),(.83,.39,.66),gill,'gills')
    m.box((0,.733,0),(1.18,.185,.84),stem,'gills')
    m.box((0,.885,0),(1.48,.286,1.02),rim,'cap')
    m.box((0,1.107,0),(1.305,.307,.88),cap,'cap')
    m.box((0,.516,.355),(.477,.245,.193),gill,'eyes')
    head=m.joint('Head',(0,.52,.31))
    m.box((0,.414,.418),(.274,.095,.138),foot,'chitin',head)
    tracks=six_legs(m,[-.28,0,.28],.27,.43,.159,stem,foot,.38)
    m.custom_clips=[('Idle',2.4,[('Head',0,[0,2,0,-2,0])]),('Walk',.64,tracks),('Attack',.51,[('Head',0,[0,-10,-17,-9,0])]+tracks)]
    return m
def scarab():
    m=Creature('rift_scarab');shell=(66,78,96);deep=(40,48,65);rim=(99,103,128);amber=(178,119,48);foot=(49,55,71)
    m.box((0,.535,-.016),(.762,.39,.84),deep,'chitin')
    for side in (-1,1):m.box((side*.205,.760,-.034),(.399,.48,.846),shell,'scarab')
    m.box((0,.885,-.032),(.043,.19,.83),rim,'chitin')
    head=m.joint('Head',(0,.53,.355))
    m.box((0,.534,.425),(.382,.305,.264),deep,'eyes',head)
    m.box((0,.705,.506),(.183,.231,.169),amber,'amber',head)
    for side in (-1,1):m.box((side*.14,.388,.524),(.105,.119,.226),rim,'chitin',head)
    tracks=six_legs(m,[-.288,0,.28],.234,.455,.172,shell,foot,.40)
    m.custom_clips=[('Idle',2.2,[('Head',0,[0,2,0,-2,0])]),('Walk',.72,tracks),('Attack',.52,[('Head',0,[0,-10,-23,0,0])]+tracks)]
    return m
def borer():
    m=Creature('stone_borer');m.joints=['Root','Ore Shell','Jaw.L','Jaw.R','Tripod.A','Tripod.B']
    stone=(98,94,87);deep=(65,59,55);ore=(129,115,83);jaw=(154,127,77)
    m.box((0,.141,-.002),(.455,.18,.428),deep,'chitin',0)
    m.box((0,.244,-.025),(.507,.131,.448),stone,'ore',1)
    m.box((0,.311,-.043),(.411,.044,.365),ore,'ore',1)
    m.box((0,.127,.204),(.283,.154,.137),deep,'eyes',0)
    for side,j in [(-1,2),(1,3)]:m.box((side*.102,.092,.266),(.09,.087,.086),jaw,'chitin',j)
    for i,z in enumerate((-.166,0,.147)):
        for side in (-1,1):
            j=4 if (i+(side>0))%2 else 5
            m.splay((side*.228,.088,z),(.073,.146,.085),deep,'chitin',j,side*16)
            m.box((side*.26,.027,z+.01),(.063,.054,.085),stone,'chitin',j)
    return m
if __name__=='__main__':
    write(slime(),__import__('build_fever_fauna').ROOT/'assets/mobs/slime.glb')
    for m in (crawler(),scarab()):animate(m)
    if '--capture' in sys.argv:capture('stone_borer')
    m=borer();preserve(m.name,[(m,'Weathered ore shell')])
