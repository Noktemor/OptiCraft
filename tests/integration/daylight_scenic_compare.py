#!/usr/bin/env python3
"""Check paired frames from daylight_scenic_smoke and shader backend parity."""
import re
import sys
from pathlib import Path
from PIL import Image, ImageChops

root=Path(__file__).resolve().parents[2]
shader_paths=(
    "assets/shaders/sky_object_fragment.glsl",
    "assets/shaders/terrain_gpu_fragment.glsl",
    "assets/shaders/terrain_gpu_misc_fragment.glsl",
    "assets/vulkan_shaders/sky.frag",
    "assets/vulkan_shaders/dynamic_light.glsl",
)
profile=[]
terrain=[]
for path in shader_paths:
    code=(root/path).read_text()
    profile.append(re.search(r"// DAYLIGHT_PROFILE_BEGIN.*?// DAYLIGHT_PROFILE_END",code,re.S)[0])
    if "SUNLIT_VOXELS_BEGIN" in code:
        terrain.append(re.search(r"// SUNLIT_VOXELS_BEGIN.*?// SUNLIT_VOXELS_END",code,re.S)[0])
assert len(set(profile))==1 and len(terrain)==3 and len(set(terrain))==1
print("PASS angular sky and terrain response match across the GL/Vulkan sources.")

if len(sys.argv)==3:
    for hour,tolerance,min_fraction,max_fraction in ((0,12,.30,1.0),(1,9,.07,1.0),(2,5,0.0,.001)):
        a,b=[Image.open(f"{p}{hour}.ppm").convert("RGB") for p in sys.argv[1:]]
        a.load(); b.load()
        assert a.size==b.size
        diff=ImageChops.difference(a,b)
        changed=sum(max(rgb)>tolerance for rgb in (diff.get_flattened_data() if hasattr(diff,"get_flattened_data") else diff.getdata()))/(a.width*a.height)
        assert min_fraction<=changed<=max_fraction,(hour,changed)
        print(f"PASS case {hour}: {changed:.3%} of pixels changed by >{tolerance}/255.")
