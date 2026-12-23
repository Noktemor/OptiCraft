#!/usr/bin/env python3
"""Check cloud mask wrapping and matched OpenGL frames from the sky smoke."""
from pathlib import Path
from statistics import mean
import re
import sys
from PIL import Image,ImageChops

root=Path(__file__).resolve().parents[2]
def cloud_code(path):
    s=(root/path).read_text()
    return re.search(r"// LAYERED_CLOUDS_BEGIN.*?// LAYERED_CLOUDS_END",s,re.S)[0]
assert cloud_code("assets/shaders/sky_object_fragment.glsl")==cloud_code("assets/vulkan_shaders/sky.frag")
print("PASS GL and Vulkan use the same two-layer weather and light model.")
def section(path, name):
    code = (root / path).read_text()
    return re.search(rf"// {name}_BEGIN.*?// {name}_END", code, re.S)[0]

solid = ("assets/shaders/terrain_gpu_fragment.glsl", "assets/vulkan_shaders/voxel_textured.frag")
sky = ("assets/shaders/sky_object_fragment.glsl", "assets/vulkan_shaders/sky.frag")
assert len({section(path, "CLOUD_LOWER_FIELD") for path in (*solid, *sky)}) == 1
assert len({section(path, "CLOUD_SHADOW") for path in solid}) == 1
assert "lowCloudUv(worldXZ,sun.xz/sun.y,time)" in section(solid[0], "CLOUD_SHADOW")
assert "sky<=.85" in section(solid[0], "CLOUD_SHADOW")
assert "sun.y<=.13" in section(solid[0], "CLOUD_SHADOW")
print("PASS terrain uses the sky's lower cloud field in both backends, with identical day/exposure gates.")


def seam(mask):
    mask=mask.getchannel("A")
    w,h=mask.size
    return float(mean(abs(mask.getpixel((0,y))-mask.getpixel((w-1,y))) for y in range(h))),float(
      mean(abs(mask.getpixel((x,0))-mask.getpixel((x,h-1))) for x in range(w)))
original=seam(Image.open(root/"assets/sky/clouds.png"))
new=seam(Image.open(root/"assets/sky/cloud_density.png"))
assert all(edge<10 and prev>5*edge for prev,edge in zip(original,new))
print(f"PASS wrapping edge deltas (0–255): {original} -> {new}.")

def pixels(image):
    return image.get_flattened_data() if hasattr(image,"get_flattened_data") else image.getdata()
def fraction(a,b,k):
    d=ImageChops.difference(a,b)
    return mean(max(c)>k for c in pixels(d))
def max_cut(image):
    left=image.crop((330,175,500,340))
    right=image.crop((331,175,501,340))
    diff=ImageChops.difference(left,right)
    return max(sum(max(diff.getpixel((x,y)))>8 for y in range(diff.height)) for x in range(diff.width))
if len(sys.argv)==3:
    before,after=[[Image.open(f"{prefix}{n}.ppm").convert("RGB") for n in range(6)] for prefix in sys.argv[1:]]
    assert max_cut(before[2])>=20 and max_cut(after[2])<4
    assert fraction(before[5],after[5],0)==0
    coverage=[fraction(after[i],after[5],8) for i in range(3)]
    assert .15<coverage[0]<coverage[1]<coverage[2]
    assert fraction(after[0],after[4],7)>.20
    print(f"PASS captured seam removed; clear/overcast/rain coverage {coverage}; wind moves the layers.")
