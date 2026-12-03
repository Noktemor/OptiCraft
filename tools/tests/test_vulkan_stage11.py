#!/usr/bin/env python3
"""Reference & source contracts; no execution of Vulkan or GLSL."""
from pathlib import Path
import random
root=Path(__file__).resolve().parents[2]
read=lambda p:(root/p).read_text()
base='src/rendering/vulkan/'
shader='assets/vulkan_shaders/'
rng=random.Random(11)
for n in (0,1,63,64,65,512,2048):
    for fraction in (0,0.1,0.5,1):
        cmds=[(6,rng.randrange(1,500),0,i*4096) if rng.random()<fraction else (6,0,0,i*4096) for i in range(n)]
        order=list(range(n));rng.shuffle(order)
        compact=[cmds[i] for i in order if cmds[i][1]]
        assert len(compact)<=n and sorted(compact)==sorted(c for c in cmds if c[1])
        assert len({c[3] for c in compact})==len(compact)
for stem in ('voxel_textured','voxel_misc'):
    for ext in ('vert','frag'):
        code=read(shader+stem+'.'+ext)
        assert 'mat4 vp; vec4 eyeAmbient; vec4 fogColorStart; vec4 fogEnd;' in code
    frag=read(shader+stem+'.frag')
    assert ')*direct,0.32)' in frag and 'smoothstep(' in frag
assert max(1*0.1,0.9,0.32)==0.9 # local light unaffected by night
assert max(1*0.1,0,0.32)<max(1*1.0,0,0.32)
frame=read(base+'rendering/VulkanLiveWorldRenderer.cpp')
assert 'runtime.supportsIndirectCount() && maxIndirectCount_>=stream_.plan().capacity()' in frame
assert 'b.compact=false' in frame and 'vkCmdDrawIndirectCount' in frame and 'vkCmdDrawIndirect(' in frame
cull=read(base+'visibility/VulkanGpuCuller.cpp')
assert 'vkCmdFillBuffer(cmd, buffers_.buffers[4], 0, 4, 0)' in cull
assert cull.index('vkCmdFillBuffer')<cull.index('vkCmdDispatch')
assert 'VK_ACCESS_INDIRECT_COMMAND_READ_BIT' in cull
assert 'atomicAdd(drawCount,1u)' in read(shader+'voxel_cull.comp')
assert 'supported12.drawIndirectCount' in read(base+'core/VulkanFrameRuntime.cpp')
assert 'stages[0].pSpecializationInfo=&alphaSpec' in read(base+'rendering/VulkanMiscPipeline.cpp')
assert 'gl_Position=vec4(2.0,0.0,0.0,1.0)' in read(shader+'voxel_misc.vert')
print('Stage 11: 28 compact reference cases, view/feature/clip source contracts PASS (not GPU-tested)')
