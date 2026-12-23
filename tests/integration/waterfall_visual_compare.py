#!/usr/bin/env python3
"""Check the face of the falls in captured waterfall_gallery game frames."""
from pathlib import Path
import sys
from PIL import Image, ImageChops, ImageStat

assert len(sys.argv)==3,"usage: waterfall_visual_compare.py BEFORE_DIR AFTER_DIR"
root=Path(__file__).resolve().parents[2]/"assets"
files=["shaders/terrain_gpu_misc_fragment.glsl","vulkan_shaders/voxel_misc.frag"]
profiles=[(root/f).read_text().split("// FALLING_WATER_BEGIN")[1].split("// FALLING_WATER_END")[0] for f in files]
assert profiles[0]==profiles[1]
old,new=map(Path,sys.argv[1:])

def shaft(directory,n):
    im=Image.open(directory/(n+".png")).convert("RGB")
    w,h=im.size
    return im.crop((round(w*550/1280),round(h*12/720),round(w*730/1280),round(h*322/720)))

baseline=shaft(old,"falls")
frame=shaft(new,"falls")
later=shaft(new,"falls_moving")
for im in (baseline,frame,later):
    values=list(im.get_flattened_data() if hasattr(im,'get_flattened_data') else im.getdata())
    for y in range(im.height):
        # This inner strip excludes the sky/cliff and crosses the y=32 join.
        row=values[y*im.width:(y+1)*im.width]
        assert sum(b>r+12 and b>g+4 for r,g,b in row)>.95*im.width, f"gap at row {y}"
delta=ImageStat.Stat(ImageChops.difference(frame,baseline)).mean
motion=ImageStat.Stat(ImageChops.difference(frame,later)).mean
assert max(delta)>6., delta
assert max(motion)>3., motion
print(f"PASS unbroken water column and visible material animation (A/B {max(delta):.1f}, motion {max(motion):.1f}).")
