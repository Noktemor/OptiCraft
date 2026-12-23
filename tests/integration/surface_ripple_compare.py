#!/usr/bin/env python3
"""Validate scene captures for the same lake and camera before/after."""
from pathlib import Path
import sys
from PIL import Image, ImageChops, ImageStat

root=Path(__file__).resolve().parents[2]/"assets"
paths=("shaders/terrain_gpu_misc_fragment.glsl","vulkan_shaders/voxel_misc.frag")
profiles=[(root/f).read_text().split("// SURFACE_RIPPLE_BEGIN")[1].split("// SURFACE_RIPPLE_END")[0] for f in paths]
assert profiles[0]==profiles[1], "water must use the same world-space wave in both backends"
assert len(sys.argv)==3,"usage: surface_ripple_compare.py BASELINE_DIR CURRENT_DIR"
old,new=map(Path,sys.argv[1:])

def region(d,name,box):
    im=Image.open(d/(name+".png")).convert("RGB")
    w,h=im.size
    x0,y0,x1,y1=box
    return im.crop((round(x0*w/1280),round(y0*h/720),round(x1*w/1280),round(y1*h/720)))

def difference(a,b):
    return max(ImageStat.Stat(ImageChops.difference(a,b)).mean)

water=(398,374,860,601)
bank=(117,113,313,184)
before,after,animated=(region(d,n,water) for d,n in [(old,"lake"),(new,"lake"),(new,"lake_moving")])
delta=difference(before,after)
motion=difference(after,animated)
dry=difference(region(old,"lake",bank),region(new,"lake",bank))
assert delta>2.0 and motion>2.0,(delta,motion)
assert dry<4.0,(dry,delta)
print(f"PASS water clearly changes and moves; dry bank unaffected (A/B {delta:.1f}, motion {motion:.1f}, bank {dry:.1f}).")
