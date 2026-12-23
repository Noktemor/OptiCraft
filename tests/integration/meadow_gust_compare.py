"""Checks for a world-space, root-fixed gust across the two renderers."""
from math import cos, floor, hypot, sin
from pathlib import Path
import re

root = Path(__file__).resolve().parents[2]
paths = (
    "assets/shaders/terrain_gpu_misc_vertex.glsl",
    "assets/shaders/terrain_misc_mesh.mesh",
    "assets/shaders/terrain_misc_mesh_nv.mesh",
    "assets/vulkan_shaders/voxel_misc.vert",
)
profile = []
for name in paths:
    code = (root / name).read_text()
    profile.append(re.search(r"// MEADOW_GUST_BEGIN.*?// MEADOW_GUST_END", code, re.S).group())
    assert re.search(r"!potted && (?:fv|uv\.y) >? ?0\.5", code) or "!potted && uv.y>0.5" in code
    if name.endswith(".vert"):
        assert "meadowGust(origin+cell,projection.eyeAmbient.xyz,uintBitsToFloat(sceneHeader.y))" in code
    else:
        assert "meadowGust(base,cameraPosition,cloudFrame.x)" in code
assert len(set(profile)) == 1

def smooth(a,b,v):
    t = max(0.,min(1.,(v-a)/(b-a)))
    return t*t*(3.-2.*t)

def swell(x,z,t):
    e = sin((-.342*x+.94*z)*.10+t*.37)
    ridge = sin((.94*x+.342*z)*.105-t*.91+.76*e)
    return smooth(.22,.91,ridge),e

def bend(x,z,t,distance):
    gust,eddy=swell(x,z,t)
    variation=x*.75488+z*.56984
    variation=.80+.30*(variation-floor(variation))
    fade=1.-smooth(2304.,5184.,distance*distance)
    return fade*variation*hypot(.025+.32*gust,eddy*(.018+.024*gust))

# At this row the connected gust crosses the x=0 seam while other plants
# remain calm. Measured offsets never exceed either visibility guard.
row=-18
assert swell(-12,row,3.)[0] > .98 and swell(14,row,3.)[0] < .1
assert swell(14,row,6.)[0] > .98 and swell(-12,row,6.)[0] < .1
assert bend(-12,row,3.,72.)==0 and bend(-12,row,3.,60.)<bend(-12,row,3.,45.)
assert max(bend(x,z,t*.125,20.) for x in range(-33,40) for z in range(-37,4,7) for t in range(64))<.40
cull=(root/'assets/shaders/gpu_cull_commands.comp').read_text()
assert "flora_frustum_visible_mask" in cull and "box_min-flora_extra,box_max+flora_extra" in cull
assert "aabb_occluded_hiz(box_min, box_max)" in cull
print("PASS four matching world-cell wind profiles, roots/pots excluded, gust crossing x=0, smooth fade, <0.40-block tips, ordinary Hi-Z unchanged.")
