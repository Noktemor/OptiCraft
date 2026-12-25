#!/usr/bin/env python3
"""Canonical cleric appearance and matching seated asset."""
from build_fever_villagers import ROOT,model,seated,write
m=model('cleric');p=ROOT/'assets/mobs'/f'{m.name}.glb'
write(m,p);write(seated(m),p.with_stem(p.stem+'_seated'))
