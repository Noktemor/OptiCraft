#!/usr/bin/env python3
"""Check shared shader code and paired renders from water_sun_glint_smoke."""
import re
import sys
from pathlib import Path
from PIL import Image, ImageChops

root=Path(__file__).resolve().parents[2]
def fragment(path):
    text=(root/path).read_text()
    return re.search(r"// WATER_SUN_GLINT_BEGIN.*?// WATER_SUN_GLINT_END",text,re.S)[0]
assert fragment("assets/shaders/terrain_gpu_misc_fragment.glsl")==fragment("assets/vulkan_shaders/voxel_misc.frag")
print("PASS both backends use the same reflection lobe and gates.")

def fraction(im,above=8):
    data=im.get_flattened_data() if hasattr(im,"get_flattened_data") else im.getdata()
    return sum(max(p)>above for p in data)/(im.width*im.height)
if len(sys.argv)==3:
    deltas=[]
    for i in range(4):
        a,b=[Image.open(f"{prefix}{i}.ppm").convert("RGB") for prefix in sys.argv[1:]]
        assert a.size==b.size==(990,540)
        d=ImageChops.difference(a,b)
        water=d.crop((318,244,660,445))
        if i<2:
            assert fraction(water)>.30
            for box in [(3,250,58,325),(936,246,986,315),(0,0,990,130)]:
                assert fraction(d.crop(box))<.002 # unlit basin, lava basin, sky
            deltas.append(water)
        else:
            assert fraction(d)<.002 # night, sun behind camera
        print(f"PASS frame {i}: {fraction(d):.2%} of pixels changed by >8/255.")
    assert fraction(ImageChops.difference(*deltas),5)>.10
    print("PASS highlights move independently of the underlying water texture.")
