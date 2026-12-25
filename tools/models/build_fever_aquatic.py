#!/usr/bin/env python3
"""Fever Dream fauna: wet shoals, faded pigment and the weight of still water."""
from build_fever_fauna import Model, export

def build(name):
    m=Model(name)
    if name=='fish':
        skin=(143,165,161);belly=(196,191,165);dorsal=(76,99,108);rust=(151,111,99)
        tail=m.joint('Tail',(0,.183,-.18));head=m.joint('Head',(0,.17,.12))
        m.box((0,.174,-.015),(.25,.223,.322),skin,'scale')
        m.box((0,.084,.005),(.176,.065,.28),belly,'water_hide')
        m.box((0,.178,.184),(.205,.166,.154),skin,'fish_face',head)
        m.box((0,.14,.25),(.13,.058,.04),belly,'fish_mouth',head)
        m.box((0,.184,-.237),(.118,.135,.128),dorsal,'scale',tail)
        m.box((0,.182,-.315),(.062,.245,.110),rust,'gill',tail)
        m.box((0,.309,-.042),(.060,.08,.15),dorsal,'gill')
        fins=[]
        for side in (-1,1):
            j=m.joint('FinL' if side<0 else 'FinR',(side*.09,.13,.04));fins.append(j)
            m.box((side*.118,.125,.018),(.038,.091,.122),dorsal,'gill',j)
        m.custom_clips=[('Swim',.56,[('Tail',1,[0,15,0,-15,0]),('FinL',1,[0,-11,0,11,0]),('FinR',1,[0,11,0,-11,0])]),('Idle',1.4,[('Tail',1,[0,7,0,-7,0])])]
    elif name=='dolphin':
        skin=(112,137,151);deep=(70,87,111);pale=(186,188,169);fin=(88,111,139)
        head=m.joint('Head',(0,.34,.26));tail=m.joint('Tail',(0,.31,-.34))
        m.box((0,.353,-.017),(.42,.36,.69),skin,'water_hide')
        m.box((-.015,.218,.03),(.28,.101,.61),pale,'water_hide')
        m.box((0,.355,.416),(.34,.28,.30),skin,'dolphin_face',head)
        m.box((0,.297,.645),(.20,.136,.26),deep,'fish_mouth',head)
        m.box((0,.575,-.065),(.102,.10,.227),deep,'gill')
        m.box((0,.31,-.445),(.253,.22,.25),skin,'scale',tail)
        m.box((0,.303,-.64),(.139,.13,.214),fin,'gill',tail)
        for side in (-1,1):
            m.box((side*.215,.305,-.778),(.43,.081,.165),deep,'gill',tail)
            j=m.joint('FinL' if side<0 else 'FinR',(side*.17,.29,.15))
            m.box((side*.307,.263,.064),(.28,.108,.23),fin,'gill',j)
        m.custom_clips=[('Swim',.75,[('Tail',0,[0,10,0,-10,0]),('FinL',2,[0,7,0,-7,0]),('FinR',2,[0,-7,0,7,0]),('Head',0,[0,2,0,-2,0])]),('Idle',2,[('Tail',0,[0,5,0,-5,0])])]
    elif name=='turtle':
        body=(105,125,102);rim=(76,91,75);shell=(132,131,96);cap=(151,145,104);pale=(167,165,127)
        head=m.joint('Head',(0,.20,.24));m.box((0,.193,-.025),(.62,.22,.62),body,'water_hide')
        m.box((0,.259,-.024),(.74,.207,.73),rim,'shell')
        m.box((0,.348,-.024),(.61,.134,.61),shell,'shell')
        m.box((0,.403,-.024),(.39,.035,.36),cap,'shell')
        m.box((0,.200,.352),(.204,.162,.219),pale,'turtle_face',head)
        m.box((0,.16,.447),(.152,.071,.048),body,'muzzle',head)
        tracks=[]
        for x,z,tag in [(-.355,.192,'FinFL'),(.355,.192,'FinFR'),(-.355,-.235,'FinBL'),(.355,-.235,'FinBR')]:
            j=m.joint(tag,(x*.78,.12,z));m.box((x,.104,z),(.24,.108,.214),rim,'gill',j)
            tracks.append((tag,1,[0,17 if x<0 else -17,0,-17 if x<0 else 17,0]))
        m.box((0,.115,-.428),(.11,.077,.09),body,'water_hide')
        m.custom_clips=[('Swim',1.25,tracks+[('Head',0,[0,4,0,-4,0])]),('Idle',2.4,[('Head',0,[0,2,0,-2,0])])]
    elif name=='axolotl':
        skin=(181,154,159);pale=(208,189,175);gill=(115,77,105);tip=(179,121,142);shadow=(130,116,143)
        head=m.joint('Head',(0,.172,.15));tail=m.joint('Tail',(0,.17,-.18))
        m.box((0,.176,-.01),(.287,.192,.46),skin,'water_hide')
        m.box((0,.091,.012),(.22,.073,.41),pale,'water_hide')
        m.box((0,.181,.258),(.31,.199,.29),skin,'axolotl_face',head)
        m.box((0,.125,.387),(.22,.073,.125),pale,'fish_mouth',head)
        m.box((0,.172,-.273),(.183,.158,.212),shadow,'scale',tail)
        m.box((0,.178,-.419),(.076,.23,.152),gill,'gill',tail)
        tracks=[]
        for side in (-1,1):
            j=m.joint('GillL' if side<0 else 'GillR',(side*.14,.24,.22))
            m.box((side*.198,.258,.253),(.112,.074,.078),gill,'gill',j)
            m.box((side*.255,.292,.211),(.095,.078,.075),tip,'gill',j)
            m.box((side*.246,.217,.162),(.113,.078,.073),shadow,'gill',j)
            tracks.append(('GillL' if side<0 else 'GillR',2,[0,6 if side<0 else -6,0,-6 if side<0 else 6,0]))
            for z,k in [( .122,'FL'),(-.166,'BL')]:
                j=m.joint(k if side<0 else k.replace('L','R'),(side*.11,.12,z))
                m.box((side*.164,.075,z),(.13,.077,.095),skin,'water_hide',j)
                m.box((side*.218,.057,z+.023),(.06,.053,.081),pale,'water_hide',j)
        m.custom_clips=[('Swim',.8,[('Tail',1,[0,18,0,-18,0])]+tracks),('Idle',2.0,tracks)]
    else:
        skin=(111,127,149);pale=(170,176,165);dark=(63,74,96);tent=(91,100,124);sucker=(151,137,144)
        head=m.joint('Head',(0,.61,0));m.box((0,.754,0),(.55,.318,.53),skin,'canopy',head)
        m.box((0,.891,0),(.41,.091,.40),pale,'water_hide',head)
        m.box((0,.48,0),(.48,.12,.47),dark,'tentacle',head)
        m.box((0,.586,0),(.556,.152,.53),skin,'squid_face',head)
        tracks=[]
        for i,(x,z) in enumerate([(-.21,-.16),(-.21,.16),(.21,-.16),(.21,.16),(-.16,.0),(.16,.0),(0,.21),(0,-.21)]):
            j=m.joint('Tentacle'+str(i),(x,.43,z))
            m.box((x,.263,z),(.094,.32,.091),tent,'tentacle',j)
            shift=.045 if x>0 else -.045 if x<0 else 0
            m.box((x+shift,.083,z),(.075,.166,.076),sucker,'tentacle',j)
            tracks.append(('Tentacle'+str(i),0 if i%2 else 2,[0,8 if i%2 else -8,0,-8 if i%2 else 8,0]))
        m.custom_clips=[('Swim',1.2,tracks),('Idle',2.4,tracks)]
    return m
if __name__=='__main__':
    for n in ['fish','dolphin','turtle','axolotl','squid']:export(build(n))
