#!/usr/bin/env python3
"""Compare matched OpenGL outputs from cave_depth_smoke (requires Pillow)."""
import sys
from pathlib import Path
from PIL import Image, ImageChops, ImageStat

root = Path(__file__).resolve().parents[2]
begin, end = "// CAVE_DEPTH_BEGIN", "// CAVE_DEPTH_END"
shaders = (
    "shaders/terrain_gpu_fragment.glsl",
    "shaders/terrain_gpu_misc_fragment.glsl",
    "vulkan_shaders/dynamic_light.glsl",
)
snippets = [(root / "assets" / shader).read_text().split(begin)[1].split(end)[0]
            for shader in shaders]
assert snippets[0] == snippets[1] == snippets[2], "GL and Vulkan cave profiles must match"
if len(sys.argv) != 3:
    sys.exit("Usage: cave_depth_compare.py <before-prefix> <after-prefix>")

def frames(stage):
    return [Image.open(f"{stage}{i}.ppm").convert("RGB") for i in range(3)]

before, after = map(frames, sys.argv[1:])
for i, name in [(1, "unlit"), (2, "full skylight")]:
    assert ImageChops.difference(before[i], after[i]).getbbox() is None, name

def blue_minus_red(im):
    red, _, blue = ImageStat.Stat(im).mean
    return blue - red

rear = (315, 210, 740, 376)
near = (60, 505, 1000, 580)
near_diff = ImageChops.difference(before[0].crop(near), after[0].crop(near))
assert max(ImageStat.Stat(near_diff).mean) < 1.0
gain = blue_minus_red(after[0].crop(rear)) - blue_minus_red(before[0].crop(rear))
assert gain > 7.0, gain
print(f"PASS unlit and daylight unchanged; cool shift on distant surfaces {gain:.1f}/255.")
