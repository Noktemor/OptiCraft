#!/usr/bin/env python3
"""Verify close baseline and upgraded frames from cave_chroma_smoke close."""
import sys
from pathlib import Path
from statistics import mean
from PIL import Image,ImageChops

def read(prefix,i):
    return Image.open(f"{prefix}{i}.ppm").convert("RGB")
def samples(image):
    return image.get_flattened_data() if hasattr(image,"get_flattened_data") else image.getdata()

before,after=sys.argv[1:3]
for i,label in [(1,"unlit cave"),(2,"full skylight")]:
    a,b=[read(prefix,i) for prefix in (before,after)]
    assert ImageChops.difference(a,b).getbbox() is None
    print(f"PASS {label}: unchanged pixel for pixel.")

a,b=[read(prefix,0) for prefix in (before,after)]
assert a.size==b.size==(1056,600)
core,distant=[],[]
for old,new in zip(samples(a),samples(b)):
    level=sum(old)/3
    delta=sum(new)/3-level
    if 43<=level<90:core.append(delta)
    if level<8:distant.append(abs(delta))
assert len(core)>300 and len(distant)>300
assert mean(core)>15 and sum(x>12 for x in core)/len(core)>.5
assert mean(distant)<1.5
print(f"PASS bright stone: +{mean(core):.2f}/255; darkest pixels: abs mean {mean(distant):.2f}/255.")
