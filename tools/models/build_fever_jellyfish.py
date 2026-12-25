#!/usr/bin/env python3
"""Three distinct jellyfish silhouettes for OptiCraft's weathered dark fairy tale."""
from build_fever_fauna import Model, export
def build(name):
    m=Model(name)
    if name=='jellyfish':
        # Small, pale smoky-lilac bell. Scaling keeps the original .72 x .85 x .72 envelope.
        pale=(191,178,184);outer=(151,137,159);rim=(104,88,124);core=(82,72,101);tendril=(142,127,151);end=(179,164,166)
        cap=m.joint('Head',(0,.68,0))
        m.box((0,.76,0),(.56,.17,.56),pale,'bell_vein',cap)
        m.box((0,.665,0),(.72,.19,.72),outer,'bell',cap)
        m.box((0,.535,0),(.63,.09,.63),rim,'bell_vein')
        m.box((0,.478,0),(.33,.10,.33),core,'bell')
        legs=[(-.22,-.2),(-.22,.2),(.22,-.2),(.22,.2),(-.2,0),(.2,0),(0,-.2),(0,.2)]
        tracks=[]
        for i,(x,z) in enumerate(legs):
            j=m.joint('Tentacle'+str(i),(x,.48,z));bend=.027 if i%2 else -.023
            lower=.0 if i<4 else .10
            m.box((x,(.48+lower+.15)/2,z),(.065,.48-lower-.15,.065),tendril,'tentacle',j)
            m.box((x+bend,lower+.074,z),(.048,.148,.048),end,'tentacle',j)
            tracks.append(('Tentacle'+str(i),0 if i%2 else 2,[0,5 if i%2 else -5,0,-5 if i%2 else 5,0]))
    elif name=='giant_jellyfish':
        # Ancient heavy bell, veined pale surface and dark internal core.
        pale=(177,187,179);outer=(124,153,162);rim=(83,102,130);core=(64,64,84);tendril=(122,137,159);end=(161,148,163)
        cap=m.joint('Head',(0,1.56,0))
        m.box((0,1.87,0),(1.43,.26,1.43),pale,'bell_vein',cap)
        m.box((0,1.64,0),(2.0,.28,2.0),outer,'bell',cap)
        m.box((0,1.31,0),(1.76,.38,1.76),rim,'bell')
        m.box((0,1.07,0),(1.06,.24,1.06),core,'bell_vein')
        for x,z,w,dep in [(-.73,0,.28,1.35),(.73,0,.28,1.35),(0,-.73,1.35,.28),(0,.73,1.35,.28)]:
            m.box((x,1.12,z),(w,.22,dep),outer,'bell_vein')
        for x,z in [(-.65,-.65),(-.65,.65),(.65,-.65),(.65,.65)]:
            m.box((x,1.52,z),(.19,.13,.19),pale,'bell_vein',cap)
        tracks=[]
        for i,(x,z) in enumerate([(-.66,-.66),(-.66,.66),(.66,-.66),(.66,.66),(-.72,0),(.72,0),(0,-.72),(0,.72)]):
            j=m.joint('Tentacle'+str(i),(x,1.29,z));bend=.09 if i%2 else -.07
            lower=0.0 if i<4 else .26
            # Deep bell carries four long arms and four shorter, heavier arms.
            m.box((x,(1.29+lower+.50)/2,z),(.22 if i>=4 else .18,1.29-lower-.50,.22 if i>=4 else .18),tendril,'tentacle',j)
            m.box((x+bend,lower+.25,z),(.16 if i>=4 else .126,.50,.16 if i>=4 else .126),end,'tentacle',j)
            tracks.append(('Tentacle'+str(i),0 if i%2 else 2,[0,7 if i%2 else -7,0,-7 if i%2 else 7,0]))
    else:
        # Floating carrier: its original 3-block-high, flat cargo deck is retained.
        pale=(153,173,117);outer=(102,139,104);rim=(71,99,79);core=(59,69,65);tendril=(113,138,109);end=(150,155,112)
        cap=m.joint('Head',(0,2.45,0))
        m.box((0,2.84,0),(2.18,.32,2.18),pale,'bell_vein',cap)
        m.box((0,2.54,0),(3.0,.35,3.0),outer,'bell_face',cap)
        m.box((0,2.20,0),(2.82,.33,2.82),rim,'bell')
        m.box((0,1.89,0),(1.60,.35,1.60),core,'bell_vein')
        for x,z in [(-.94,-.94),(-.94,.94),(.94,-.94),(.94,.94)]:
            m.box((x,1.94,z),(.41,.29,.41),outer,'bell_vein')
        for x,z in [(-.98,-.98),(-.98,.98),(.98,-.98),(.98,.98)]:
            m.box((x,2.73,z),(.21,.10,.24),rim,'shell',cap)
        tracks=[]
        for i,(x,z) in enumerate([(-1.03,-1.03),(-1.03,1.03),(1.03,-1.03),(1.03,1.03),(-1.08,0),(1.08,0),(0,-1.08),(0,1.08)]):
            j=m.joint('Tentacle'+str(i),(x,2.13,z));bend=.12 if i%2 else -.12
            m.box((x,1.43,z),(.27,1.37,.27),tendril,'tentacle',j)
            m.box((x+bend,.37,z),(.19,.74,.19),end,'tentacle',j)
            tracks.append(('Tentacle'+str(i),0 if i%2 else 2,[0,5 if i%2 else -5,0,-5 if i%2 else 5,0]))
        m.custom_clips=[('Float',2.5,tracks),('Idle',3.8,tracks)]
        return m
    # Tiny motion only; physics owns position, and the shell never scales the hitbox.
    tracks.append(('Head',2,[0,1.5,0,-1.5,0]))
    m.custom_clips=[('Swim',1.45 if name=='jellyfish' else 2.4,tracks),('Idle',3.5,tracks)]
    return m
if __name__=='__main__':
    for n in ['jellyfish','giant_jellyfish','slime_jellyfish']:export(build(n))
