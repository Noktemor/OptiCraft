#!/usr/bin/env python3
"""Three native voxel animals: cavern bat, crested whistler and sporeback.
All original rigs/animation clips are retained; textures are directional."""
from build_fever_fauna import Model,tint
from build_fever_livestock import capture,export
from PIL import Image,ImageDraw
import sys,random
class Fauna(Model):
    def box(self,center,size,color,kind='coat',joint=0):
        offset=len(self.tiles);super().box(center,size,color,'coat',joint)
        self.tiles[offset:]=[surface(color,kind,f,1277+offset*31+f*19+sum(map(ord,self.name)))for f in range(6)]
    def old_facing(self):
        self.p=[(-x,y,-z)for x,y,z in self.p];self.n=[(-x,y,-z)for x,y,z in self.n]

def surface(color,kind,face,seed):
    r=random.Random(seed);b=tint(color,8 if face==2 else -10 if face==3 else 0)
    im=Image.new('RGBA',(16,16),b+(255,));d=ImageDraw.Draw(im)
    for _ in range(17):
        x,y=r.randrange(14),r.randrange(14);d.rectangle((x,y,min(15,x+r.choice([0,1,2])),min(15,y+r.choice([0,1,2]))),fill=tint(b,r.choice([-11,-7,-4,4,7,11])))
    if kind=='membrane' and face in (2,3):
        d.polygon([(0,0),(15,0),(11,5),(9,7),(8,15),(3,15),(4,9),(3,5)],fill=tint(b,-9))
        for y in (4,9,14):
            d.line((1,2,7,y,15,min(15,y+2)),fill=tint(b,-22),width=1)
        d.line((0,1,15,1),fill=tint(b,16),width=2)
    elif kind=='bat_face' and face==4:
        for x in (3,10):
            d.rectangle((x,6,x+2,8),fill=(31,23,27));d.point((x+1,6),fill=(199,166,119))
        d.rectangle((6,11,9,12),fill=(71,48,50))
    elif kind=='bat_nose' and face==4:
        d.rectangle((6,5,9,8),fill=(54,34,38));d.line((5,11,10,11),fill=(76,47,48))
    elif kind=='ear' and face==4:
        d.rectangle((3,2,12,13),fill=(117,72,74));d.rectangle((5,4,10,11),fill=(152,103,93))
    elif kind=='feather':
        for yy in (4,8,12):
            d.line((0,yy,4,yy+1,10,yy+1,15,yy),fill=tint(b,-15),width=2)
            d.line((2,yy-1,10,yy),fill=tint(b,13))
    elif kind=='bird_face':
        if face in (0,1):
            d.rectangle((10,5,13,8),fill=(35,33,36));d.rectangle((11,6,12,7),fill=(150,133,91));d.point((11,5),fill=(195,174,134))
        elif face==4:d.rectangle((4,8,11,12),fill=tint(b,-13))
    elif kind=='beak':
        if face in (0,1,4):d.line((0,10,15,10),fill=tint(b,-32),width=2)
    elif kind in ('moss','spore_cap'):
        for xx,yy,w,h in [(0,2,4,2),(6,5,3,2),(11,1,3,4),(1,10,3,3),(10,12,5,3)]:
            d.rectangle((xx,yy,min(15,xx+w),min(15,yy+h)),fill=tint(b,r.choice([-22,-12,11,21])))
        if kind=='spore_cap' and face==2:
            d.rectangle((2,2,13,3),fill=tint(b,15));d.rectangle((3,12,12,13),fill=tint(b,15))
            for x,y in [(4,5),(10,5),(8,9),(5,11)]:d.rectangle((x,y,x+1,y+1),fill=(190,158,105))
        if kind=='spore_cap' and face==3:
            for x in range(1,16,3):d.line((x,0,x,15),fill=tint(b,-20),width=1)
    elif kind=='spore_face' and face==4:
        for x in (3,10):
            d.rectangle((x,5,x+2,8),fill=(54,59,45));d.point((x+1,6),fill=(191,175,119))
    elif kind=='spore_muzzle' and face==4:
        for x in (4,10):d.rectangle((x,5,x+2,7),fill=(76,55,52))
        d.line((3,11,12,11),fill=tint(b,-25))
    return im

def bat():
    m=Fauna('bat');m.joints=['Root','Wing.L','Wing.R'];coat=(68,47,49);wing=(68,47,57);dark=(41,32,44);pale=(126,83,75)
    m.box((0,.164,-.014),(.202,.237,.207),coat)
    m.box((0,.326,.037),(.251,.177,.198),coat,'bat_face')
    m.box((0,.268,.132),(.078,.055,.058),pale,'bat_nose')
    for side,j in [(-1,1),(1,2)]:
        m.box((side*.088,.450,.05),(.060,.110,.071),dark,'ear')
        m.box((side*.063,.028,-.01),(.04,.056,.063),dark)
        m.box((side*.179,.258,-.046),(.18,.032,.287),wing,'membrane',j)
        m.box((side*.337,.258,-.064),(.137,.028,.18),wing,'membrane',j)
        m.box((side*.431,.259,-.057),(.058,.024,.052),wing,'membrane',j)
        m.box((side*.184,.282,.079),(.181,.016,.036),(99,65,65),'membrane',j)
        m.box((side*.338,.279,.017),(.135,.014,.025),(99,65,65),'membrane',j)
    return m

def whistler():
    m=Fauna('crested_whistler');m.joints=['root','spine','head','front_left','front_right','back_left','back_right','tail']
    plum=(65,105,103);deep=(47,73,86);pale=(126,147,130);crest=(160,117,62);beak=(152,101,62)
    m.box((0,.294,-.025),(.315,.306,.317),plum,'feather',1)
    m.box((0,.271,.116),(.248,.223,.09),pale,'feather',1)
    m.box((0,.465,.170),(.234,.237,.223),plum,'bird_face',2)
    m.box((0,.431,.309),(.115,.094,.099),beak,'beak',2)
    m.box((0,.584,.107),(.11,.075,.133),crest,'feather',2)
    m.box((0,.625,.078),(.09,.063,.078),(193,148,82),'feather',2)
    for side,j,k in [(-1,4,6),(1,3,5)]:
        m.box((side*.182,.326,-.018),(.065,.186,.259),deep,'feather',j)
        m.box((side*.195,.260,-.069),(.041,.107,.234),plum,'feather',j)
        m.box((side*.075,.071,.036),(.066,.14,.073),beak,'coat',k)
        m.box((side*.075,.021,.064),(.10,.042,.102),beak,'coat',k)
    m.box((0,.232,-.328),(.148,.075,.282),deep,'feather',7)
    m.box((0,.219,-.432),(.102,.052,.078),plum,'feather',7)
    m.old_facing();return m

def sporeback():
    m=Fauna('sporeback');m.joints=['Ground','Snout','Front.L','Front.R','Hind.L','Hind.R','Tail']
    hide=(90,101,74);dark=(64,74,59);pale=(142,124,106);cap=(118,72,48);cap2=(144,98,59);stem=(155,141,107)
    m.box((0,.422,-.057),(.681,.363,.838),hide,'moss')
    m.box((0,.599,-.05),(.628,.142,.695),dark,'moss')
    m.box((0,.474,.376),(.444,.293,.321),hide,'spore_face',1)
    m.box((0,.393,.567),(.311,.137,.20),pale,'spore_muzzle',1)
    for side in (-1,1):m.box((side*.218,.595,.336),(.089,.132,.116),dark,'ear',1)
    for x,z,j in [(-.23,.22,2),(.23,.22,3),(-.23,-.29,4),(.23,-.29,5)]:
        m.box((x,.176,z),(.203,.352,.212),hide,'moss',j)
        m.box((x,.036,z+.008),(.206,.072,.211),dark,'coat',j)
    m.box((0,.416,-.513),(.079,.087,.132),hide,'moss',6)
    # Three asymmetrical shelf fungi (stems, thick caps, pale granular pores).
    for x,z,h,size in [(-.154,-.23,.18,.20),(.164,-.073,.13,.172),(-.012,.21,.092,.145)]:
        y=.670
        m.box((x,y+h*.28,z),(.061,h*.56,.066),stem,'coat')
        m.box((x,y+h*.72,z),(size,.064,size*.92),cap,'spore_cap')
        m.box((x,y+h*.72+.041,z),(size*.79,.047,size*.72),cap2,'spore_cap')
    return m

if __name__=='__main__':
    for factory in (bat,whistler,sporeback):
        m=factory()
        if '--capture' in sys.argv:capture(m.name)
        export(m.name,[(m,m.name+' original pixel materials')])
