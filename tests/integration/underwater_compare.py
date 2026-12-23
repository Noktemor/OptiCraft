#!/usr/bin/env python3
"""Check matched before/after underwater scene captures (Pillow required)."""
from pathlib import Path
import sys
from PIL import Image, ImageChops, ImageStat

root=Path(__file__).resolve().parents[2]/"assets"
files=(
    "shaders/terrain_gpu_fragment.glsl","shaders/terrain_gpu_misc_fragment.glsl",
    "shaders/item_fragment.glsl","shaders/mob_fragment.glsl",
    "vulkan_shaders/dynamic_light.glsl",
)
snippets=[(root/f).read_text().split("// WATER_OPTICS_BEGIN")[1].split("// WATER_OPTICS_END")[0] for f in files]
assert all(s==snippets[0] for s in snippets), "OpenGL and Vulkan must use one curve"
assert len(sys.argv)==3, "usage: underwater_compare.py RETAINED_STAGE_67 CAPTURE_STAGE_68"
old,new=map(Path,sys.argv[1:])

def region(folder,name,box):
    im=Image.open(folder/(name+".png")).convert("RGB")
    w,h=im.size
    x0,y0,x1,y1=box
    return im.crop((round(x0*w/1280),round(y0*h/720),round(x1*w/1280),round(y1*h/720)))

near=(480,425,800,607)
far=(435,135,846,275)
a,b=(ImageStat.Stat(region(d,"submerged",far)) for d in (old,new))
assert sum(b.stddev)<.62*sum(a.stddev),(a.stddev,b.stddev)
a,b=(ImageStat.Stat(region(d,"submerged",near)) for d in (old,new))
assert sum(b.stddev)>.66*sum(a.stddev),(a.stddev,b.stddev)
for name,limit in [("above",3.),("resubmerged",3.)]:
    box=(460,290,850,610)
    x=region(old if name=="above" else new,"above" if name=="above" else "submerged",box)
    y=region(new,name,box)
    dx=max(abs(u-v) for u,v in zip(ImageStat.Stat(x).mean,ImageStat.Stat(y).mean))
    assert dx<limit,(name,dx)
print("PASS nearby texture contrast retained, distant ruin fades, and resurfacing/re-entry restore the right medium.")
