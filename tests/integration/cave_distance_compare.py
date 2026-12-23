#!/usr/bin/env python3
"""Compare stage 66, current, and pre-fog GL frames from cave_distance_smoke."""
from pathlib import Path
import sys
from PIL import Image, ImageChops, ImageStat

assert len(sys.argv) == 4, "usage: cave_distance_compare.py PREFIX_66 PREFIX_CURRENT PREFIX_NO_FOG"
root = Path(__file__).resolve().parents[2] / "assets"
paths = ("shaders/terrain_gpu_fragment.glsl", "shaders/terrain_gpu_misc_fragment.glsl",
         "vulkan_shaders/dynamic_light.glsl")
profiles = [(root / path).read_text().split("// CAVE_DEPTH_BEGIN")[1].split("// CAVE_DEPTH_END")[0]
            for path in paths]
assert profiles[0] == profiles[1] == profiles[2]
assert "range<=28.0" in profiles[0] and "smoothstep(28.0,70.0,range)" in profiles[0]

def frames(prefix):
    return [Image.open(f"{prefix}{i}.ppm").convert("RGB") for i in range(3)]

old, cur, clear = map(frames, sys.argv[1:])

def diff(a, b, box=None):
    if box:
        a, b = a.crop(box), b.crop(box)
    return ImageChops.difference(a, b)

for j in (1, 2):
    assert diff(cur[j], clear[j]).getbbox() is None, j

near = (700, 355, 845, 397)
far = (516, 300, 634, 342)
assert diff(cur[0], clear[0], near).getbbox() is None, "near surface must not receive fog"
assert max(ImageStat.Stat(diff(old[0], clear[0], near)).mean)>2.0, "old fog was visible here"
def coolness(im):
    r, _, b = ImageStat.Stat(im.crop(far)).mean
    return b-r
gain=coolness(cur[0])-coolness(clear[0])
assert gain>8.0, gain
print(f"PASS near, unlit and full-skylight controls unchanged; distant cool shift {gain:.1f}/255.")
