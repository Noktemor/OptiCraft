#!/usr/bin/env python3
"""Canonical seated villager silhouettes using the same original atlas."""
from build_fever_villagers import ROOT,PROF,model,seated,write
from build_fever_cursed import duskbound,seat
for profession in PROF:
    m=model(profession);write(seated(m),ROOT/'assets/mobs'/(m.name+'_seated.glb'))
d=duskbound();write(seat(d,.676,.44,-78),ROOT/'assets/mobs/villager_duskbound_seated.glb')
