#!/usr/bin/env python3
"""CPU reference for conservative max-depth hierarchy; not a GLSL execution test."""
from pathlib import Path
import random
root=Path(__file__).resolve().parents[2]
rng=random.Random(13)

def pyramid(image):
    h,w=len(image),len(image[0])
    a=[[max(image[y][x] for y in range(yy,min(yy+8,h)) for x in range(xx,min(xx+8,w))) for xx in range(0,w,8)] for yy in range(0,h,8)]
    levels=[a]
    while len(a)>1 or len(a[0])>1:
        h,w=len(a),len(a[0])
        a=[[max(a[y][x] for y in range(yy,min(yy+2,h)) for x in range(xx,min(xx+2,w))) for xx in range(0,w,2)] for yy in range(0,h,2)]
        levels.append(a)
    return levels

def query(levels,rect):
    x0,y0,x1,y1=(v//8 for v in rect)
    level=0
    while max(x1-x0,y1-y0)>1:
        x0,y0,x1,y1=(v//2 for v in (x0,y0,x1,y1));level+=1
    return max(levels[level][y][x] for y in range(y0,y1+1) for x in range(x0,x1+1))

cases=0
for w,h in [(1,1),(7,9),(8,8),(9,17),(31,63),(127,73),(193,109),(257,17)]:
    for pattern in range(5):
        image=[[0.2 if pattern==0 else 1.0 if pattern==1 else (1.0 if (x+y)%17==0 else 0.3) if pattern==2 else rng.random() if pattern==3 else (0.2 if x<w//2 else 0.8) for x in range(w)] for y in range(h)]
        levels=pyramid(image)
        assert levels[-1]==[[max(map(max,image))]]
        for _ in range(150):
            x0,x1=sorted((rng.randrange(w),rng.randrange(w)));y0,y1=sorted((rng.randrange(h),rng.randrange(h)))
            d=query(levels,(x0,y0,x1,y1));ref=max(image[y][x] for y in range(y0,y1+1) for x in range(x0,x1+1))
            assert d>=ref
            nearest=rng.random()
            if nearest>d+0.0001: assert nearest>ref
            if ref==1.0: assert d==1.0
            cases+=1
assert query(pyramid([[0.2]*64 for _ in range(64)]),(0,0,63,63))==0.2
# Border holes cannot be hidden by max reduction.
img=[[0.2]*17 for _ in range(9)];img[8][16]=1.0
assert query(pyramid(img),(15,7,16,8))==1.0
# Near/far split exhaustive complementary partition, including exactly 96 units.
for x in (-97,-96,-95,0,95,96,97):
    for y in (-97,-96,0,96,97):
        for z in (-97,-96,0,96,97):
            near=all(abs(t)<=96 for t in (x,y,z));far=any(abs(t)>96 for t in (x,y,z))
            assert near!=far
# Perspective projection extrema of a positive-w AABB occur at its corners.
# Sample interior points independently to check screen bounds + nearest depth.
for _ in range(1000):
    x,y,z=rng.uniform(-100,100),rng.uniform(-100,100),rng.uniform(0.11,200)
    dx,dy,dz=(rng.uniform(0.01,32) for _ in range(3))
    def project(a,b,c):return (a/c,b/c,1.0001-0.10001/c)
    corners=[project(x+i*dx,y+j*dy,z+k*dz) for i in (0,1) for j in (0,1) for k in (0,1)]
    low=[min(p[i] for p in corners) for i in range(3)]
    high=[max(p[i] for p in corners) for i in range(3)]
    for __ in range(10):
        pt=project(x+rng.random()*dx,y+rng.random()*dy,z+rng.random()*dz)
        assert all(low[i]-1e-9<=pt[i]<=high[i]+1e-9 for i in range(3))
read=lambda p:(root/p).read_text()
shader=read('assets/vulkan_shaders/voxel_hiz.comp');culler=read('assets/vulkan_shaders/voxel_cull.comp')
assert 'nearest>farthest+0.0001' in shader and 'if(unsafe)return false' in shader
assert 'vec3(96.0)' in shader and 'vec3(96.0)' in culler
assert 'texelFetch' in shader and 'd=max(d,' in shader
frame=read('src/rendering/vulkan/rendering/VulkanLiveWorldRenderer.cpp')
assert 'live>=hizMinResidents_ && hiz_.ready()' in frame and 'OPTICRAFT_VULKAN_HIZ' in frame
assert frame.index('runtime.endColorPass(frame);')<frame.index('hiz_.record')<frame.index('runtime.resumeColorPass')<frame.index('miscPipeline_.recordDraws')
cpp=read('src/rendering/vulkan/visibility/VulkanHiZ.cpp');runtime=read('src/rendering/vulkan/core/VulkanFrameRuntime.cpp')
assert 'VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL' in cpp and 'VK_ACCESS_INDIRECT_COMMAND_READ_BIT' in cpp
assert 'VK_ATTACHMENT_STORE_OP_STORE' in runtime and 'VK_ATTACHMENT_LOAD_OP_LOAD' in runtime
assert 'voxel_hiz.comp' in read('CMakeLists.txt') and 'VulkanHiZ.cpp' in read('CMakeLists.txt')
print(f'Stage 13 Hi-Z: {cases} conservative rectangle queries + odd edges + 175 split cases + 1000 projected boxes + source contracts PASS (not GPU-tested)')
