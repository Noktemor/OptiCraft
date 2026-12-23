#!/usr/bin/env python3
"""Check the matching shader functions and frames from cave_chroma_smoke."""
import re
import sys
from pathlib import Path
from statistics import mean
from PIL import Image,ImageChops

root=Path(__file__).resolve().parents[2]
shader_files=[
    "assets/shaders/terrain_gpu_fragment.glsl",
    "assets/shaders/terrain_gpu_misc_fragment.glsl",
    "assets/shaders/item_fragment.glsl",
    "assets/shaders/mob_fragment.glsl",
    "assets/vulkan_shaders/local_light_chroma.glsl",
]
def read(relative):
    return (root/relative).read_text()
pieces=[re.search(r"// LOCAL_LIGHT_CHROMA_BEGIN.*?// LOCAL_LIGHT_CHROMA_END",read(f),re.S)[0] for f in shader_files]
assert len(set(pieces))==1
for f in ["dynamic_light.glsl","object_light.glsl"]:
    assert '#include "local_light_chroma.glsl"' in read("assets/vulkan_shaders/"+f)
print("PASS same block-light palette on terrain and objects in both backends.")

def pixels(im):
    return im.get_flattened_data() if hasattr(im,"get_flattened_data") else im.getdata()
if len(sys.argv)==3:
    lit,unlit,full=(
        [Image.open(f"{prefix}{i}.ppm").convert("RGB") for prefix in sys.argv[1:]] for i in range(3)
    )
    assert ImageChops.difference(*unlit).getbbox() is None
    assert ImageChops.difference(*full).getbbox() is None
    print("PASS zero-light and full-skylight frames unchanged pixel for pixel.")
    fringe,core=[],[]
    for a,b in zip(pixels(lit[0]),pixels(lit[1])):
        old=(sum(a)/3)
        delta=(b[0]-b[2])-(a[0]-a[2])
        if 12<=old<30:fringe.append(delta)
        if 50<=old<100:core.append(delta)
    assert len(fringe)>1000 and len(core)>100
    assert mean(fringe)<-3 and mean(core)>4
    print(f"PASS light pools warmer at the core ({mean(core):+.2f}) and less orange at the edge ({mean(fringe):+.2f}).")
