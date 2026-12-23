#!/usr/bin/env python3
"""Compare deterministic OpenGL frames from moon_aureole_smoke."""
from pathlib import Path
import sys
from PIL import Image, ImageChops, ImageStat

assert len(sys.argv)==3,"usage: moon_aureole_compare.py BEFORE_PREFIX AFTER_PREFIX"
root=Path(__file__).resolve().parents[2]/"assets"
paths=("shaders/sky_object_fragment.glsl","vulkan_shaders/sky.frag")
blocks=[(root/f).read_text().split("// LUNAR_AUREOLE_BEGIN")[1].split("// LUNAR_AUREOLE_END")[0] for f in paths]
assert blocks[0]==blocks[1],"GL and Vulkan lunar envelopes differ"

def frames(prefix):
    return [Image.open(f"{prefix}{i}.ppm").convert("RGB") for i in range(4)]

before,after=map(frames,sys.argv[1:])
for i in (1,2):
    assert ImageChops.difference(before[i],after[i]).getbbox() is None, f"unwanted aura in control {i}"
outer=(32,35,155,155)
assert ImageChops.difference(before[0].crop(outer),after[0].crop(outer)).getbbox() is None
moon=(566,247)
ring=[(x,y) for y in range(130,370) for x in range(420,690)
      if 39**2 < (x-moon[0])**2+(y-moon[1])**2 < 108**2]
def shift(i):
    return sum(after[i].getpixel(p)[2]-before[i].getpixel(p)[2] for p in ring)/len(ring)
clear,storm=shift(0),shift(3)
assert clear>20.0 and 0.0<=storm<.4*clear,(clear,storm)
print(f"PASS day, new moon and remote sky unchanged. Blue lift around the moon: clear {clear:.1f}, rain {storm:.1f}.")
